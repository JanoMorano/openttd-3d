/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it under the GNU General
 * Public License, version 2. See https://www.gnu.org/licenses/old-licenses/gpl-2.0.
 */

/** @file world3d_runtime_owner.mm Optional candidate-renderer bridge owner. */

#include "world3d_runtime_owner.h"
#include "world3d_frontend.h"
#include "../../world3d/frontend/render_guard.h"

#include "world3d_candidate_bridge_api.h"
#include "world3d_texture_bridge_codec.h"
#include "world3d_indexed_material_bridge_codec.h"
#include "world3d_candidate_package.h"
#include "../../world3d/world3d.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#if !defined(_WIN32)
#include <dlfcn.h>
#endif
#include <string_view>

#if defined(WORLD3D_RUNTIME_OWNER_SELFTEST)
#include "../../../tools/world3d/ogre-metal-failure-paths/runtime-owner-selftest-seam.h"
#endif

#if !defined(WORLD3D_CANDIDATE_PROFILE)
#error "WORLD3D_CANDIDATE_PROFILE must be supplied as debug or release"
#define WORLD3D_CANDIDATE_PROFILE "invalid"
#endif

#if defined(_WIN32)
extern "C" {
const W3DBridgeApiV1 *World3DCandidateBridgeGetApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeScreenshotApiV1 *World3DCandidateBridgeGetScreenshotApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeVoxelApiV1 *World3DCandidateBridgeGetVoxelApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeSceneApiV1 *World3DCandidateBridgeGetSceneApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeVisualApiV1 *World3DCandidateBridgeGetVisualApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeResourceApiV1 *World3DCandidateBridgeGetResourceApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeCameraApiV1 *World3DCandidateBridgeGetCameraApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeMeshApiV1 *World3DCandidateBridgeGetMeshApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeTextureApiV1 *World3DCandidateBridgeGetTextureApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeMaterialApiV1 *World3DCandidateBridgeGetMaterialApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeIndexedMaterialApiV1 *World3DCandidateBridgeGetIndexedMaterialApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeIndexedCoverageApiV1 *World3DCandidateBridgeGetIndexedCoverageApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeInstanceApiV1 *World3DCandidateBridgeGetInstanceApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeObjectApiV1 *World3DCandidateBridgeGetObjectApiV1(uint32_t version, uint32_t minimum_size);
const W3DBridgeFenceApiV1 *World3DCandidateBridgeGetFenceApiV1(uint32_t version, uint32_t minimum_size);
}
#endif

