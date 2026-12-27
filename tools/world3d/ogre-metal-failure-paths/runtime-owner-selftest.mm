/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it under the GNU General
 * Public License, version 2. See https://www.gnu.org/licenses/old-licenses/gpl-2.0.
 */

/** @file runtime-owner-selftest.mm W02-022 fail-closed owner test. */
#include "../../../src/video/cocoa/world3d_runtime_owner.h"
#include "../../../src/video/cocoa/world3d_candidate_bridge_api.h"
#include "runtime-owner-selftest-seam.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {

enum class Failure {
	None, Validate, Open, Symbol, Entry, Abi, Create, Initialise, Activate,
	Present, Counts, Shutdown, MalformedError, Witness, StaleWitness,
	ReplayWitness, IdentityDrift, ShutdownNonzeroWitness,
	ShutdownIdentityDrift, ShutdownSequenceDrift, ShutdownHostWindowDrift, Close,
	ScreenshotMissing, ScreenshotExtent, ScreenshotFailure,
	CameraMissing, CameraVersion, CameraSize, CameraSlot,
	IndexedMissing, IndexedEntry, IndexedSize, IndexedVersion, IndexedSlot, IndexedCreate, IndexedZero,
	CoverageMissing, CoverageEntry, CoverageSize, CoverageVersion, CoverageSlot, CoveragePublish,
};

struct State {
	Failure failure = Failure::None;
	bool closed = false;
	std::string loader_error = "fake loader failure";
	std::vector<std::string> calls;
	W3DBridgeHandle handle = 0x22022;
	W3DBridgeApiV1 api{};
	W3DBridgeApiV1 short_api{};
	uint64_t witness_reads = 0;
	uint64_t present_calls = 0;
	bool shutdown_completed = false;
	bool active = false;
	uint64_t screenshot_readbacks = 0;
	uint64_t camera_present_calls = 0;
	W3DBridgeCameraApiV1 camera_api{};
	W3DBridgeMaterialApiV1 material_api{};
	W3DBridgeIndexedMaterialApiV1 indexed_api{};
	W3DBridgeIndexedMaterialDescriptor indexed_wire{};
	uint64_t indexed_entries = 0, indexed_creates = 0, material_creates = 0, material_destroys = 0;
	std::thread::id material_thread;
	W3DBridgeIndexedCoverageApiV1 coverage_api{};
	W3DBridgeIndexedCoverageDescriptor coverage_wire{};
	uint64_t coverage_entries = 0, coverage_publications = 0;
};

State state;

[[noreturn]] void Fail(const std::string &message)
{
	std::fprintf(stderr, "%s\n", message.c_str());
	std::exit(1);
}

void Push(const char *call)
{
	if (state.closed) Fail(std::string("callback after close: ") + call);
	state.calls.emplace_back(call);
}

int Error(W3DBridgeError *error, const char *message)
{
	if (state.failure == Failure::MalformedError) {
		std::memset(reinterpret_cast<void *>(static_cast<uintptr_t>(error->data)), 'X', error->capacity);
		error->written = error->capacity + 99u;
		return W3D_CANDIDATE_BRIDGE_FAILED;
	}
	const size_t length = std::min(std::strlen(message), static_cast<size_t>(error->capacity - 1u));
	std::memcpy(reinterpret_cast<void *>(static_cast<uintptr_t>(error->data)), message, length);
	reinterpret_cast<char *>(static_cast<uintptr_t>(error->data))[length] = '\0';
	error->written = static_cast<uint32_t>(length);
	return W3D_CANDIDATE_BRIDGE_FAILED;
}

int Create(W3DBridgeHandle *handle, W3DBridgeError *error)
{
	Push("create");
	if (state.failure == Failure::Create || state.failure == Failure::MalformedError) return Error(error, "create rejected");
	if (*handle != 0) return Error(error, "nonzero handle");
	*handle = state.handle;
	return W3D_CANDIDATE_BRIDGE_OK;
}

int Initialise(W3DBridgeHandle handle, const W3DBridgeConfig *config, W3DBridgeError *error)
{
	Push("initialise");
	if (handle != state.handle || config->size != sizeof(*config) || config->version != W3D_CANDIDATE_BRIDGE_ABI_VERSION ||
		config->host_view != 0x1234 || config->logical.width != 800 || config->logical.height != 600 ||
		config->drawable.width != 1600 || config->drawable.height != 1200 || config->generation != 7 ||
		std::strcmp(reinterpret_cast<const char *>(static_cast<uintptr_t>(config->renderer_path)), "/bundle/metal") != 0 ||
		std::strcmp(reinterpret_cast<const char *>(static_cast<uintptr_t>(config->media_path)), "/bundle/media") != 0 ||
		std::strcmp(reinterpret_cast<const char *>(static_cast<uintptr_t>(config->pbs_cache_path)), "/bundle/pbs") != 0 ||
		std::strcmp(reinterpret_cast<const char *>(static_cast<uintptr_t>(config->unlit_cache_path)), "/bundle/unlit") != 0) Fail("initialise configuration propagation failed");
	if (state.failure == Failure::Initialise) return Error(error, "initialise rejected");
	return W3D_CANDIDATE_BRIDGE_OK;
}

int SetActive(W3DBridgeHandle, uint32_t active, W3DBridgeError *error)
{
	Push(active == 0 ? "set_active(0)" : "set_active(1)");
	if (state.failure == Failure::Activate && active == 1) return Error(error, "activate rejected");
	state.active = active != 0;
	return W3D_CANDIDATE_BRIDGE_OK;
}