namespace {

constexpr std::string_view kCandidateProfile = WORLD3D_CANDIDATE_PROFILE;
static_assert(kCandidateProfile == "debug" || kCandidateProfile == "release", "WORLD3D_CANDIDATE_PROFILE must be debug or release");

constexpr size_t kBridgeErrorCapacity = 512;

#if !defined(WORLD3D_RUNTIME_OWNER_SELFTEST)
struct Loader {
	void *(*open)(const char *path, int flags);
	void *(*symbol)(void *image, const char *name);
	int (*close)(void *image);
	const char *(*error)();
};
#else
using Loader = World3DRuntimeOwnerSelftest::Loader;
#endif

#if defined(_WIN32)
/* The Windows program links the renderer in, so there is no library to load:
 * the program itself stands for the image and the entry points are its own. */
constexpr int RTLD_NOW = 0, RTLD_LOCAL = 0;
int linked_renderer;
void *OpenLibrary(const char *, int) { return &linked_renderer; }
void *FindSymbol(void *, const char *name)
{
#define ENTRY(function) if (std::string_view(name) == #function) return reinterpret_cast<void *>(&function)
	ENTRY(World3DCandidateBridgeGetApiV1);
	ENTRY(World3DCandidateBridgeGetScreenshotApiV1);
	ENTRY(World3DCandidateBridgeGetVoxelApiV1);
	ENTRY(World3DCandidateBridgeGetSceneApiV1);
	ENTRY(World3DCandidateBridgeGetVisualApiV1);
	ENTRY(World3DCandidateBridgeGetResourceApiV1);
	ENTRY(World3DCandidateBridgeGetCameraApiV1);
	ENTRY(World3DCandidateBridgeGetMeshApiV1);
	ENTRY(World3DCandidateBridgeGetTextureApiV1);
	ENTRY(World3DCandidateBridgeGetMaterialApiV1);
	ENTRY(World3DCandidateBridgeGetIndexedMaterialApiV1);
	ENTRY(World3DCandidateBridgeGetIndexedCoverageApiV1);
	ENTRY(World3DCandidateBridgeGetInstanceApiV1);
	ENTRY(World3DCandidateBridgeGetObjectApiV1);
	ENTRY(World3DCandidateBridgeGetFenceApiV1);
#undef ENTRY
	return nullptr;
}
int CloseLibrary(void *) { return 0; }
const char *LibraryError() { return "renderer entry point is not part of this program"; }
#else
void *OpenLibrary(const char *path, int flags) { return dlopen(path, flags); }
void *FindSymbol(void *image, const char *name) { return dlsym(image, name); }
int CloseLibrary(void *image) { return dlclose(image); }
const char *LibraryError() { return dlerror(); }
#endif

const Loader &GetLoader()
{
#if defined(WORLD3D_RUNTIME_OWNER_SELFTEST)
	return World3DRuntimeOwnerSelftest::GetLoader();
#else
	static const Loader loader{OpenLibrary, FindSymbol, CloseLibrary, LibraryError};
	return loader;
#endif
}

bool ValidateClosure(const char *executable, World3D::CandidatePackageClosure &closure, std::string &error)
{
#if defined(WORLD3D_RUNTIME_OWNER_SELFTEST)
	return World3DRuntimeOwnerSelftest::ValidateClosure(executable, kCandidateProfile, closure, error);
#else
	return World3D::ValidateCandidatePackage(executable, kCandidateProfile, closure, error);
#endif
}

bool ValidExtent(World3DRuntimeExtent extent)
{
	return extent.width != 0 && extent.height != 0;
}

bool ValidOverlay(const World3DRuntimeOverlay &overlay)
{
	return overlay.premultiplied_rgba8 != nullptr && overlay.pitch_pixels != 0 &&
		overlay.height_pixels != 0 && overlay.dirty.left < overlay.dirty.right && overlay.dirty.top < overlay.dirty.bottom &&
		overlay.dirty.right <= overlay.pitch_pixels && overlay.dirty.bottom <= overlay.height_pixels && overlay.generation != 0;
}

std::string BridgeMessage(std::string_view phase, int status, const std::array<char, kBridgeErrorCapacity> &bytes, uint32_t written)
{
	const size_t bounded = std::min<size_t>(written, bytes.size() - 1u);
	const char *const nul = static_cast<const char *>(std::memchr(bytes.data(), '\0', bytes.size()));
	if (nul == nullptr) return std::string(phase) + " failed (bridge status " + std::to_string(status) + ")";
	const size_t length = std::min(bounded, static_cast<size_t>(nul - bytes.data()));
	if (length != 0) return std::string(phase) + ": " + std::string(bytes.data(), length);
	return std::string(phase) + " failed (bridge status " + std::to_string(status) + ")";
}

std::string LoaderMessage(std::string_view phase)
{
	const char *const detail = GetLoader().error();
	return detail == nullptr || *detail == '\0' ? std::string(phase) + " failed" : std::string(phase) + ": " + detail;
}

bool IsCompleteApi(const W3DBridgeApiV1 *api)
{
	return api != nullptr && api->version == W3D_CANDIDATE_BRIDGE_ABI_VERSION && api->size >= sizeof(W3DBridgeApiV1) &&
		api->create != nullptr && api->initialise != nullptr && api->present != nullptr && api->set_active != nullptr &&
		api->get_counts != nullptr && api->shutdown != nullptr && api->destroy != nullptr && api->get_frame_witness != nullptr &&
		api->get_metal_device_witness != nullptr;
}

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
bool IsCompleteW02014TestApi(const W3DBridgeW02014TestApiV1 *api)
{
	return api != nullptr && api->version == W3D_CANDIDATE_BRIDGE_TEST_ABI_VERSION &&
		api->size >= sizeof(W3DBridgeW02014TestApiV1) && api->arm_one_shot_fault != nullptr &&
		api->get_last_failure_witness != nullptr;
}

World3DRuntimeW02014FailureWitness CopyW02014FailureWitness(const W3DBridgeW02014FailureWitness &bridge)
{
	return {bridge.generation, bridge.present_sequence, bridge.token_digest,
		bridge.device_registry_id_before, bridge.device_registry_id_after,
		bridge.render_one_frame_entered, bridge.next_drawable_call_delta,
		bridge.next_drawable_returned_nil, bridge.device_restored, bridge.frame_aborted,
		bridge.complete};
}

bool IsCompleteW02014FailureWitness(const World3DRuntimeW02014FailureWitness &witness,
	const World3DRuntimeW02014FaultArm &arm)
{
	return witness.generation == arm.generation && witness.present_sequence == arm.expected_present_sequence &&
		witness.token_digest == arm.token_digest && witness.complete == W3D_CANDIDATE_BRIDGE_TEST_FAULT_WITNESS_COMPLETE &&
		witness.render_one_frame_entered == 1u && witness.next_drawable_call_delta == 1u &&
		witness.next_drawable_returned_nil == 1u && witness.device_restored == 1u &&
		witness.frame_aborted == 1u && witness.device_registry_id_before != 0 &&
		witness.device_registry_id_before == witness.device_registry_id_after;
}
#endif

World3DRuntimeMetalDeviceWitness CopyMetalDeviceWitness(const W3DBridgeMetalDeviceWitness &bridge)
{
	return {bridge.device_identity, bridge.current_allocated_size, bridge.available};
}

bool SameMetalDevice(const World3DRuntimeMetalDeviceWitness &before, const World3DRuntimeMetalDeviceWitness &after)
{
	return before.available == after.available && (!before.available || (before.device_identity != 0 && before.device_identity == after.device_identity));
}

World3DRuntimeFrameWitness CopyFrameWitness(const W3DBridgeFrameWitness &bridge)
{
	return {bridge.generation, bridge.upload_sequence, bridge.render_sequence, bridge.present_sequence,
		bridge.root_identity, bridge.render_system_identity, bridge.workspace_identity, bridge.readback_workspace_identity,
		bridge.overlay_identity, bridge.native_window_identity, bridge.host_view_identity,
		bridge.counts.engine_root, bridge.counts.render_system, bridge.counts.workspaces, bridge.counts.renderer_children,
		bridge.counts.native_windows, bridge.counts.active};
}

bool HasLiveCounts(const World3DRuntimeFrameWitness &witness)
{
	return witness.engine == 1 && witness.render_system == 1 && witness.workspace == 2 &&
		witness.renderer_children == 1 && witness.native_windows == 1 && witness.active == 1;
}

bool HasResourceIdentities(const World3DRuntimeFrameWitness &witness)
{
	return witness.root_identity != 0 && witness.render_system_identity != 0 && witness.workspace_identity != 0 &&
		witness.readback_workspace_identity != 0 && witness.overlay_identity != 0 && witness.native_window_identity != 0 &&
		witness.host_view_identity != 0;
}

bool HasStableResources(const World3DRuntimeFrameWitness &before, const World3DRuntimeFrameWitness &after)
{
	return before.root_identity == after.root_identity && before.render_system_identity == after.render_system_identity &&
		before.workspace_identity == after.workspace_identity && before.readback_workspace_identity == after.readback_workspace_identity &&
		before.overlay_identity == after.overlay_identity && before.native_window_identity == after.native_window_identity &&
		before.host_view_identity == after.host_view_identity && before.engine == after.engine &&
		before.render_system == after.render_system && before.workspace == after.workspace &&
		before.renderer_children == after.renderer_children && before.native_windows == after.native_windows &&
		before.active == after.active;
}

uint32_t PresentRejectionMask(const World3DRuntimeFrameWitness &before, const World3DRuntimeFrameWitness &after, uint64_t generation)
{
	uint32_t mask = 0;
	if (before.generation != generation) mask |= W3D_PRESENT_REJECT_BEFORE_GENERATION;
	if (after.generation != generation) mask |= W3D_PRESENT_REJECT_AFTER_GENERATION;
	if (!HasLiveCounts(before)) mask |= W3D_PRESENT_REJECT_BEFORE_LIVE_COUNTS;
	if (!HasLiveCounts(after)) mask |= W3D_PRESENT_REJECT_AFTER_LIVE_COUNTS;
	if (!HasResourceIdentities(before)) mask |= W3D_PRESENT_REJECT_BEFORE_IDENTITIES;
	if (!HasResourceIdentities(after)) mask |= W3D_PRESENT_REJECT_AFTER_IDENTITIES;
	if (!HasStableResources(before, after)) mask |= W3D_PRESENT_REJECT_UNSTABLE_RESOURCES;
	if (before.upload_sequence != before.render_sequence || before.upload_sequence != before.present_sequence) mask |= W3D_PRESENT_REJECT_BEFORE_SEQUENCE_LOCK;
	if (after.upload_sequence != after.render_sequence || after.upload_sequence != after.present_sequence) mask |= W3D_PRESENT_REJECT_AFTER_SEQUENCE_LOCK;
	if (before.upload_sequence == UINT64_MAX || before.render_sequence == UINT64_MAX || before.present_sequence == UINT64_MAX) mask |= W3D_PRESENT_REJECT_BEFORE_SEQUENCE_LIMIT;
	if (after.upload_sequence != before.upload_sequence + 1u || after.render_sequence != before.render_sequence + 1u ||
		after.present_sequence != before.present_sequence + 1u) mask |= W3D_PRESENT_REJECT_SEQUENCE_ADVANCE;
	return mask;
}

bool IsVerifiedPresent(const World3DRuntimeFrameWitness &before, const World3DRuntimeFrameWitness &after, uint64_t generation)
{
	return World3DRuntimePresentRejectionMask(before, after, generation) == 0;
}

std::string PresentWitnessFailureReason(uint32_t mask, const World3DRuntimeFrameWitness &before, const World3DRuntimeFrameWitness &after)
{
	std::array<char, 2048> text{};
	const int written = std::snprintf(text.data(), text.size(),
		"candidate bridge present witness rejected: mask=0x%08x before={generation=%llu,upload=%llu,render=%llu,present=%llu,engine=%u,render_system=%u,workspace=%u,renderer_children=%u,native_windows=%u,active=%u,root_identity=%llu,render_system_identity=%llu,workspace_identity=%llu,readback_workspace_identity=%llu,overlay_identity=%llu,native_window_identity=%llu,host_view_identity=%llu} after={generation=%llu,upload=%llu,render=%llu,present=%llu,engine=%u,render_system=%u,workspace=%u,renderer_children=%u,native_windows=%u,active=%u,root_identity=%llu,render_system_identity=%llu,workspace_identity=%llu,readback_workspace_identity=%llu,overlay_identity=%llu,native_window_identity=%llu,host_view_identity=%llu}",
		mask, static_cast<unsigned long long>(before.generation), static_cast<unsigned long long>(before.upload_sequence), static_cast<unsigned long long>(before.render_sequence), static_cast<unsigned long long>(before.present_sequence), before.engine, before.render_system, before.workspace, before.renderer_children, before.native_windows, before.active, static_cast<unsigned long long>(before.root_identity), static_cast<unsigned long long>(before.render_system_identity), static_cast<unsigned long long>(before.workspace_identity), static_cast<unsigned long long>(before.readback_workspace_identity), static_cast<unsigned long long>(before.overlay_identity), static_cast<unsigned long long>(before.native_window_identity), static_cast<unsigned long long>(before.host_view_identity),
		static_cast<unsigned long long>(after.generation), static_cast<unsigned long long>(after.upload_sequence), static_cast<unsigned long long>(after.render_sequence), static_cast<unsigned long long>(after.present_sequence), after.engine, after.render_system, after.workspace, after.renderer_children, after.native_windows, after.active, static_cast<unsigned long long>(after.root_identity), static_cast<unsigned long long>(after.render_system_identity), static_cast<unsigned long long>(after.workspace_identity), static_cast<unsigned long long>(after.readback_workspace_identity), static_cast<unsigned long long>(after.overlay_identity), static_cast<unsigned long long>(after.native_window_identity), static_cast<unsigned long long>(after.host_view_identity));
	return std::string(text.data(), written < 0 ? 0u : std::min<size_t>(static_cast<size_t>(written), text.size() - 1u));
}

bool HasInactiveLiveCounts(const World3DRuntimeFrameWitness &witness)
{
	return witness.engine == 1 && witness.render_system == 1 && witness.workspace == 2 &&
		witness.renderer_children == 1 && witness.native_windows == 1 && witness.active == 0;
}

bool HasZeroResources(const World3DRuntimeFrameWitness &witness)
{
	return witness.root_identity == 0 && witness.render_system_identity == 0 && witness.workspace_identity == 0 &&
		witness.readback_workspace_identity == 0 && witness.overlay_identity == 0 && witness.native_window_identity == 0 &&
		witness.host_view_identity == 0;
}

bool HasReleasedRendererCounts(const World3DRuntimeFrameWitness &before, const World3DRuntimeFrameWitness &after)
{
	return after.engine == 0 && after.render_system == 0 && after.workspace == 0 && after.renderer_children == 0 &&
		after.active == 0 && after.native_windows == before.native_windows;
}

bool IsVerifiedShutdown(const World3DRuntimeFrameWitness &before, const World3DRuntimeFrameWitness &after, uint64_t generation)
{
	return before.generation == generation && HasInactiveLiveCounts(before) && HasResourceIdentities(before) &&
		before.upload_sequence == before.render_sequence && before.upload_sequence == before.present_sequence &&
		after.generation == 0 && HasZeroResources(after) && HasReleasedRendererCounts(before, after) &&
		after.upload_sequence == before.upload_sequence && after.render_sequence == before.render_sequence &&
		after.present_sequence == before.present_sequence;
}

World3DRuntimeCleanupWitness CopyCleanupWitness(const World3DRuntimeFrameWitness &witness)
{
	return {witness.generation, witness.upload_sequence, witness.render_sequence, witness.present_sequence,
		witness.root_identity, witness.render_system_identity, witness.workspace_identity, witness.readback_workspace_identity,
		witness.overlay_identity, witness.native_window_identity, witness.host_view_identity, witness.engine, witness.render_system,
		witness.workspace, witness.renderer_children, witness.native_windows, witness.active, 1, 1};
}

W3DBridgeCamera CopyCamera(const World3DRuntimeCamera &camera)
{
	return {sizeof(W3DBridgeCamera), W3D_CANDIDATE_BRIDGE_CAMERA_ABI_VERSION, camera.generation,
		{camera.position[0], camera.position[1], camera.position[2]}, {camera.target[0], camera.target[1], camera.target[2]},
		camera.vertical_fov_degrees, camera.near_plane, camera.far_plane,
		{camera.logical_viewport.left, camera.logical_viewport.top, camera.logical_viewport.right, camera.logical_viewport.bottom},
		{camera.drawable_viewport.left, camera.drawable_viewport.top, camera.drawable_viewport.right, camera.drawable_viewport.bottom}};
}

} // namespace

bool World3DValidateRuntimeCamera(const World3DRuntimeCamera &camera, World3DRuntimeExtent logical, World3DRuntimeExtent drawable, uint64_t generation)
{
	return W3DBridgeValidateCamera(CopyCamera(camera), {logical.width, logical.height}, {drawable.width, drawable.height}, generation);
}

uint32_t World3DRuntimePresentRejectionMask(const World3DRuntimeFrameWitness &before, const World3DRuntimeFrameWitness &after, uint64_t generation)
{
	return PresentRejectionMask(before, after, generation);
}

struct World3DRuntimeOwner::Impl {
	void *image = nullptr;
	const W3DBridgeApiV1 *api = nullptr;
	const W3DBridgeCameraApiV1 *camera_api = nullptr;
	const W3DBridgeVoxelApiV1 *voxel_api = nullptr;
	const W3DBridgeMeshApiV1 *mesh_api = nullptr;
	const W3DBridgeMaterialApiV1 *material_api = nullptr;
	const W3DBridgeIndexedMaterialApiV1 *indexed_material_api = nullptr;
	const W3DBridgeIndexedCoverageApiV1 *indexed_coverage_api = nullptr;
	const W3DBridgeTextureApiV1 *texture_api = nullptr;
	const W3DBridgeInstanceApiV1 *instance_api = nullptr;
	const W3DBridgeObjectApiV1 *object_api = nullptr;
	const W3DBridgeFenceApiV1 *fence_api = nullptr;
	World3D::Backend::RenderThreadGuard mesh_thread;
	W3DBridgeHandle handle = 0;
	uint64_t generation = 0;
	bool initialised = false;
	bool active = false;
	World3DRuntimeExtent drawable{};
	World3DRuntimeExtent logical{};
	World3DRuntimeFrameWitness last_present_witness{};
	bool has_last_present_witness = false;
	World3DRuntimeMetalDeviceWitness last_present_metal_device_witness{};
	bool has_last_present_metal_device_witness = false;
	World3DRuntimeCleanupWitness last_cleanup_witness{};
	bool has_last_cleanup_witness = false;
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
	const W3DBridgeW02014TestApiV1 *w02_014_test_api = nullptr;
	World3DRuntimeW02014FaultArm w02_014_fault_arm{};
	bool w02_014_fault_armed = false;
	World3DRuntimeW02014FailureWitness last_w02_014_failure_witness{};
	bool has_last_w02_014_failure_witness = false;
#endif
};

World3DRuntimeOwner::World3DRuntimeOwner() : impl(std::make_unique<Impl>())
{
}

void World3DRuntimeOwner::Clear()
{
	this->impl->image = nullptr;
	this->impl->api = nullptr;
	this->impl->camera_api = nullptr;
	this->impl->voxel_api = nullptr;
	this->impl->mesh_api = nullptr;
	this->impl->material_api = nullptr;
	this->impl->indexed_material_api = nullptr;
	this->impl->indexed_coverage_api = nullptr;
	this->impl->texture_api = nullptr;
	this->impl->instance_api = nullptr;
	this->impl->object_api = nullptr;
	this->impl->fence_api = nullptr;
	this->impl->mesh_thread.Release();
	this->impl->handle = 0;
	this->impl->generation = 0;
	this->impl->initialised = false;
	this->impl->active = false;
	this->impl->last_present_witness = {};
	this->impl->has_last_present_witness = false;
	this->impl->last_present_metal_device_witness = {};
	this->impl->has_last_present_metal_device_witness = false;
	this->impl->last_cleanup_witness = {};
	this->impl->has_last_cleanup_witness = false;
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
	this->impl->w02_014_test_api = nullptr;
	this->impl->w02_014_fault_arm = {};
	this->impl->w02_014_fault_armed = false;
	this->impl->last_w02_014_failure_witness = {};
	this->impl->has_last_w02_014_failure_witness = false;
#endif
}

void World3DRuntimeOwner::Cleanup()
{
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
	const auto retained_w02_014_failure = this->impl->last_w02_014_failure_witness;
	const bool has_retained_w02_014_failure = this->impl->has_last_w02_014_failure_witness;
#endif
	if (this->impl->api != nullptr && this->impl->handle != 0) {
		std::array<char, kBridgeErrorCapacity> bytes{};
		W3DBridgeError error{static_cast<uint64_t>(reinterpret_cast<uintptr_t>(bytes.data())), static_cast<uint32_t>(bytes.size()), 0};
		if (this->impl->active) this->impl->api->set_active(this->impl->handle, 0, &error);
		if (this->impl->initialised) {
			error.written = 0;
			bytes[0] = '\0';
			this->impl->api->shutdown(this->impl->handle, this->impl->generation, &error);
		}
		this->impl->api->destroy(this->impl->handle);
	}
	if (this->impl->image != nullptr) GetLoader().close(this->impl->image);
	this->Clear();
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
	this->impl->last_w02_014_failure_witness = retained_w02_014_failure;
	this->impl->has_last_w02_014_failure_witness = has_retained_w02_014_failure;
#endif
	World3D::SetRendererAvailable(false);
}

bool World3DRuntimeOwner::FailClosed(std::string &error, std::string message)
{
	std::fprintf(stderr, "World3D native failure before cleanup: %s\n", message.c_str());
	std::fflush(stderr);
	this->Cleanup();
	if (message.empty()) message = "World3D candidate renderer failed";
	error = std::move(message);
	if (!World3D::Frontend::ProcessRenderGuard().VoxelEnabled()) World3D::ReportRendererFailure(error);
	return false;
}

namespace {

template <typename Call>
bool CallBridge(std::string_view phase, Call &&call, std::string &error)
{
	std::array<char, kBridgeErrorCapacity> bytes{};
	W3DBridgeError bridge_error{static_cast<uint64_t>(reinterpret_cast<uintptr_t>(bytes.data())), static_cast<uint32_t>(bytes.size()), 0};
	const int result = call(&bridge_error);
	if (result == W3D_CANDIDATE_BRIDGE_OK) return true;
	error = BridgeMessage(phase, result, bytes, bridge_error.written);
	return false;
}

bool ReadFrameWitness(const W3DBridgeApiV1 *api, W3DBridgeHandle handle, World3DRuntimeFrameWitness &witness, std::string &error)
{
	W3DBridgeFrameWitness bridge_witness{};
	if (!CallBridge("candidate bridge frame witness", [api, handle, &bridge_witness](W3DBridgeError *bridge_error) {
		return api->get_frame_witness(handle, &bridge_witness, bridge_error);
	}, error)) return false;
	witness = CopyFrameWitness(bridge_witness);
	return true;
}

bool ReadMetalDeviceWitness(const W3DBridgeApiV1 *api, W3DBridgeHandle handle, World3DRuntimeMetalDeviceWitness &witness, std::string &error)
{
	W3DBridgeMetalDeviceWitness bridge_witness{};
	if (!CallBridge("candidate bridge Metal device witness", [api, handle, &bridge_witness](W3DBridgeError *bridge_error) {
		return api->get_metal_device_witness(handle, &bridge_witness, bridge_error);
	}, error)) return false;
	if (bridge_witness.available > 1u || bridge_witness.reserved != 0u || (bridge_witness.available != 0u && bridge_witness.device_identity == 0u)) {
		error = "candidate bridge Metal device witness rejected";
		return false;
	}
	witness = CopyMetalDeviceWitness(bridge_witness);
	return true;
}

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
bool ReadW02014FailureWitness(const W3DBridgeW02014TestApiV1 *api, W3DBridgeHandle handle,
	World3DRuntimeW02014FailureWitness &witness, std::string &error)
{
	W3DBridgeW02014FailureWitness bridge_witness{};
	if (!CallBridge("candidate bridge W02-014 failure witness", [api, handle, &bridge_witness](W3DBridgeError *bridge_error) {
		return api->get_last_failure_witness(handle, &bridge_witness, bridge_error);
	}, error)) return false;
	if (bridge_witness.size != sizeof(bridge_witness) || bridge_witness.version != W3D_CANDIDATE_BRIDGE_TEST_ABI_VERSION ||
		bridge_witness.fault != W3D_CANDIDATE_BRIDGE_TEST_FAULT_METAL_NEXT_DRAWABLE_UNAVAILABLE || bridge_witness.reserved != 0u) {
		error = "candidate bridge W02-014 failure witness ABI rejected";
		return false;
	}
	witness = CopyW02014FailureWitness(bridge_witness);
	return true;
}
#endif

} // namespace

World3DRuntimeOwner::~World3DRuntimeOwner()
{
	std::string ignored;
	this->Shutdown(this->impl->generation, ignored);
}

bool World3DRuntimeOwner::Initialise(const char *executable, uintptr_t borrowed_view_handle, World3DRuntimeExtent logical, World3DRuntimeExtent drawable, uint64_t generation, std::string &error)
{
	return this->InitialiseInternal(executable, borrowed_view_handle, logical, drawable, generation, error, false);
}

bool World3DRuntimeOwner::InitialiseVoxel(const char *executable, uintptr_t borrowed_view_handle, World3DRuntimeExtent logical, World3DRuntimeExtent drawable, uint64_t generation, std::string &error)
{
	return this->InitialiseInternal(executable, borrowed_view_handle, logical, drawable, generation, error, true);
}