int Present(W3DBridgeHandle, const W3DBridgeOverlay *overlay, W3DBridgeError *error)
{
	Push("present");
	if (overlay->generation != 7 || overlay->pixels == 0 || overlay->pitch_pixels != 16) Fail("overlay propagation failed");
	if (state.failure == Failure::Present) return Error(error, "present rejected");
	++state.present_calls;
	return W3D_CANDIDATE_BRIDGE_OK;
}

int GetFrameWitness(W3DBridgeHandle, W3DBridgeFrameWitness *witness, W3DBridgeError *error)
{
	Push("witness");
	if (state.failure == Failure::Witness) return Error(error, "witness rejected");
	if (state.shutdown_completed) {
		*witness = {0, state.present_calls, state.present_calls, state.present_calls,
			0, 0, 0, 0, 0, 0, 0, {0, 0, 0, 0, 1, 0}};
		if (state.failure == Failure::ShutdownNonzeroWitness) witness->counts.active = 1;
		if (state.failure == Failure::ShutdownIdentityDrift) witness->overlay_identity = 0x1005;
		if (state.failure == Failure::ShutdownSequenceDrift) ++witness->present_sequence;
		if (state.failure == Failure::ShutdownHostWindowDrift) ++witness->counts.native_windows;
		++state.witness_reads;
		return W3D_CANDIDATE_BRIDGE_OK;
	}
	const uint64_t sequence = state.witness_reads / 2u + (state.witness_reads % 2u);
	*witness = {7, sequence, sequence, sequence,
		0x1001, 0x1002, 0x1003, 0x1004, 0x1005, 0x1006, 0x1007,
		{1, 1, 2, 1, 1, state.active ? 1u : 0u}};
	if (state.witness_reads % 2u == 1u && state.failure == Failure::StaleWitness) witness->generation = 8;
	if (state.witness_reads % 2u == 1u && state.failure == Failure::ReplayWitness) --witness->upload_sequence, --witness->render_sequence, --witness->present_sequence;
	if (state.witness_reads % 2u == 1u && state.failure == Failure::IdentityDrift) ++witness->overlay_identity;
	++state.witness_reads;
	return W3D_CANDIDATE_BRIDGE_OK;
}

int GetMetalDeviceWitness(W3DBridgeHandle, W3DBridgeMetalDeviceWitness *witness, W3DBridgeError *)
{
	Push("metal");
	*witness = {0, 0, 0, 0};
	return W3D_CANDIDATE_BRIDGE_OK;
}

int GetCounts(W3DBridgeHandle, W3DBridgeCounts *counts, W3DBridgeError *error)
{
	Push("counts");
	if (state.failure == Failure::Counts) return Error(error, "counts rejected");
	*counts = {1, 1, 2, 1, 1, 1};
	return W3D_CANDIDATE_BRIDGE_OK;
}

int Shutdown(W3DBridgeHandle, uint64_t generation, W3DBridgeError *error)
{
	Push("shutdown");
	if (generation != 7) Fail("shutdown generation propagation failed");
	if (state.failure == Failure::Shutdown) return Error(error, "shutdown rejected");
	state.shutdown_completed = true;
	return W3D_CANDIDATE_BRIDGE_OK;
}

void Destroy(W3DBridgeHandle)
{
	Push("destroy");
}

const W3DBridgeApiV1 *Entry(uint32_t version, uint32_t minimum)
{
	Push("entry");
	if (version != W3D_CANDIDATE_BRIDGE_ABI_VERSION || minimum != sizeof(W3DBridgeApiV1)) Fail("ABI negotiation arguments failed");
	if (state.failure == Failure::Entry) return nullptr;
	if (state.failure == Failure::Abi) return &state.short_api;
	return &state.api;
}

void *Open(const char *path, int flags)
{
	Push("open");
	if (std::strcmp(path, "/bundle/bridge") != 0 || flags != (RTLD_NOW | RTLD_LOCAL)) Fail("dlopen arguments failed");
	return state.failure == Failure::Open ? nullptr : &state;
}

int Readback(W3DBridgeHandle handle, uint64_t generation, uint64_t pixels, uint64_t capacity, W3DBridgeExtent *extent, W3DBridgeError *error)
{
	++state.screenshot_readbacks;
	if (handle != state.handle || generation != 7 || capacity != 1600u * 1200u * 4u) Fail("screenshot bounded arguments failed");
	if (state.failure == Failure::ScreenshotFailure) return Error(error, "readback rejected");
	std::memset(reinterpret_cast<void *>(static_cast<uintptr_t>(pixels)), 42, capacity);
	*extent = {state.failure == Failure::ScreenshotExtent ? 1599u : 1600u, 1200};
	return W3D_CANDIDATE_BRIDGE_OK;
}

const W3DBridgeScreenshotApiV1 *ScreenshotEntry(uint32_t version, uint32_t minimum)
{
	if (version != 1 || minimum != sizeof(W3DBridgeScreenshotApiV1)) Fail("screenshot ABI negotiation failed");
	static const W3DBridgeScreenshotApiV1 api{sizeof(api), 1u, Readback};
	return &api;
}

int PresentCamera(W3DBridgeHandle handle, const W3DBridgeOverlay *overlay, const W3DBridgeCamera *camera, W3DBridgeError *error)
{
	Push("camera");
	++state.camera_present_calls;
	if (camera->size != sizeof(*camera) || camera->version != 1 || camera->generation != 7 ||
		camera->position[1] != 5 || camera->target[2] != 0 || camera->vertical_fov_degrees != 45 ||
		camera->near_plane != 0.05f || camera->far_plane != 100 || camera->logical_viewport.left != 10 ||
		camera->drawable_viewport.right != 1580) Fail("camera payload propagation failed");
	return Present(handle, overlay, error);
}