bool World3DRuntimeOwner::InitialiseInternal(const char *executable, uintptr_t borrowed_view_handle, World3DRuntimeExtent logical, World3DRuntimeExtent drawable, uint64_t generation, std::string &error, bool voxel_frontend)
{
	error.clear();
	if (this->impl->image != nullptr || executable == nullptr || borrowed_view_handle == 0 || generation == 0 || !ValidExtent(logical) || !ValidExtent(drawable)) {
		return this->FailClosed(error, "runtime owner initialisation arguments rejected");
	}
	/* W35-005 surface recreation must not retain extension tables from a closed image. */
	this->Clear();

	World3D::CandidatePackageClosure closure;
	if (!ValidateClosure(executable, closure, error)) return this->FailClosed(error, error.empty() ? "candidate package validation failed" : error);
	this->impl->image = GetLoader().open(closure.bridge_library.string().c_str(), RTLD_NOW | RTLD_LOCAL);
	if (this->impl->image == nullptr) return this->FailClosed(error, LoaderMessage("candidate bridge dlopen"));

	auto entry = reinterpret_cast<W3DBridgeGetApiV1Fn>(GetLoader().symbol(this->impl->image, W3D_CANDIDATE_BRIDGE_ENTRY_POINT));
	if (entry == nullptr) return this->FailClosed(error, LoaderMessage("candidate bridge dlsym"));
	this->impl->api = entry(W3D_CANDIDATE_BRIDGE_ABI_VERSION, sizeof(W3DBridgeApiV1));
	if (!IsCompleteApi(this->impl->api)) return this->FailClosed(error, "candidate bridge ABI v1 rejected");
	this->impl->drawable = drawable;
	this->impl->logical = logical;
	if (voxel_frontend) {
		auto voxel_entry = reinterpret_cast<W3DBridgeGetVoxelApiV1Fn>(GetLoader().symbol(this->impl->image, W3D_VOXEL_BRIDGE_ENTRY_POINT));
		this->impl->voxel_api = voxel_entry == nullptr ? nullptr : voxel_entry(W3D_VOXEL_BRIDGE_ABI_VERSION, sizeof(W3DBridgeVoxelApiV1));
		const auto *api = this->impl->voxel_api;
		if (api == nullptr || api->size < sizeof(*api) || api->version != W3D_VOXEL_BRIDGE_ABI_VERSION || api->initialise == nullptr || api->present == nullptr)
			return this->FailClosed(error, "voxel bridge ABI rejected");
	}
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
	auto test_entry = reinterpret_cast<W3DBridgeGetW02014TestApiV1Fn>(GetLoader().symbol(this->impl->image, W3D_CANDIDATE_BRIDGE_TEST_ENTRY_POINT));
	if (test_entry == nullptr) return this->FailClosed(error, "W02-014 test bridge extension is unavailable");
	this->impl->w02_014_test_api = test_entry(W3D_CANDIDATE_BRIDGE_TEST_ABI_VERSION, sizeof(W3DBridgeW02014TestApiV1));
	if (!IsCompleteW02014TestApi(this->impl->w02_014_test_api)) return this->FailClosed(error, "W02-014 test bridge ABI rejected");
#endif

	if (!CallBridge("candidate bridge create", [this](W3DBridgeError *bridge_error) {
		return this->impl->api->create(&this->impl->handle, bridge_error);
	}, error) || this->impl->handle == 0) {
		return this->FailClosed(error, error.empty() ? "candidate bridge create returned an empty handle" : error);
	}

	/* The bridge takes narrow paths; std::filesystem keeps wide ones on Windows. */
	const std::string renderer_plugin = closure.renderer_plugin.string(), hlms_media_root = closure.hlms_media_root.string();
	const std::string pbs_disk_cache = closure.pbs_disk_cache.string(), unlit_disk_cache = closure.unlit_disk_cache.string();
	const W3DBridgeConfig config{
		sizeof(W3DBridgeConfig), W3D_CANDIDATE_BRIDGE_ABI_VERSION, static_cast<uint64_t>(borrowed_view_handle),
		{logical.width, logical.height}, {drawable.width, drawable.height}, generation,
		static_cast<uint64_t>(reinterpret_cast<uintptr_t>(renderer_plugin.c_str())),
		static_cast<uint64_t>(reinterpret_cast<uintptr_t>(hlms_media_root.c_str())),
		static_cast<uint64_t>(reinterpret_cast<uintptr_t>(pbs_disk_cache.c_str())),
		static_cast<uint64_t>(reinterpret_cast<uintptr_t>(unlit_disk_cache.c_str()))};
	if (!CallBridge("candidate bridge initialise", [this, &config](W3DBridgeError *bridge_error) {
		if (this->impl->voxel_api != nullptr) return this->impl->voxel_api->initialise(this->impl->handle, &config, bridge_error);
		return this->impl->api->initialise(this->impl->handle, &config, bridge_error);
	}, error)) {
		return this->FailClosed(error, error);
	}

	this->impl->generation = generation;
	this->impl->initialised = true;
	this->impl->mesh_thread.Claim();
	this->impl->last_present_witness = {};
	this->impl->has_last_present_witness = false;
	this->impl->last_present_metal_device_witness = {};
	this->impl->has_last_present_metal_device_witness = false;
	this->impl->last_cleanup_witness = {};
	this->impl->has_last_cleanup_witness = false;
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
	this->impl->w02_014_fault_arm = {};
	this->impl->w02_014_fault_armed = false;
	this->impl->last_w02_014_failure_witness = {};
	this->impl->has_last_w02_014_failure_witness = false;
#endif
	World3D::SetRendererAvailable(true);
	const char *enabled = std::getenv("OPENTTD_V2_VISUAL_CAPTURE");
	if (enabled == nullptr || std::string_view(enabled) != "1") return true;
	auto visual_entry = reinterpret_cast<W3DBridgeGetVisualApiV1Fn>(GetLoader().symbol(this->impl->image, "World3DCandidateBridgeGetVisualApiV1"));
	const auto *visual_api = visual_entry == nullptr ? nullptr : visual_entry(1u, sizeof(W3DBridgeVisualApiV1));
	if (!visual_api || visual_api->version != 1 || visual_api->size < sizeof(*visual_api) || !visual_api->enable || !visual_api->capture)
		return this->FailClosed(error,"visual capture extension unavailable");
	if (!CallBridge("enable visual capture",[&](W3DBridgeError *failure) { return visual_api->enable(this->impl->handle,generation,failure); },error))
		return this->FailClosed(error,error);
	return true;
}

bool World3DRuntimeOwner::Present(const World3DRuntimeOverlay &overlay, std::string &error)
{
	return this->PresentInternal(overlay, nullptr, error);
}

bool World3DRuntimeOwner::Present(const World3DRuntimeOverlay &overlay, const World3DRuntimeCamera &camera, std::string &error)
{
	return this->PresentInternal(overlay, &camera, error);
}

bool World3DRuntimeOwner::PresentInternal(const World3DRuntimeOverlay &overlay, const World3DRuntimeCamera *camera, std::string &error)
{
	error.clear();
	if (!World3D::Frontend::ProcessRenderGuard().RecordClassicWork(World3D::Frontend::ClassicWork::GuiUpload)) {
		error = "Classic GUI framebuffer upload is forbidden in V2";
		return false; // Do not enter the legacy FailClosed/Classic fallback path.
	}
	if (!this->impl->initialised || !this->impl->active || !ValidOverlay(overlay) || overlay.generation != this->impl->generation) {
		return this->FailClosed(error, "runtime owner presentation arguments rejected");
	}
	W3DBridgeCamera bridge_camera{};
	if (camera != nullptr) {
		if (!World3DValidateRuntimeCamera(*camera, this->impl->logical, this->impl->drawable, this->impl->generation)) {
			return this->FailClosed(error, "runtime owner camera snapshot rejected");
		}
		if (this->impl->camera_api == nullptr) {
			auto entry = reinterpret_cast<W3DBridgeGetCameraApiV1Fn>(GetLoader().symbol(this->impl->image, W3D_CANDIDATE_BRIDGE_CAMERA_ENTRY_POINT));
			this->impl->camera_api = entry == nullptr ? nullptr : entry(W3D_CANDIDATE_BRIDGE_CAMERA_ABI_VERSION, sizeof(W3DBridgeCameraApiV1));
		}
		if (this->impl->camera_api == nullptr || this->impl->camera_api->version != W3D_CANDIDATE_BRIDGE_CAMERA_ABI_VERSION ||
			this->impl->camera_api->size < sizeof(W3DBridgeCameraApiV1) || this->impl->camera_api->present_camera == nullptr) {
			return this->FailClosed(error, "candidate bridge camera ABI rejected");
		}
		bridge_camera = CopyCamera(*camera);
	}
	const W3DBridgeOverlay bridge_overlay{
		static_cast<uint64_t>(reinterpret_cast<uintptr_t>(overlay.premultiplied_rgba8)), overlay.pitch_pixels,
		overlay.dirty.left, overlay.dirty.top, overlay.dirty.right, overlay.dirty.bottom, overlay.generation};
	World3DRuntimeFrameWitness before{};
	if (!ReadFrameWitness(this->impl->api, this->impl->handle, before, error)) return this->FailClosed(error, error);
	World3DRuntimeMetalDeviceWitness metal_before{};
	if (!ReadMetalDeviceWitness(this->impl->api, this->impl->handle, metal_before, error)) return this->FailClosed(error, error);
	if (!CallBridge("candidate bridge present", [this, &bridge_overlay, &bridge_camera, camera](W3DBridgeError *bridge_error) {
		if (camera != nullptr) return this->impl->camera_api->present_camera(this->impl->handle, &bridge_overlay, &bridge_camera, bridge_error);
		return this->impl->api->present(this->impl->handle, &bridge_overlay, bridge_error);
	}, error)) {
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
		if (this->impl->w02_014_fault_armed) {
			World3DRuntimeW02014FailureWitness failure{};
			const World3DRuntimeW02014FaultArm arm = this->impl->w02_014_fault_arm;
			this->impl->w02_014_fault_armed = false;
			this->impl->w02_014_fault_arm = {};
			std::string witness_error;
			if (ReadW02014FailureWitness(this->impl->w02_014_test_api, this->impl->handle, failure, witness_error) &&
				IsCompleteW02014FailureWitness(failure, arm) &&
				error == "candidate bridge present: W02-014-test-renderer-failure:metal-next-drawable-unavailable") {
				this->impl->last_w02_014_failure_witness = failure;
				this->impl->has_last_w02_014_failure_witness = true;
			} else {
				error = witness_error.empty() ? "W02-014 test fault did not produce a complete native failure witness" : witness_error;
			}
		}
#endif
		return this->FailClosed(error, error);
	}
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
	if (this->impl->w02_014_fault_armed) {
		this->impl->w02_014_fault_armed = false;
		this->impl->w02_014_fault_arm = {};
		return this->FailClosed(error, "W02-014 test fault was not consumed by its exact next present");
	}
#endif
	World3DRuntimeFrameWitness after{};
	if (!ReadFrameWitness(this->impl->api, this->impl->handle, after, error)) return this->FailClosed(error, error);
	World3DRuntimeMetalDeviceWitness metal_after{};
	if (!ReadMetalDeviceWitness(this->impl->api, this->impl->handle, metal_after, error)) return this->FailClosed(error, error);
	const uint32_t present_rejection_mask = World3DRuntimePresentRejectionMask(before, after, this->impl->generation);
	if (present_rejection_mask != 0) {
		return this->FailClosed(error, PresentWitnessFailureReason(present_rejection_mask, before, after));
	}
	if (!SameMetalDevice(metal_before, metal_after)) return this->FailClosed(error, "candidate bridge Metal device identity changed during present");
	this->impl->last_present_witness = after;
	this->impl->has_last_present_witness = true;
	this->impl->last_present_metal_device_witness = metal_after;
	this->impl->has_last_present_metal_device_witness = true;
	return true;
}

bool World3DRuntimeOwner::PresentVoxel(const World3DRuntimeCamera &camera, std::string &error)
{
	error.clear();
	if (!this->impl->initialised || !this->impl->active || this->impl->voxel_api == nullptr ||
		!World3DValidateRuntimeCamera(camera, this->impl->logical, this->impl->drawable, this->impl->generation))
		return this->FailClosed(error, "voxel presentation state/camera rejected");
	World3DRuntimeFrameWitness before{}, after{};
	World3DRuntimeMetalDeviceWitness metal_before{}, metal_after{};
	if (!ReadFrameWitness(this->impl->api, this->impl->handle, before, error) ||
		!ReadMetalDeviceWitness(this->impl->api, this->impl->handle, metal_before, error)) return this->FailClosed(error, error);
	const auto view = CopyCamera(camera);
	if (!CallBridge("voxel present", [this, &view](W3DBridgeError *result) {
		return this->impl->voxel_api->present(this->impl->handle, &view, result);
	}, error) || !ReadFrameWitness(this->impl->api, this->impl->handle, after, error) ||
		!ReadMetalDeviceWitness(this->impl->api, this->impl->handle, metal_after, error)) return this->FailClosed(error, error);
	if (!World3DValidateVoxelPresent(before, after, this->impl->generation) || !metal_after.available || !SameMetalDevice(metal_before, metal_after))
		return this->FailClosed(error, "voxel present witness rejected");
	this->impl->last_present_witness = after;
	this->impl->has_last_present_witness = true;
	this->impl->last_present_metal_device_witness = metal_after;
	this->impl->has_last_present_metal_device_witness = true;
	return true;
}

bool World3DRuntimeOwner::ReadbackRGBA8(std::vector<uint8_t> &pixels, World3DRuntimeExtent &extent, std::string &error)
{
	error.clear();
	if (!this->impl->active || !this->impl->has_last_present_witness) {
		error = "composed screenshot is unavailable";
		return false;
	}
	auto entry = reinterpret_cast<W3DBridgeGetScreenshotApiV1Fn>(GetLoader().symbol(this->impl->image, "World3DCandidateBridgeGetScreenshotApiV1"));
	const W3DBridgeScreenshotApiV1 *api = entry == nullptr ? nullptr : entry(1u, sizeof(W3DBridgeScreenshotApiV1));
	if (api == nullptr || api->version != 1u || api->size < sizeof(W3DBridgeScreenshotApiV1) || api->readback_rgba8 == nullptr) {
		error = "composed screenshot bridge extension unavailable";
		return false;
	}
	std::vector<uint8_t> captured(size_t(this->impl->drawable.width) * this->impl->drawable.height * 4);
	W3DBridgeExtent actual{};
	if (!CallBridge("candidate composed screenshot", [this, api, &captured, &actual](W3DBridgeError *bridge_error) {
		return api->readback_rgba8(this->impl->handle, this->impl->generation,
			static_cast<uint64_t>(reinterpret_cast<uintptr_t>(captured.data())), captured.size(), &actual, bridge_error);
	}, error)) return false;
	if (actual.width != this->impl->drawable.width || actual.height != this->impl->drawable.height) {
		error = "composed screenshot extent mismatch";
		return false;
	}
	pixels = std::move(captured);
	extent = {actual.width, actual.height};
	return true;
}

bool World3DRuntimeOwner::CaptureVisual(World3DVisualCapture &output, std::string &error)
{
	error.clear();
	if (!this->impl->mesh_thread.Admit("visual capture") || !this->impl->active || !this->impl->has_last_present_witness ||
		!World3DVisualCaptureAdmitted(true,this->impl->generation,this->impl->generation,this->impl->last_present_witness.present_sequence,
			this->impl->drawable.width,this->impl->drawable.height,false)) {
		error="visual capture requires a current bounded active native frame"; return false;
	}
	auto entry=reinterpret_cast<W3DBridgeGetVisualApiV1Fn>(GetLoader().symbol(this->impl->image,"World3DCandidateBridgeGetVisualApiV1"));
	const auto *api=entry ? entry(1u,sizeof(W3DBridgeVisualApiV1)) : nullptr;
	if(!api || api->version!=1 || api->size<sizeof(*api) || !api->capture) { error="visual capture extension unavailable"; return false; }
	World3DRuntimeFrameWitness before{},after{};
	if(!ReadFrameWitness(this->impl->api,this->impl->handle,before,error)) return false;
	const size_t count=size_t(this->impl->drawable.width)*this->impl->drawable.height;
	World3DVisualCapture captured; captured.colour.resize(count*4); captured.ids.rgba.resize(count*4); captured.depth.resize(count);
	std::vector<W3DBridgeVisualKey> keys(65535);
	const auto address=[](auto &v) { return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(v.data())); };
	W3DBridgeVisualOutput wire{sizeof(W3DBridgeVisualOutput),1u,address(captured.colour),address(captured.ids.rgba),address(captured.depth),address(keys),count,keys.size(),{},0,0,0};
	if(!CallBridge("native visual capture",[&](W3DBridgeError *failure) {
		return api->capture(this->impl->handle,this->impl->generation,before.present_sequence,&wire,failure);
	},error)) return false;
	if(!ReadFrameWitness(this->impl->api,this->impl->handle,after,error)) return false;
	if(!HasStableResources(before,after) || before.present_sequence!=after.present_sequence || before.render_sequence!=after.render_sequence ||
		wire.present_sequence!=before.present_sequence || wire.extent.width!=this->impl->drawable.width || wire.extent.height!=this->impl->drawable.height ||
		wire.key_count>keys.size() || wire.reverse_depth>1) { error="visual capture changed native identities/sequence or output extent"; return false; }
	std::vector<World3D::Scene::SemanticKey> decoded;
	for(size_t i=0;i<wire.key_count;++i) {
		const auto &key=keys[i]; if(key.category>8 || key.layer>6 || key.reserved) { error="visual semantic key rejected"; return false; }
		decoded.push_back({{static_cast<World3D::RenderObjectCategory>(key.category),key.authoritative_id,key.generation},static_cast<World3D::Scene::RenderLayer>(key.layer)});
	}
	const auto table=World3D::Scene::SemanticIdTable::Build(decoded);
	if(!table || table->Keys().size()!=decoded.size() || !std::equal(decoded.begin(),decoded.end(),table->Keys().begin())) {
		error="visual semantic key ordering rejected"; return false;
	}
	for(size_t i=0;i<count;++i) {
		const auto *rgb=captured.ids.rgba.data()+4*i;
		if((rgb[0] || rgb[1] || rgb[2]) && !table->Decode({rgb[0],rgb[1],rgb[2]})) { error="visual ID index rejected"; return false; }
		if(!std::isfinite(captured.depth[i]) || captured.depth[i]<0 || captured.depth[i]>1) { error="visual depth rejected"; return false; }
	}
	captured.ids.width=wire.extent.width; captured.ids.height=wire.extent.height; captured.ids.table=*table;
	captured.generation=before.generation; captured.present_sequence=before.present_sequence; captured.reverse_depth=wire.reverse_depth!=0;
	output=std::move(captured); return true;
}

namespace {
W3DBridgeMeshDescriptor MeshWire(const World3D::Scene::MeshDescriptor &mesh, bool dynamic, uint64_t generation)
{
	const auto address = [](const auto &stream) { return static_cast<uint64_t>(reinterpret_cast<uintptr_t>(stream.data())); };
	return {sizeof(W3DBridgeMeshDescriptor),1u,generation,mesh.positions.size(),mesh.indices.size(),dynamic ? 1u : 0u,mesh.tangents.empty() ? 0u : 1u,
		address(mesh.positions),address(mesh.normals),address(mesh.uv0),address(mesh.colours),address(mesh.company_mask),address(mesh.indices),address(mesh.tangents),
		{mesh.bounds.min.x,mesh.bounds.min.y,mesh.bounds.min.z,mesh.bounds.max.x,mesh.bounds.max.y,mesh.bounds.max.z}};
}
template <typename Call>
World3D::Backend::Status CallMeshBridge(Call call)
{
	uint32_t category = 0; std::string message;
	if (CallBridge("candidate mesh extension",[&](W3DBridgeError *error) { return call(&category,error); },message)) return World3D::Backend::Status::Ok();
	const auto mapped = category >= 1 && category <= 6 ? static_cast<World3D::Backend::ErrorCategory>(category-1) : World3D::Backend::ErrorCategory::Internal;
	return World3D::Backend::Failure(mapped,std::move(message));
}
}

World3D::Backend::Status World3DRuntimeOwner::LoadMeshApi()
{
	using namespace World3D::Backend;
	const Status admitted = this->impl->mesh_thread.Admit("runtime mesh resource");
	if (!admitted) return admitted;
	if (!this->impl->initialised) return Failure(ErrorCategory::Internal,"runtime mesh resource requires an initialized compositor");
	if (this->impl->mesh_api == nullptr) {
		auto entry = reinterpret_cast<W3DBridgeGetMeshApiV1Fn>(GetLoader().symbol(this->impl->image,W3D_CANDIDATE_BRIDGE_MESH_ENTRY_POINT));
		if (entry == nullptr) return Failure(ErrorCategory::Unsupported,"candidate mesh extension is unavailable");
		this->impl->mesh_api = entry(1u,sizeof(W3DBridgeMeshApiV1));
	}
	const auto *api = this->impl->mesh_api;
	if (api == nullptr || api->size != sizeof(*api) || api->version != 1u || api->create_mesh == nullptr || api->update_mesh == nullptr || api->destroy_mesh == nullptr || api->mesh_info == nullptr) return Failure(ErrorCategory::Unsupported,"candidate mesh extension ABI rejected");
	return Status::Ok();
}

World3D::Backend::Result<uint64_t> World3DRuntimeOwner::NativeTextureCount()
{
	const auto admitted = this->LoadTextureApi(); if (!admitted) return admitted.GetError();
	uint64_t count = 0;
	const auto status = CallMeshBridge([&](uint32_t *category,W3DBridgeError *error) {
		return this->impl->texture_api->texture_count(this->impl->handle,this->impl->generation,&count,category,error);
	});
	if (!status) return status.GetError();
	return count;
}

World3D::Backend::Status World3DRuntimeOwner::LoadTextureApi()
{
	using namespace World3D::Backend;
	const auto admitted = this->impl->mesh_thread.Admit("runtime texture resource");
	if (!admitted) return admitted;
	if (!this->impl->initialised) return Failure(ErrorCategory::Internal,"runtime texture requires initialized compositor");
	if (!this->impl->texture_api) {
		auto entry = reinterpret_cast<W3DBridgeGetTextureApiV1Fn>(GetLoader().symbol(this->impl->image,W3D_CANDIDATE_BRIDGE_TEXTURE_ENTRY_POINT));
		if (!entry) return Failure(ErrorCategory::Unsupported,"candidate texture extension unavailable");
		this->impl->texture_api = entry(1u,sizeof(W3DBridgeTextureApiV1));
	}
	const auto *api = this->impl->texture_api;
	if (!api || api->size != sizeof(*api) || api->version != 1 || !api->create_texture || !api->update_texture || !api->destroy_texture || !api->texture_count)
		return Failure(ErrorCategory::Unsupported,"candidate texture ABI rejected");
	return Status::Ok();
}

World3D::Backend::Result<uint64_t> World3DRuntimeOwner::CreateNativeTexture(const World3D::Scene::TextureDescriptor &descriptor, bool dynamic)
{
	using namespace World3D::Backend;
	const auto admitted = this->LoadTextureApi(); if (!admitted) return admitted.GetError();
	if (!World3D::Scene::ValidateTextureDescriptor(descriptor)) return Error(ErrorCategory::InvalidData,"invalid texture descriptor");
	const auto wire = World3DTextureToWire(descriptor,this->impl->generation);
	uint64_t token = 0;
	const auto status = CallMeshBridge([&](uint32_t *category,W3DBridgeError *error) {
		return this->impl->texture_api->create_texture(this->impl->handle,&wire,dynamic ? 1u : 0u,&token,category,error);
	});
	if (!status) return status.GetError();
	if (!token) return Error(ErrorCategory::Internal,"texture bridge returned zero token");
	return token;
}