const W3DBridgeCameraApiV1 *CameraEntry(uint32_t version, uint32_t minimum)
{
	if (version != 1 || minimum != sizeof(W3DBridgeCameraApiV1)) Fail("camera ABI negotiation failed");
	return &state.camera_api;
}

int CreateMaterial(W3DBridgeHandle handle, const W3DBridgeMaterialDescriptor *wire, uint64_t *token, uint32_t *, W3DBridgeError *)
{
	Push("material-create");
	++state.material_creates;
	if (std::this_thread::get_id() != state.material_thread || handle != state.handle || wire->size != 64 || wire->generation != 7 || wire->texture != 0) Fail("ordinary material transport failed");
	*token = 0x987654321ull;
	return W3D_CANDIDATE_BRIDGE_OK;
}

int DestroyMaterial(W3DBridgeHandle handle, uint64_t generation, uint64_t token, uint32_t *, W3DBridgeError *)
{
	Push("material-destroy");
	++state.material_destroys;
	if (std::this_thread::get_id() != state.material_thread || handle != state.handle || generation != 7 || (token != 0x987654321ull && token != 0xabcdef123ull)) Fail("material destroy transport failed");
	return W3D_CANDIDATE_BRIDGE_OK;
}

const W3DBridgeMaterialApiV1 *MaterialEntry(uint32_t version, uint32_t minimum)
{
	Push("material-entry");
	if (version != 1 || minimum != sizeof(W3DBridgeMaterialApiV1)) Fail("material ABI negotiation failed");
	return &state.material_api;
}

int CreateIndexedMaterial(W3DBridgeHandle handle, const W3DBridgeIndexedMaterialDescriptor *wire, uint64_t *token, uint32_t *category, W3DBridgeError *error)
{
	Push("indexed-create");
	++state.indexed_creates;
	if (std::this_thread::get_id() != state.material_thread || handle != state.handle || *token != 0) Fail("indexed callback admission failed");
	state.indexed_wire = *wire;
	if (state.failure == Failure::IndexedCreate) {
		*category = 4; // DeviceLost, encoded as native category + 1.
		return Error(error, "indexed create rejected");
	}
	*token = state.failure == Failure::IndexedZero ? 0 : 0xabcdef123ull;
	return W3D_CANDIDATE_BRIDGE_OK;
}

const W3DBridgeIndexedMaterialApiV1 *IndexedEntry(uint32_t version, uint32_t minimum)
{
	Push("indexed-entry");
	++state.indexed_entries;
	if (version != 1 || minimum != sizeof(W3DBridgeIndexedMaterialApiV1)) Fail("indexed ABI negotiation failed");
	return state.failure == Failure::IndexedEntry ? nullptr : &state.indexed_api;
}

int PublishCoverage(W3DBridgeHandle handle, const W3DBridgeIndexedCoverageDescriptor *wire, uint32_t *category, W3DBridgeError *error)
{
	Push("coverage-publish"); ++state.coverage_publications;
	if (std::this_thread::get_id() != state.material_thread || handle != state.handle) Fail("coverage callback admission failed");
	state.coverage_wire = *wire;
	if (state.failure == Failure::CoveragePublish) { *category = 3; return Error(error, "coverage publish rejected"); }
	return W3D_CANDIDATE_BRIDGE_OK;
}

const W3DBridgeIndexedCoverageApiV1 *CoverageEntry(uint32_t version, uint32_t minimum)
{
	Push("coverage-entry"); ++state.coverage_entries;
	if (version != 1 || minimum != 16) Fail("coverage ABI negotiation failed");
	return state.failure == Failure::CoverageEntry ? nullptr : &state.coverage_api;
}

void *Symbol(void *, const char *name)
{
	Push("symbol");
	if (std::strcmp(name, W3D_CANDIDATE_BRIDGE_MATERIAL_ENTRY_POINT) == 0) return reinterpret_cast<void *>(MaterialEntry);
	if (std::strcmp(name, W3D_CANDIDATE_BRIDGE_INDEXED_MATERIAL_ENTRY_POINT) == 0) return state.failure == Failure::IndexedMissing ? nullptr : reinterpret_cast<void *>(IndexedEntry);
	if (std::strcmp(name, W3D_CANDIDATE_BRIDGE_INDEXED_COVERAGE_ENTRY_POINT) == 0) return state.failure == Failure::CoverageMissing ? nullptr : reinterpret_cast<void *>(CoverageEntry);
	if (std::strcmp(name, W3D_CANDIDATE_BRIDGE_CAMERA_ENTRY_POINT) == 0) {
		return state.failure == Failure::CameraMissing ? nullptr : reinterpret_cast<void *>(CameraEntry);
	}
	if (std::strcmp(name, "World3DCandidateBridgeGetScreenshotApiV1") == 0) {
		return state.failure == Failure::ScreenshotMissing ? nullptr : reinterpret_cast<void *>(ScreenshotEntry);
	}
	if (std::strcmp(name, W3D_CANDIDATE_BRIDGE_ENTRY_POINT) != 0) Fail("dlsym name failed");
	return state.failure == Failure::Symbol ? nullptr : reinterpret_cast<void *>(Entry);
}

int Close(void *)
{
	state.calls.emplace_back("close");
	state.closed = true;
	return state.failure == Failure::Close ? -1 : 0;
}

const char *LoaderError()
{
	return state.loader_error.c_str();
}