World3D::Backend::Status World3DRuntimeOwner::UpdateNativeTexture(uint64_t token, const World3D::Scene::TextureDescriptor &descriptor)
{
	using namespace World3D::Backend;
	const auto admitted = this->LoadTextureApi(); if (!admitted) return admitted;
	if (!World3D::Scene::ValidateTextureDescriptor(descriptor)) return Failure(ErrorCategory::InvalidData,"invalid texture descriptor");
	const auto wire = World3DTextureToWire(descriptor,this->impl->generation);
	return CallMeshBridge([&](uint32_t *category,W3DBridgeError *error) {
		return this->impl->texture_api->update_texture(this->impl->handle,token,&wire,category,error);
	});
}

World3D::Backend::Status World3DRuntimeOwner::DestroyNativeTexture(uint64_t token)
{
	const auto admitted = this->LoadTextureApi(); if (!admitted) return admitted;
	return CallMeshBridge([&](uint32_t *category,W3DBridgeError *error) {
		return this->impl->texture_api->destroy_texture(this->impl->handle,this->impl->generation,token,category,error);
	});
}

World3D::Backend::Status World3DRuntimeOwner::LoadMaterialApi()
{
	using namespace World3D::Backend;
	const auto admitted = this->impl->mesh_thread.Admit("runtime material resource");
	if (!admitted) return admitted;
	if (!this->impl->initialised) return Failure(ErrorCategory::Internal,"runtime material requires initialized compositor");
	if (!this->impl->material_api) {
		auto entry = reinterpret_cast<W3DBridgeGetMaterialApiV1Fn>(GetLoader().symbol(this->impl->image,W3D_CANDIDATE_BRIDGE_MATERIAL_ENTRY_POINT));
		if (!entry) return Failure(ErrorCategory::Unsupported,"candidate material extension unavailable");
		this->impl->material_api = entry(1u,sizeof(W3DBridgeMaterialApiV1));
	}
	const auto *api = this->impl->material_api;
	if (!api || api->size != sizeof(*api) || api->version != 1 || !api->create_material || !api->destroy_material) return Failure(ErrorCategory::Unsupported,"candidate material ABI rejected");
	return Status::Ok();
}

World3D::Backend::Result<uint64_t> World3DRuntimeOwner::CreateNativeMaterial(const World3D::Scene::MaterialDescriptor &d)
{
	using namespace World3D::Backend;
	const auto admitted = this->LoadMaterialApi(); if (!admitted) return admitted.GetError();
	if (!World3D::Scene::ValidateMaterialDescriptor(d) || d.texture) return Error(ErrorCategory::InvalidData,"invalid material or unresolved texture");
	W3DBridgeMaterialDescriptor wire{sizeof(wire),1u,this->impl->generation,d.texture.Value(),
		{d.base_colour[0],d.base_colour[1],d.base_colour[2],d.base_colour[3]},d.roughness,d.metalness,d.alpha_cutoff,
		static_cast<uint32_t>(d.mode),(d.double_sided ? 1u : 0u) | (d.cast_shadows ? 2u : 0u) | (d.receive_shadows ? 4u : 0u) | (d.own_light ? 8u : 0u) | (d.sky_cloud ? 16u : 0u) | (d.cloud_shadow ? 32u : 0u) | (d.water_shine ? 64u : 0u),0u};
	uint64_t token = 0; uint32_t category = 0; std::string message;
	if (!CallBridge("candidate material create",[&](W3DBridgeError *error) { return this->impl->material_api->create_material(this->impl->handle,&wire,&token,&category,error); },message)) {
		return Error(category >= 1 && category <= 6 ? static_cast<ErrorCategory>(category-1) : ErrorCategory::Internal,std::move(message));
	}
	if (!token) return Error(ErrorCategory::Internal,"material bridge returned zero token");
	return token;
}

World3D::Backend::Result<uint64_t> World3DRuntimeOwner::CreateNativeIndexedMaterial(const World3D::Scene::MaterialDescriptor &d, uint64_t index_token, uint64_t palette_token)
{
	using namespace World3D::Backend;
	const auto admitted=this->LoadMaterialApi(); if (!admitted) return admitted.GetError();
	const auto wire=World3DIndexedMaterialToWire(d,this->impl->generation,index_token,palette_token);
	const auto valid=World3DCopyIndexedMaterialFromWire(wire,this->impl->generation); if (!valid) return valid.GetError();
	if (!this->impl->indexed_material_api) {
		auto entry=reinterpret_cast<W3DBridgeGetIndexedMaterialApiV1Fn>(GetLoader().symbol(this->impl->image,W3D_CANDIDATE_BRIDGE_INDEXED_MATERIAL_ENTRY_POINT));
		if (!entry) return Error(ErrorCategory::Unsupported,"candidate indexed material extension unavailable");
		this->impl->indexed_material_api=entry(1u,sizeof(W3DBridgeIndexedMaterialApiV1));
	}
	const auto *api=this->impl->indexed_material_api;
	if (!api || api->size!=sizeof(*api) || api->version!=1 || !api->create_indexed_material) return Error(ErrorCategory::Unsupported,"candidate indexed material ABI rejected");
	uint64_t token=0;
	const auto status=CallMeshBridge([&](uint32_t *category,W3DBridgeError *error) {
		return api->create_indexed_material(this->impl->handle,&wire,&token,category,error);
	});
	if (!status) return status.GetError();
	if (!token) return Error(ErrorCategory::Internal,"indexed material bridge returned zero token");
	return token;
}

World3D::Backend::Status World3DRuntimeOwner::PublishIndexedMaterialCoverage(uint64_t material,uint64_t source_epoch,uint64_t palette_revision,uint64_t remap_revision)
{
	using namespace World3D::Backend;
	const auto admitted=this->LoadMaterialApi();if(!admitted)return admitted;
	const auto wire=World3DIndexedCoverageToWire(this->impl->generation,material,source_epoch,palette_revision,remap_revision);
	const auto valid=World3DCopyIndexedCoverageFromWire(wire,this->impl->generation);if(!valid)return valid.GetError();
	if(!this->impl->indexed_coverage_api) {
		auto entry=reinterpret_cast<W3DBridgeGetIndexedCoverageApiV1Fn>(GetLoader().symbol(this->impl->image,W3D_CANDIDATE_BRIDGE_INDEXED_COVERAGE_ENTRY_POINT));
		if(!entry)return Failure(ErrorCategory::Unsupported,"candidate indexed coverage extension unavailable");
		this->impl->indexed_coverage_api=entry(1u,sizeof(W3DBridgeIndexedCoverageApiV1));
	}
	const auto *api=this->impl->indexed_coverage_api;
	if(!api || api->size!=sizeof(*api) || api->version!=1 || !api->publish_coverage)return Failure(ErrorCategory::Unsupported,"candidate indexed coverage ABI rejected");
	return CallMeshBridge([&](uint32_t *category,W3DBridgeError *error){return api->publish_coverage(this->impl->handle,&wire,category,error);});
}

World3D::Backend::Status World3DRuntimeOwner::DestroyNativeMaterial(uint64_t token)
{
	using namespace World3D::Backend;
	const auto admitted = this->LoadMaterialApi(); if (!admitted) return admitted;
	uint32_t category = 0; std::string message;
	if (CallBridge("candidate material destroy",[&](W3DBridgeError *error) { return this->impl->material_api->destroy_material(this->impl->handle,this->impl->generation,token,&category,error); },message)) return Status::Ok();
	return Failure(category >= 1 && category <= 6 ? static_cast<ErrorCategory>(category-1) : ErrorCategory::Internal,std::move(message));
}

namespace {
W3DBridgeInstanceDescriptor InstanceWire(const World3D::Scene::InstanceBatch &batch,uint64_t generation,uint64_t mesh,uint64_t material)
{
	static_assert(sizeof(World3D::Scene::PackedInstance) == 96);
	return {sizeof(W3DBridgeInstanceDescriptor),1u,generation,mesh,material,batch.key.mesh.Value(),batch.key.material.Value(),batch.instances.size(),
		static_cast<uint64_t>(reinterpret_cast<uintptr_t>(batch.instances.data())),static_cast<uint32_t>(batch.key.layer),
		(batch.key.cast_shadows ? 1u : 0u) | (batch.key.receive_shadows ? 2u : 0u),batch.key.lod,0u};
}
template <typename Call>
World3D::Backend::Status CallInstanceBridge(Call call)
{
	using namespace World3D::Backend;
	uint32_t category = 0; std::string message;
	if (CallBridge("candidate instance extension",[&](W3DBridgeError *error) { return call(&category,error); },message)) return Status::Ok();
	return Failure(category >= 1 && category <= 6 ? static_cast<ErrorCategory>(category-1) : ErrorCategory::Internal,std::move(message));
}
}

World3D::Backend::Status World3DRuntimeOwner::LoadInstanceApi()
{
	using namespace World3D::Backend;
	const auto admitted = this->impl->mesh_thread.Admit("runtime instance resource"); if (!admitted) return admitted;
	if (!this->impl->initialised) return Failure(ErrorCategory::Internal,"runtime instances require initialized compositor");
	if (!this->impl->instance_api) {
		auto entry = reinterpret_cast<W3DBridgeGetInstanceApiV1Fn>(GetLoader().symbol(this->impl->image,W3D_CANDIDATE_BRIDGE_INSTANCE_ENTRY_POINT));
		if (!entry) return Failure(ErrorCategory::Unsupported,"candidate instance extension unavailable");
		this->impl->instance_api = entry(1u,sizeof(W3DBridgeInstanceApiV1));
	}
	const auto *api = this->impl->instance_api;
	if (!api || api->size != sizeof(*api) || api->version != 1 || !api->create_instances || !api->update_instances || !api->destroy_instances) return Failure(ErrorCategory::Unsupported,"candidate instance ABI rejected");
	return Status::Ok();
}

World3D::Backend::Result<uint64_t> World3DRuntimeOwner::CreateNativeInstances(uint64_t mesh,uint64_t material,const World3D::Scene::InstanceBatch &batch)
{
	using namespace World3D::Backend;
	const auto admitted = this->LoadInstanceApi(); if (!admitted) return admitted.GetError();
	const auto wire = InstanceWire(batch,this->impl->generation,mesh,material); uint64_t token = 0;
	const auto created = CallInstanceBridge([&](uint32_t *category,W3DBridgeError *error) { return this->impl->instance_api->create_instances(this->impl->handle,&wire,&token,category,error); });
	if (!created) return created.GetError();
	if (!token) return Error(ErrorCategory::Internal,"instance bridge returned zero token");
	return token;
}
World3D::Backend::Status World3DRuntimeOwner::UpdateNativeInstances(uint64_t token,const World3D::Scene::InstanceBatch &batch)
{
	const auto admitted = this->LoadInstanceApi(); if (!admitted) return admitted;
	const auto wire = InstanceWire(batch,this->impl->generation,0,0);
	return CallInstanceBridge([&](uint32_t *category,W3DBridgeError *error) { return this->impl->instance_api->update_instances(this->impl->handle,token,&wire,category,error); });
}
World3D::Backend::Status World3DRuntimeOwner::DestroyNativeInstances(uint64_t token)
{
	const auto admitted = this->LoadInstanceApi(); if (!admitted) return admitted;
	return CallInstanceBridge([&](uint32_t *category,W3DBridgeError *error) { return this->impl->instance_api->destroy_instances(this->impl->handle,this->impl->generation,token,category,error); });
}

namespace {
W3DBridgeObjectDescriptor ObjectWire(const World3D::Backend::ObjectDescriptor &object,uint64_t generation,uint64_t mesh,uint64_t material)
{
	const auto &t=object.transform;
	return {sizeof(W3DBridgeObjectDescriptor),1u,generation,mesh,material,object.mesh.Value(),object.material.Value(),object.key.generation,
		static_cast<uint32_t>(object.key.category),object.key.authoritative_id,static_cast<uint32_t>(object.layer),0,
		{t.translation.x,t.translation.y,t.translation.z},{t.rotation.x,t.rotation.y,t.rotation.z,t.rotation.w},{t.scale.x,t.scale.y,t.scale.z}};
}
template <typename Call>
World3D::Backend::Status CallObjectBridge(Call call)
{
	using namespace World3D::Backend;
	uint32_t category=0; std::string message;
	if (CallBridge("candidate object extension",[&](W3DBridgeError *error) { return call(&category,error); },message)) return Status::Ok();
	return Failure(category>=1 && category<=6 ? static_cast<ErrorCategory>(category-1) : ErrorCategory::Internal,std::move(message));
}
}

World3D::Backend::Status World3DRuntimeOwner::LoadObjectApi()
{
	using namespace World3D::Backend;
	const auto admitted = this->impl->mesh_thread.Admit("runtime object resource"); if (!admitted) return admitted;
	if (!this->impl->initialised) return Failure(ErrorCategory::Internal,"runtime objects require initialized compositor");
	if (!this->impl->object_api) {
		auto entry = reinterpret_cast<W3DBridgeGetObjectApiV1Fn>(GetLoader().symbol(this->impl->image,W3D_CANDIDATE_BRIDGE_OBJECT_ENTRY_POINT));
		if (!entry) return Failure(ErrorCategory::Unsupported,"candidate object extension unavailable");
		this->impl->object_api = entry(1u,sizeof(W3DBridgeObjectApiV1));
	}
	const auto *api = this->impl->object_api;
	if (!api || api->size != sizeof(*api) || api->version != 1 || !api->create_object || !api->update_object || !api->destroy_object) return Failure(ErrorCategory::Unsupported,"candidate object ABI rejected");
	return Status::Ok();
}

World3D::Backend::Result<uint64_t> World3DRuntimeOwner::CreateNativeObject(uint64_t mesh,uint64_t material,const World3D::Backend::ObjectDescriptor &batch)
{
	using namespace World3D::Backend;
	const auto admitted = this->LoadObjectApi(); if (!admitted) return admitted.GetError();
	const auto wire = ObjectWire(batch,this->impl->generation,mesh,material); uint64_t token = 0;
	const auto created = CallObjectBridge([&](uint32_t *category,W3DBridgeError *error) { return this->impl->object_api->create_object(this->impl->handle,&wire,&token,category,error); });
	if (!created) return created.GetError();
	if (!token) return Error(ErrorCategory::Internal,"object bridge returned zero token");
	return token;
}
World3D::Backend::Status World3DRuntimeOwner::UpdateNativeObject(uint64_t token,const World3D::Backend::ObjectDescriptor &batch)
{
	const auto admitted = this->LoadObjectApi(); if (!admitted) return admitted;
	const auto wire = ObjectWire(batch,this->impl->generation,0,0);
	return CallObjectBridge([&](uint32_t *category,W3DBridgeError *error) { return this->impl->object_api->update_object(this->impl->handle,token,&wire,category,error); });
}
World3D::Backend::Status World3DRuntimeOwner::DestroyNativeObject(uint64_t token)
{
	const auto admitted = this->LoadObjectApi(); if (!admitted) return admitted;
	return CallObjectBridge([&](uint32_t *category,W3DBridgeError *error) { return this->impl->object_api->destroy_object(this->impl->handle,this->impl->generation,token,category,error); });
}

namespace {
template <typename Call>
World3D::Backend::Status CallFenceBridge(Call call)
{
	using namespace World3D::Backend;
	uint32_t category=0; std::string message;
	if (CallBridge("candidate frame fence",[&](W3DBridgeError *error) { return call(&category,error); },message)) return Status::Ok();
	return Failure(category>=1 && category<=6 ? static_cast<ErrorCategory>(category-1) : ErrorCategory::Internal,std::move(message));
}
}
World3D::Backend::Status World3DRuntimeOwner::LoadFenceApi()
{
	using namespace World3D::Backend;
	const auto admitted=this->impl->mesh_thread.Admit("runtime frame fence"); if (!admitted) return admitted;
	if (!this->impl->initialised) return Failure(ErrorCategory::Internal,"frame fence requires initialized compositor");
	if (!this->impl->fence_api) {
		auto entry=reinterpret_cast<W3DBridgeGetFenceApiV1Fn>(GetLoader().symbol(this->impl->image,W3D_CANDIDATE_BRIDGE_FENCE_ENTRY_POINT));
		if (!entry) return Failure(ErrorCategory::Unsupported,"candidate fence extension unavailable");
		this->impl->fence_api=entry(1,sizeof(W3DBridgeFenceApiV1));
	}
	const auto *api=this->impl->fence_api;
	if (!api || api->size!=sizeof(*api) || api->version!=1 || !api->progress || !api->wait_idle) return Failure(ErrorCategory::Unsupported,"candidate fence ABI rejected");
	return Status::Ok();
}
World3D::Backend::Result<World3D::Backend::FrameProgress> World3DRuntimeOwner::Progress()
{
	using namespace World3D::Backend;
	const auto admitted=this->LoadFenceApi(); if (!admitted) return admitted.GetError();
	W3DBridgeFrameProgress progress{sizeof(progress),1,0,0};
	const auto status=CallFenceBridge([&](uint32_t *category,W3DBridgeError *error) { return this->impl->fence_api->progress(this->impl->handle,this->impl->generation,&progress,category,error); });
	if (!status) return status.GetError();
	if (progress.size!=sizeof(progress) || progress.version!=1 || progress.completed>progress.submitted) return Error(ErrorCategory::Internal,"invalid native frame progress");
	return FrameProgress{progress.submitted,progress.completed};
}
World3D::Backend::Status World3DRuntimeOwner::WaitIdle()
{
	const auto admitted=this->LoadFenceApi(); if (!admitted) return admitted;
	return CallFenceBridge([&](uint32_t *category,W3DBridgeError *error) { return this->impl->fence_api->wait_idle(this->impl->handle,this->impl->generation,category,error); });
}

World3D::Backend::Result<uint64_t> World3DRuntimeOwner::CreateNativeMesh(const World3D::Scene::MeshDescriptor &mesh, bool dynamic)
{
	using namespace World3D::Backend;
	const Status admitted = this->LoadMeshApi(); if (!admitted) return admitted.GetError();
	if (!World3D::Scene::ValidateMeshDescriptor(mesh)) return Error(ErrorCategory::InvalidData,"invalid runtime mesh descriptor");
	const auto wire = MeshWire(mesh,dynamic,this->impl->generation); uint64_t token = 0;
	const Status result = CallMeshBridge([&](uint32_t *category,W3DBridgeError *error) { return this->impl->mesh_api->create_mesh(this->impl->handle,&wire,&token,category,error); });
	if (!result) return result.GetError();
	if (token == 0) return Error(ErrorCategory::Internal,"native mesh extension returned an empty token");
	return token;
}
World3D::Backend::Status World3DRuntimeOwner::UpdateNativeMesh(uint64_t token,const World3D::Scene::MeshDescriptor &mesh)
{
	using namespace World3D::Backend;
	const Status admitted = this->LoadMeshApi(); if (!admitted) return admitted;
	if (!World3D::Scene::ValidateMeshDescriptor(mesh)) return Failure(ErrorCategory::InvalidData,"invalid runtime mesh descriptor");
	const auto wire = MeshWire(mesh,true,this->impl->generation);
	return CallMeshBridge([&](uint32_t *category,W3DBridgeError *error) { return this->impl->mesh_api->update_mesh(this->impl->handle,token,&wire,category,error); });
}
World3D::Backend::Status World3DRuntimeOwner::DestroyNativeMesh(uint64_t token)
{
	const auto admitted = this->LoadMeshApi(); if (!admitted) return admitted;
	return CallMeshBridge([&](uint32_t *category,W3DBridgeError *error) { return this->impl->mesh_api->destroy_mesh(this->impl->handle,this->impl->generation,token,category,error); });
}
World3D::Backend::Result<World3D::Backend::MeshInfo> World3DRuntimeOwner::NativeMeshInfo(uint64_t token)
{
	using namespace World3D::Backend;
	const Status admitted = this->LoadMeshApi(); if (!admitted) return admitted.GetError();
	W3DBridgeMeshInfo info{}; info.size = sizeof(info); info.version = 1u;
	const auto result = CallMeshBridge([&](uint32_t *category,W3DBridgeError *error) { return this->impl->mesh_api->mesh_info(this->impl->handle,this->impl->generation,token,&info,category,error); });
	if (!result) return result.GetError();
	const World3D::Bounds3 bounds{{info.bounds[0],info.bounds[1],info.bounds[2]},{info.bounds[3],info.bounds[4],info.bounds[5]}};
	if (info.size != sizeof(info) || info.version != 1u || info.reserved != 0 || info.dynamic > 1 || (info.index_bits != 16 && info.index_bits != 32) || (info.vertex_stride != 56 && info.vertex_stride != 72) || !World3D::IsFinite(bounds)) return Error(ErrorCategory::Internal,"native mesh metadata rejected");
	return MeshInfo{static_cast<size_t>(info.vertices),static_cast<size_t>(info.index_count),info.vertex_stride,info.index_bits == 16 ? World3D::Scene::IndexWidth::Bits16 : World3D::Scene::IndexWidth::Bits32,info.dynamic != 0,bounds};
}