void Reset(Failure failure)
{
	state = {};
	state.failure = failure;
	state.api = {sizeof(W3DBridgeApiV1), W3D_CANDIDATE_BRIDGE_ABI_VERSION, Create, Initialise, Present, SetActive, GetCounts, Shutdown, Destroy, GetFrameWitness, GetMetalDeviceWitness};
	state.short_api = state.api;
	state.short_api.size = sizeof(W3DBridgeApiV1) - 1u;
	state.camera_api = {sizeof(W3DBridgeCameraApiV1), 1u, PresentCamera};
	if (failure == Failure::CameraVersion) state.camera_api.version = 2;
	if (failure == Failure::CameraSize) --state.camera_api.size;
	if (failure == Failure::CameraSlot) state.camera_api.present_camera = nullptr;
	state.material_thread = std::this_thread::get_id();
	state.material_api = {sizeof(W3DBridgeMaterialApiV1), 1u, CreateMaterial, DestroyMaterial};
	state.indexed_api = {sizeof(W3DBridgeIndexedMaterialApiV1), 1u, CreateIndexedMaterial};
	if (failure == Failure::IndexedSize) --state.indexed_api.size;
	if (failure == Failure::IndexedVersion) state.indexed_api.version = 2;
	if (failure == Failure::IndexedSlot) state.indexed_api.create_indexed_material = nullptr;
	state.coverage_api = {sizeof(W3DBridgeIndexedCoverageApiV1), 1u, PublishCoverage};
	if (failure == Failure::CoverageSize) --state.coverage_api.size;
	if (failure == Failure::CoverageVersion) state.coverage_api.version = 2;
	if (failure == Failure::CoverageSlot) state.coverage_api.publish_coverage = nullptr;
}

World3DRuntimeFrameWitness ValidBefore()
{
	return {7, 1, 1, 1, 1, 2, 3, 4, 5, 6, 7, 1, 1, 2, 1, 1, 1};
}

World3DRuntimeFrameWitness ValidAfter()
{
	auto witness = ValidBefore();
	witness.upload_sequence = witness.render_sequence = witness.present_sequence = 2;
	return witness;
}

void ExpectPresentMask(uint32_t expected, const World3DRuntimeFrameWitness &before, const World3DRuntimeFrameWitness &after, const char *name)
{
	if (World3DRuntimePresentRejectionMask(before, after, 7) != expected) Fail(std::string("present rejection mask failed: ") + name);
}

void TestPresentRejectionMask()
{
	const auto before = ValidBefore();
	const auto after = ValidAfter();
	ExpectPresentMask(0, before, after, "valid");

	auto changed_before = before;
	changed_before.generation = 8;
	ExpectPresentMask(W3D_PRESENT_REJECT_BEFORE_GENERATION, changed_before, after, "before generation");
	auto changed_after = after;
	changed_after.generation = 8;
	ExpectPresentMask(W3D_PRESENT_REJECT_AFTER_GENERATION, before, changed_after, "after generation");
	changed_before = before;
	changed_before.engine = 0;
	ExpectPresentMask(W3D_PRESENT_REJECT_BEFORE_LIVE_COUNTS | W3D_PRESENT_REJECT_UNSTABLE_RESOURCES, changed_before, after, "before live counts");
	changed_after = after;
	changed_after.engine = 0;
	ExpectPresentMask(W3D_PRESENT_REJECT_AFTER_LIVE_COUNTS | W3D_PRESENT_REJECT_UNSTABLE_RESOURCES, before, changed_after, "after live counts");
	changed_before = before;
	changed_before.root_identity = 0;
	ExpectPresentMask(W3D_PRESENT_REJECT_BEFORE_IDENTITIES | W3D_PRESENT_REJECT_UNSTABLE_RESOURCES, changed_before, after, "before identities");
	changed_after = after;
	changed_after.root_identity = 0;
	ExpectPresentMask(W3D_PRESENT_REJECT_AFTER_IDENTITIES | W3D_PRESENT_REJECT_UNSTABLE_RESOURCES, before, changed_after, "after identities");
	changed_before = before;
	changed_before.root_identity = 8;
	ExpectPresentMask(W3D_PRESENT_REJECT_UNSTABLE_RESOURCES, changed_before, after, "unstable resources");
	changed_before = before;
	changed_before.render_sequence = 2;
	ExpectPresentMask(W3D_PRESENT_REJECT_BEFORE_SEQUENCE_LOCK | W3D_PRESENT_REJECT_SEQUENCE_ADVANCE, changed_before, after, "before sequence lock");
	changed_after = after;
	changed_after.render_sequence = 3;
	ExpectPresentMask(W3D_PRESENT_REJECT_AFTER_SEQUENCE_LOCK | W3D_PRESENT_REJECT_SEQUENCE_ADVANCE, before, changed_after, "after sequence lock");
	changed_before = before;
	changed_before.upload_sequence = changed_before.render_sequence = changed_before.present_sequence = UINT64_MAX;
	changed_after = after;
	changed_after.upload_sequence = changed_after.render_sequence = changed_after.present_sequence = 0;
	ExpectPresentMask(W3D_PRESENT_REJECT_BEFORE_SEQUENCE_LIMIT, changed_before, changed_after, "before sequence limit");
	changed_after = after;
	changed_after.upload_sequence = changed_after.render_sequence = changed_after.present_sequence = 3;
	ExpectPresentMask(W3D_PRESENT_REJECT_SEQUENCE_ADVANCE, before, changed_after, "sequence advance");
	changed_before = before;
	changed_after = after;
	changed_before.native_windows = changed_after.native_windows = 2;
	ExpectPresentMask(W3D_PRESENT_REJECT_BEFORE_LIVE_COUNTS | W3D_PRESENT_REJECT_AFTER_LIVE_COUNTS, changed_before, changed_after, "stable native windows two");
	changed_before = before;
	changed_after = after;
	changed_before.workspace = changed_after.workspace = 1;
	ExpectPresentMask(W3D_PRESENT_REJECT_BEFORE_LIVE_COUNTS | W3D_PRESENT_REJECT_AFTER_LIVE_COUNTS, changed_before, changed_after, "stable workspace one");
	changed_before = before;
	changed_after = after;
	changed_before.workspace = changed_after.workspace = 3;
	ExpectPresentMask(W3D_PRESENT_REJECT_BEFORE_LIVE_COUNTS | W3D_PRESENT_REJECT_AFTER_LIVE_COUNTS, changed_before, changed_after, "stable workspace three");
	changed_before = before;
	changed_after = after;
	changed_before.generation = 8;
	changed_before.root_identity = 0;
	changed_after.active = 0;
	ExpectPresentMask(W3D_PRESENT_REJECT_BEFORE_GENERATION | W3D_PRESENT_REJECT_AFTER_LIVE_COUNTS | W3D_PRESENT_REJECT_BEFORE_IDENTITIES | W3D_PRESENT_REJECT_UNSTABLE_RESOURCES, changed_before, changed_after, "combined OR");
}