bool World3DRuntimeOwner::SetLandscape(bool enabled, std::string &error)
{
	error.clear();
	const auto admitted = this->impl->mesh_thread.Admit("runtime landscape selection");
	if (!admitted) { error=admitted.GetError().Message();return false; }
	if (!this->impl->initialised) { error="landscape selection requires initialized compositor";return false; }
	auto entry=reinterpret_cast<W3DBridgeGetSceneApiV1Fn>(GetLoader().symbol(this->impl->image,W3D_CANDIDATE_BRIDGE_SCENE_ENTRY_POINT));
	const auto *api=entry?entry(1u,sizeof(W3DBridgeSceneApiV1)):nullptr;
	if (!api || api->size!=sizeof(*api) || api->version!=1u || !api->set_landscape || !api->set_light) { error="candidate scene extension ABI rejected";return false; }
	return CallBridge("candidate landscape selection",[&](W3DBridgeError *bridge_error) { return api->set_landscape(this->impl->handle,this->impl->generation,enabled?1u:0u,bridge_error); },error);
}

bool World3DRuntimeOwner::SetLight(uint8_t shadows, std::optional<float> mirror, std::string &error)
{
	error.clear();
	const auto admitted = this->impl->mesh_thread.Admit("runtime light selection");
	if (!admitted) { error=admitted.GetError().Message();return false; }
	if (!this->impl->initialised) { error="light selection requires initialized compositor";return false; }
	auto entry=reinterpret_cast<W3DBridgeGetSceneApiV1Fn>(GetLoader().symbol(this->impl->image,W3D_CANDIDATE_BRIDGE_SCENE_ENTRY_POINT));
	const auto *api=entry?entry(1u,sizeof(W3DBridgeSceneApiV1)):nullptr;
	if (!api || api->size!=sizeof(*api) || api->version!=1u || !api->set_landscape || !api->set_light) { error="candidate scene extension ABI rejected";return false; }
	return CallBridge("candidate light selection",[&](W3DBridgeError *bridge_error) { return api->set_light(this->impl->handle,this->impl->generation,shadows,mirror?1u:0u,mirror.value_or(0),bridge_error); },error);
}

bool World3DRuntimeOwner::SetActive(bool active, std::string &error)
{
	error.clear();
	if (!this->impl->initialised) return this->FailClosed(error, "runtime owner is not initialised");
	if (this->impl->active == active) return true;
	if (!CallBridge("candidate bridge activation", [this, active](W3DBridgeError *bridge_error) {
		return this->impl->api->set_active(this->impl->handle, active ? 1u : 0u, bridge_error);
	}, error)) {
		return this->FailClosed(error, error);
	}
	this->impl->active = active;
	return true;
}

bool World3DRuntimeOwner::Shutdown(uint64_t generation, std::string &error)
{
	error.clear();
	if (this->impl->image == nullptr) {
		World3D::SetRendererAvailable(false);
		return true;
	}
	if (generation == 0 || generation != this->impl->generation) return this->FailClosed(error, "runtime owner shutdown generation rejected");
	if (this->impl->active && !this->SetActive(false, error)) return false;
	World3DRuntimeFrameWitness before{};
	if (!ReadFrameWitness(this->impl->api, this->impl->handle, before, error)) return this->FailClosed(error, error);
	if (!CallBridge("candidate bridge shutdown", [this, generation](W3DBridgeError *bridge_error) {
		return this->impl->api->shutdown(this->impl->handle, generation, bridge_error);
	}, error)) {
		return this->FailClosed(error, error);
	}
	World3DRuntimeFrameWitness after{};
	if (!ReadFrameWitness(this->impl->api, this->impl->handle, after, error)) return this->FailClosed(error, error);
	const bool voxel = this->impl->voxel_api != nullptr;
	const bool released_voxel = voxel && World3DValidateVoxelResources(before, generation, false) &&
		before.render_sequence == before.present_sequence && after.generation == 0 && HasZeroResources(after) &&
		HasReleasedRendererCounts(before, after) && after.upload_sequence == 0 &&
		after.render_sequence == before.render_sequence && after.present_sequence == before.present_sequence;
	if (voxel ? !released_voxel : !IsVerifiedShutdown(before, after, generation)) return this->FailClosed(error, "candidate bridge shutdown witness rejected");
	this->impl->api->destroy(this->impl->handle);
	this->impl->handle = 0;
	this->impl->api = nullptr;
	this->impl->voxel_api = nullptr;
	void *const image = this->impl->image;
	this->impl->image = nullptr;
	if (GetLoader().close(image) != 0) return this->FailClosed(error, "candidate bridge dlclose failed");
	this->impl->generation = 0;
	this->impl->initialised = false;
	this->impl->active = false;
	this->impl->last_cleanup_witness = CopyCleanupWitness(after);
	this->impl->has_last_cleanup_witness = true;
	World3D::SetRendererAvailable(false);
	return true;
}

bool World3DRuntimeOwner::GetResourceCounts(World3DResourceCounts &counts, std::string &error)
{
	counts = {}; error.clear();
	const auto admitted = this->impl->mesh_thread.Admit("native resource counts");
	if (!admitted || !this->impl->initialised) { error = "resource counts require the initialized owner thread"; return false; }
	auto entry = reinterpret_cast<W3DBridgeGetResourceApiV1Fn>(GetLoader().symbol(this->impl->image,"World3DCandidateBridgeGetResourceApiV1"));
	const auto *api = entry ? entry(1u,sizeof(W3DBridgeResourceApiV1)) : nullptr;
	if (!api || api->version != 1 || api->size < sizeof(*api) || !api->get_counts) { error = "resource count extension unavailable"; return false; }
	W3DBridgeResourceCounts wire{};
	if (!CallBridge("native resource counts",[&](W3DBridgeError *failure) {
		return api->get_counts(this->impl->handle,this->impl->generation,&wire,failure);
	},error)) return false;
	const World3DResourceCounts copied{wire.generation,wire.meshes,wire.materials,wire.objects,wire.instance_batches};
	if (!World3DResourceCountsAdmitted(copied,this->impl->generation)) { error = "stale native resource count reply"; return false; }
	counts = copied; return true;
}

bool World3DRuntimeOwner::GetCounts(World3DRuntimeCounts &counts, std::string &error)
{
	counts = {};
	error.clear();
	if (!this->impl->initialised) return this->FailClosed(error, "runtime owner is not initialised");
	W3DBridgeCounts bridge_counts{};
	if (!CallBridge("candidate bridge counts", [this, &bridge_counts](W3DBridgeError *bridge_error) {
		return this->impl->api->get_counts(this->impl->handle, &bridge_counts, bridge_error);
	}, error)) {
		return this->FailClosed(error, error);
	}
	counts = {bridge_counts.engine_root, bridge_counts.render_system, bridge_counts.workspaces,
		bridge_counts.renderer_children, bridge_counts.native_windows, bridge_counts.active};
	return true;
}

bool World3DRuntimeOwner::GetLastPresentWitness(World3DRuntimeFrameWitness &witness, std::string &error) const
{
	witness = {};
	error.clear();
	if (!this->impl->has_last_present_witness) {
		error = "runtime owner has no verified present witness";
		return false;
	}
	witness = this->impl->last_present_witness;
	return true;
}

bool World3DRuntimeOwner::GetLastPresentMetalDeviceWitness(World3DRuntimeMetalDeviceWitness &witness, std::string &error) const
{
	witness = {};
	error.clear();
	if (!this->impl->has_last_present_metal_device_witness) {
		error = "runtime owner has no accepted Metal device witness";
		return false;
	}
	witness = this->impl->last_present_metal_device_witness;
	return true;
}

bool World3DRuntimeOwner::GetLastCleanupWitness(World3DRuntimeCleanupWitness &witness, std::string &error) const
{
	witness = {};
	error.clear();
	if (!this->impl->has_last_cleanup_witness) {
		error = "runtime owner has no verified cleanup witness";
		return false;
	}
	witness = this->impl->last_cleanup_witness;
	return true;
}

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
bool World3DRuntimeOwner::ArmW02014OneShotFault(const World3DRuntimeW02014FaultArm &arm, std::string &error)
{
	error.clear();
	const uint64_t current_present = this->impl->has_last_present_witness ? this->impl->last_present_witness.present_sequence : 0u;
	if (!this->impl->initialised || !this->impl->active || this->impl->w02_014_test_api == nullptr ||
		this->impl->w02_014_fault_armed || arm.generation == 0 || arm.generation != this->impl->generation ||
		arm.expected_present_sequence != current_present + 1u || arm.token_digest == 0) {
		error = "W02-014 test fault arm rejected";
		return false;
	}
	const W3DBridgeW02014FaultArm bridge_arm{sizeof(W3DBridgeW02014FaultArm), W3D_CANDIDATE_BRIDGE_TEST_ABI_VERSION,
		W3D_CANDIDATE_BRIDGE_TEST_FAULT_METAL_NEXT_DRAWABLE_UNAVAILABLE, 0u, arm.generation,
		arm.expected_present_sequence, arm.token_digest};
	if (!CallBridge("candidate bridge W02-014 fault arm", [this, &bridge_arm](W3DBridgeError *bridge_error) {
		return this->impl->w02_014_test_api->arm_one_shot_fault(this->impl->handle, &bridge_arm, bridge_error);
	}, error)) return false;
	this->impl->w02_014_fault_arm = arm;
	this->impl->w02_014_fault_armed = true;
	this->impl->last_w02_014_failure_witness = {};
	this->impl->has_last_w02_014_failure_witness = false;
	return true;
}

bool World3DRuntimeOwner::GetLastW02014FailureWitness(World3DRuntimeW02014FailureWitness &witness, std::string &error) const
{
	witness = {};
	error.clear();
	if (!this->impl->has_last_w02_014_failure_witness) {
		error = "runtime owner has no complete W02-014 failure witness";
		return false;
	}
	witness = this->impl->last_w02_014_failure_witness;
	return true;
}
#endif