void Expect(const std::vector<std::string> &expected)
{
	if (state.calls != expected) {
		std::string actual;
		for (const auto &call : state.calls) actual += call + " ";
		Fail("call ordering mismatch: " + actual);
	}
}

bool renderer_available = false;
std::string renderer_failure;

} // namespace

namespace World3D {

void SetRendererAvailable(bool available) { renderer_available = available; }
void ReportRendererFailure(std::string_view error) { renderer_failure.assign(error); }

} // namespace World3D

namespace World3DRuntimeOwnerSelftest {

const Loader &GetLoader()
{
	static const Loader loader{Open, Symbol, Close, LoaderError};
	return loader;
}

bool ValidateClosure(const char *, std::string_view profile, World3D::CandidatePackageClosure &closure, std::string &error)
{
	state.calls.emplace_back("validate");
	if (profile != WORLD3D_CANDIDATE_PROFILE) Fail("explicit compiled profile mismatch");
	if (state.failure == Failure::Validate) {
		error = "closure rejected";
		return false;
	}
	closure.bridge_library = "/bundle/bridge";
	closure.renderer_plugin = "/bundle/metal";
	closure.hlms_media_root = "/bundle/media";
	closure.pbs_disk_cache = "/bundle/pbs";
	closure.unlit_disk_cache = "/bundle/unlit";
	return true;
}

} // namespace World3DRuntimeOwnerSelftest

int main()
{
	const World3DRuntimeExtent logical{800, 600}, drawable{1600, 1200};
	uint8_t pixels[16 * 8]{};
	const World3DRuntimeOverlay overlay{pixels, 16, 8, {0, 0, 16, 8}, 7};
	TestPresentRejectionMask();
	const World3DRuntimeCamera camera{7, {0, 5, 5}, {0, 0, 0}, 45, 0.05f, 100, {10, 20, 790, 580}, {20, 40, 1580, 1160}};
	for (Failure failure : {Failure::None, Failure::CameraMissing, Failure::CameraVersion, Failure::CameraSize, Failure::CameraSlot,
		Failure::Present, Failure::StaleWitness, Failure::ReplayWitness, Failure::IdentityDrift}) {
		Reset(failure);
		renderer_failure.clear();
		World3DRuntimeOwner owner;
		std::string error;
		if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error) || !owner.SetActive(true, error)) Fail("camera setup failed");
		const bool passed = owner.Present(overlay, camera, error);
		if (passed != (failure == Failure::None)) Fail("camera success/failure mismatch");
		World3DRuntimeFrameWitness witness{};
		if (owner.GetLastPresentWitness(witness, error) != passed) Fail("camera published an invalid witness");
		const bool malformed = failure == Failure::CameraMissing || failure == Failure::CameraVersion || failure == Failure::CameraSize || failure == Failure::CameraSlot;
		if (state.camera_present_calls != (malformed ? 0u : 1u)) Fail("camera negotiation reached a rejected slot");
		if (!passed && (renderer_available || renderer_failure.empty())) Fail("camera failure was not fail-closed");
	}
	for (int invalid = 0; invalid < 3; ++invalid) {
		Reset(Failure::None);
		World3DRuntimeOwner owner;
		std::string error;
		if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error) || !owner.SetActive(true, error)) Fail("invalid camera setup failed");
		auto changed = camera;
		if (invalid == 0) changed.generation = 8;
		if (invalid == 1) changed.near_plane = 0;
		if (invalid == 2) ++changed.drawable_viewport.left;
		if (owner.Present(overlay, changed, error) || state.camera_present_calls != 0 || state.present_calls != 0) Fail("invalid camera reached bridge");
		World3DRuntimeFrameWitness witness{};
		if (owner.GetLastPresentWitness(witness, error)) Fail("invalid camera published a witness");
	}

	Reset(Failure::None);
	{
		World3DRuntimeOwner owner;
		std::string error;
		if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error) || !renderer_available) Fail("success initialise failed: " + error);
		if (!owner.SetActive(true, error) || !owner.Present(overlay, error)) Fail("success present failed: " + error);
		World3DRuntimeFrameWitness witness{};
		if (!owner.GetLastPresentWitness(witness, error) || witness.generation != 7 || witness.upload_sequence != 1 || witness.render_sequence != 1 || witness.present_sequence != 1 || witness.overlay_identity == 0) Fail("success present witness failed: " + error);
		World3DRuntimeCounts counts;
		if (!owner.GetCounts(counts, error) || counts.engine != 1 || counts.workspace != 2 || counts.active != 1) Fail("success counts failed: " + error);
		if (!owner.Shutdown(7, error) || !owner.Shutdown(7, error) || renderer_available) Fail("success shutdown failed: " + error);
		World3DRuntimeCleanupWitness cleanup{};
		if (!owner.GetLastCleanupWitness(cleanup, error) || cleanup.generation != 0 || cleanup.upload_sequence != 1 || cleanup.render_sequence != 1 || cleanup.present_sequence != 1 || cleanup.engine != 0 || cleanup.active != 0 || cleanup.native_windows != 1 || cleanup.root_identity != 0 || cleanup.destroy_completed != 1 || cleanup.library_close_completed != 1) Fail("success cleanup witness failed: " + error);
	}
	Expect({"validate", "open", "symbol", "entry", "create", "initialise", "set_active(1)", "witness", "metal", "present", "witness", "metal", "counts", "set_active(0)", "witness", "shutdown", "witness", "destroy", "close"});

	for (Failure failure : {Failure::Validate, Failure::Open, Failure::Symbol, Failure::Entry, Failure::Abi, Failure::Create, Failure::Initialise, Failure::MalformedError}) {
		Reset(failure);
		renderer_available = false;
		renderer_failure.clear();
		World3DRuntimeOwner owner;
		std::string error;
		if (owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error) || renderer_available || renderer_failure.empty()) Fail("initialise failure was not fail-closed");
		if (failure == Failure::MalformedError && error.find("bridge status") == std::string::npos) Fail("malformed bridge error was not bounded/synthesized");
	}

	for (Failure failure : {Failure::Activate, Failure::Present, Failure::Counts, Failure::Shutdown}) {
		Reset(failure);
		renderer_available = false;
		renderer_failure.clear();
		World3DRuntimeOwner owner;
		std::string error;
		if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error)) Fail("setup failed");
		bool result = failure == Failure::Activate ? owner.SetActive(true, error) : false;
		if (failure == Failure::Present) result = owner.SetActive(true, error) && owner.Present(overlay, error);
		if (failure == Failure::Counts) { World3DRuntimeCounts counts; result = owner.SetActive(true, error) && owner.GetCounts(counts, error); }
		if (failure == Failure::Shutdown) result = owner.Shutdown(7, error);
		if (result || renderer_available || renderer_failure.empty()) Fail("operational failure was not fail-closed");
	}

	for (Failure failure : {Failure::Witness, Failure::StaleWitness, Failure::ReplayWitness, Failure::IdentityDrift}) {
		Reset(failure);
		renderer_available = false;
		renderer_failure.clear();
		World3DRuntimeOwner owner;
		std::string error;
		if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error) || !owner.SetActive(true, error)) Fail("witness-failure setup failed");
		if (owner.Present(overlay, error) || renderer_available || renderer_failure.empty()) Fail("invalid frame witness was not fail-closed");
		if (failure == Failure::StaleWitness && error.find("mask=0x00000002") == std::string::npos) Fail("stale witness diagnostic changed");
		if (failure == Failure::ReplayWitness && error.find("mask=0x00000400") == std::string::npos) Fail("replay witness diagnostic changed");
		if (failure == Failure::IdentityDrift && error.find("mask=0x00000040") == std::string::npos) Fail("identity witness diagnostic changed");
	}

	for (Failure failure : {Failure::ShutdownNonzeroWitness, Failure::ShutdownIdentityDrift, Failure::ShutdownSequenceDrift, Failure::ShutdownHostWindowDrift, Failure::Close}) {
		Reset(failure);
		renderer_available = false;
		renderer_failure.clear();
		World3DRuntimeOwner owner;
		std::string error;
		if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error) || !owner.SetActive(true, error)) Fail("cleanup-witness setup failed");
		if (owner.Shutdown(7, error) || renderer_available || renderer_failure.empty()) Fail("invalid cleanup witness or dlclose was not fail-closed");
		World3DRuntimeCleanupWitness cleanup{};
		if (owner.GetLastCleanupWitness(cleanup, error)) Fail("failed cleanup exposed a verified cleanup witness");
	}

	Reset(Failure::None);
	{
		World3DRuntimeOwner owner;
		std::string error;
		if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error) || !owner.SetActive(true, error)) Fail("100-frame witness setup failed");
		for (uint64_t frame = 1; frame <= 100; ++frame) {
			if (!owner.Present(overlay, error)) Fail("100-frame witness present failed: " + error);
			World3DRuntimeFrameWitness witness{};
			if (!owner.GetLastPresentWitness(witness, error) || witness.upload_sequence != frame || witness.render_sequence != frame || witness.present_sequence != frame) Fail("100-frame witness sequence was cumulative or unavailable");
		}
		if (state.present_calls != 100) Fail("100-frame witness did not reach bridge present exactly 100 times");
		if (state.screenshot_readbacks != 0) Fail("unrequested frame performed a screenshot readback");
	}

	for (Failure failure : {Failure::None, Failure::ScreenshotMissing, Failure::ScreenshotExtent, Failure::ScreenshotFailure}) {
		Reset(failure);
		World3DRuntimeOwner owner;
		std::string error;
		std::vector<uint8_t> captured{99};
		World3DRuntimeExtent extent{1, 1};
		if (owner.ReadbackRGBA8(captured, extent, error)) Fail("inactive owner read back pixels");
		if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error) || !owner.SetActive(true, error) || !owner.Present(overlay, error)) Fail("screenshot setup failed");
		const bool passed = owner.ReadbackRGBA8(captured, extent, error);
		if (passed != (failure == Failure::None)) Fail("screenshot success/failure mismatch");
		if (passed && (captured.size() != 1600u * 1200u * 4u || captured.front() != 42 || extent.width != 1600 || extent.height != 1200)) Fail("screenshot payload mismatch");
		if (!passed && (captured != std::vector<uint8_t>{99} || extent.width != 1 || extent.height != 1)) Fail("failed readback published partial pixels");
		if (!renderer_available) Fail("optional screenshot failure disabled renderer");
	}

	Reset(Failure::None);
	{
		World3DRuntimeOwner owner;
		std::string error;
		if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error) || !owner.SetActive(true, error)) Fail("stale-generation setup failed");
		World3DRuntimeOverlay stale = overlay;
		stale.generation = 8;
		if (owner.Present(stale, error) || renderer_failure.empty()) Fail("stale generation was accepted");
	}

	Reset(Failure::None);
	{
		World3DRuntimeOwner owner;
		std::string error;
		if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error) || !owner.SetActive(true, error)) Fail("invalid-overlay setup failed");
		World3DRuntimeOverlay invalid = overlay;
		invalid.dirty.bottom = invalid.height_pixels + 1u;
		if (owner.Present(invalid, error) || renderer_failure.empty()) Fail("out-of-range dirty rectangle was accepted");
		if (std::find(state.calls.begin(), state.calls.end(), "present") != state.calls.end()) Fail("invalid overlay reached bridge present");
	}

	for (Failure failure : {Failure::None, Failure::IndexedMissing, Failure::IndexedEntry, Failure::IndexedSize,
		Failure::IndexedVersion, Failure::IndexedSlot, Failure::IndexedCreate, Failure::IndexedZero}) {
		Reset(failure);
		World3DRuntimeOwner owner;
		std::string error;
		World3D::Scene::MaterialDescriptor descriptor;
		descriptor.texture = World3D::Backend::TextureHandle::FromValue(0x100000002ull);
		descriptor.palette_texture = World3D::Backend::TextureHandle::FromValue(0x300000004ull);
		descriptor.mode = World3D::Scene::MaterialMode::Cutout;
		descriptor.base_colour = {0.25f, 0.5f, 0.75f, 1};
		descriptor.roughness = 0.125f; descriptor.metalness = 0.625f; descriptor.alpha_cutoff = 0.375f;
		descriptor.double_sided = true; descriptor.cast_shadows = false; descriptor.receive_shadows = true;
		auto before_init = owner.CreateNativeIndexedMaterial(descriptor, 0x500000006ull, 0x700000008ull);
		if (before_init || before_init.GetError().Category() != World3D::Backend::ErrorCategory::Internal || !state.calls.empty()) Fail("uninitialized indexed call reached loader");
		if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error)) Fail("indexed setup failed: " + error);
		const auto before_worker = state.calls;
		bool worker_rejected = false;
		std::thread worker([&] {
			const auto result = owner.CreateNativeIndexedMaterial(descriptor, 0x500000006ull, 0x700000008ull);
			worker_rejected = !result && result.GetError().Category() == World3D::Backend::ErrorCategory::Internal;
		});
		worker.join();
		if (!worker_rejected || state.calls != before_worker) Fail("foreign thread reached indexed loader");
		const auto result = owner.CreateNativeIndexedMaterial(descriptor, 0x500000006ull, 0x700000008ull);
		const bool callback = failure == Failure::None || failure == Failure::IndexedCreate || failure == Failure::IndexedZero;
		if (bool(result) != (failure == Failure::None) || state.indexed_creates != (callback ? 1u : 0u) || state.material_creates != 0 ||
			state.indexed_entries != (failure == Failure::IndexedMissing ? 0u : 1u)) Fail("indexed dispatch/failure mismatch");
		if (!result) {
			const auto expected = failure == Failure::IndexedCreate ? World3D::Backend::ErrorCategory::DeviceLost :
				failure == Failure::IndexedZero ? World3D::Backend::ErrorCategory::Internal : World3D::Backend::ErrorCategory::Unsupported;
			if (result.GetError().Category() != expected) Fail("indexed error category lost");
		}
		if (callback) {
			const auto &w = state.indexed_wire;
			if (w.material.size != 88 || w.material.version != 1 || w.material.generation != 7 || w.material.texture != 0x100000002ull ||
				w.palette_texture != 0x300000004ull || w.index_native_token != 0x500000006ull || w.palette_native_token != 0x700000008ull ||
				w.material.base_colour[0] != 0.25f || w.material.base_colour[1] != 0.5f || w.material.base_colour[2] != 0.75f || w.material.base_colour[3] != 1 ||
				w.material.roughness != 0.125f || w.material.metalness != 0.625f || w.material.alpha_cutoff != 0.375f || w.material.mode != 1 || w.material.flags != 5 || w.material.reserved != 0) Fail("indexed wire values changed");
		}
		if (!renderer_available) Fail("optional indexed failure disabled renderer");
		const auto ordinary = owner.CreateNativeMaterial({});
		if (!ordinary || ordinary.Value() != 0x987654321ull || !owner.DestroyNativeMaterial(ordinary.Value())) Fail("ordinary material fallback regression");
		if (result) {
			if (result.Value() != 0xabcdef123ull || !owner.DestroyNativeMaterial(result.Value())) Fail("indexed token/destroy mismatch");
			const auto cached = owner.CreateNativeIndexedMaterial(descriptor, 0x500000006ull, 0x700000008ull);
			if (!cached || state.indexed_entries != 1 || state.indexed_creates != 2 || !owner.DestroyNativeMaterial(cached.Value())) Fail("indexed getter cache failed");
		}
		if (state.material_creates != 1 || state.material_destroys != (result ? 3u : 1u)) Fail("material create/destroy count mismatch");
		if (!owner.Shutdown(7, error)) Fail("indexed shutdown failed: " + error);
		const auto after_shutdown = state.calls;
		if (owner.CreateNativeIndexedMaterial(descriptor, 0x500000006ull, 0x700000008ull) || state.calls != after_shutdown) Fail("shutdown indexed call reached loader");
		if (failure == Failure::None) {
			Reset(Failure::None);
			if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error)) Fail("indexed reinitialise failed");
			const auto fresh = owner.CreateNativeIndexedMaterial(descriptor, 0x500000006ull, 0x700000008ull);
			if (!fresh || state.indexed_entries != 1 || !owner.DestroyNativeMaterial(fresh.Value())) Fail("indexed optional table survived reset");
		}
	}

	for (Failure failure : {Failure::None, Failure::CoverageMissing, Failure::CoverageEntry, Failure::CoverageSize,
		Failure::CoverageVersion, Failure::CoverageSlot, Failure::CoveragePublish}) {
		Reset(failure); World3DRuntimeOwner owner; std::string error;
		const auto before_init = owner.PublishIndexedMaterialCoverage(0x90000000aull, 0xb0000000cull, 0, UINT64_MAX);
		if (before_init || before_init.GetError().Category() != World3D::Backend::ErrorCategory::Internal || !state.calls.empty()) Fail("uninitialized coverage reached loader");
		if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error)) Fail("coverage setup failed: " + error);
		const auto before_worker = state.calls; bool thread_rejected = false;
		std::thread worker([&] {
			const auto rejected = owner.PublishIndexedMaterialCoverage(0x90000000aull, 0xb0000000cull, 0, UINT64_MAX);
			thread_rejected = !rejected && rejected.GetError().Category() == World3D::Backend::ErrorCategory::Internal;
		}); worker.join();
		if (!thread_rejected || state.calls != before_worker) Fail("foreign thread coverage reached loader");
		for (const auto pair : {std::pair<uint64_t,uint64_t>{0,0xb0000000cull}, {0x90000000aull,0}}) {
			const auto rejected = owner.PublishIndexedMaterialCoverage(pair.first, pair.second, 0, 0);
			if (rejected || rejected.GetError().Category() != World3D::Backend::ErrorCategory::InvalidData || state.coverage_entries || state.coverage_publications) Fail("zero coverage source/material reached extension");
		}
		const auto published = owner.PublishIndexedMaterialCoverage(0x90000000aull, 0xb0000000cull, 0, UINT64_MAX);
		const bool callback = failure == Failure::None || failure == Failure::CoveragePublish;
		if (bool(published) != (failure == Failure::None) || state.coverage_publications != (callback ? 1u : 0u) ||
			state.coverage_entries != (failure == Failure::CoverageMissing ? 0u : 1u)) Fail("coverage dispatch mismatch");
		if (!published && published.GetError().Category() != (failure == Failure::CoveragePublish ? World3D::Backend::ErrorCategory::MissingResource : World3D::Backend::ErrorCategory::Unsupported)) Fail("coverage error category lost");
		if (failure == Failure::CoveragePublish && published.GetError().Message().find("coverage publish rejected") == std::string::npos) Fail("coverage error detail lost");
		if (callback) {
			const auto &wire = state.coverage_wire;
			if (wire.size != 48 || wire.version != 1 || wire.generation != 7 || wire.material != 0x90000000aull ||
				wire.source_epoch != 0xb0000000cull || wire.palette_revision != 0 || wire.remap_revision != UINT64_MAX) Fail("coverage wire transfer changed");
		}
		if (!renderer_available || state.material_creates || state.indexed_creates) Fail("coverage changed native material creation/availability");
		if (published) {
			if (!owner.PublishIndexedMaterialCoverage(0x90000000aull, 0xb0000000cull, UINT64_MAX, 0) || state.coverage_entries != 1 || state.coverage_publications != 2 ||
				state.coverage_wire.palette_revision != UINT64_MAX || state.coverage_wire.remap_revision != 0) Fail("coverage cached revision forwarding failed");
		}
		if (!owner.Shutdown(7, error)) Fail("coverage shutdown failed: " + error);
		const auto after_shutdown = state.calls;
		const auto stopped = owner.PublishIndexedMaterialCoverage(0x90000000aull, 0xb0000000cull, 0, 0);
		if (stopped || stopped.GetError().Category() != World3D::Backend::ErrorCategory::Internal || state.calls != after_shutdown) Fail("stopped coverage reached loader");
		if (failure == Failure::None) {
			Reset(Failure::None);
			if (!owner.Initialise("/bundle/executable", 0x1234, logical, drawable, 7, error) ||
				!owner.PublishIndexedMaterialCoverage(0x90000000aull, 0xb0000000cull, 0, 0) || state.coverage_entries != 1 || state.coverage_publications != 1) Fail("coverage table survived Clear");
		}
	}

	std::puts("runtime-owner-selftest=pass");
	return 0;
}
