/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it under the GNU General
 * Public License, version 2. See https://www.gnu.org/licenses/old-licenses/gpl-2.0.
 */

/** @file world3d_runtime_owner.h Renderer-neutral runtime-owner contract. */

#ifndef WORLD3D_RUNTIME_OWNER_H
#define WORLD3D_RUNTIME_OWNER_H
#include "../../world3d/backend/mesh_resources.h"
#include "../../world3d/backend/material_resources.h"
#include "../../world3d/backend/instance_resources.h"
#include "../../world3d/backend/object_resources.h"
#include "../../world3d/backend/frame_fence.h"
#include "world3d_visual_capture.h"
#include "world3d_resource_counts.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

struct World3DRuntimeExtent {
	uint32_t width = 0;
	uint32_t height = 0;
};

struct World3DRuntimeDirtyRect {
	uint32_t left = 0;
	uint32_t top = 0;
	uint32_t right = 0;
	uint32_t bottom = 0;
};

struct World3DRuntimeOverlay {
	const uint8_t *premultiplied_rgba8 = nullptr;
	uint32_t pitch_pixels = 0;
	uint32_t height_pixels = 0;
	World3DRuntimeDirtyRect dirty{};
	uint64_t generation = 0;
};

/** One immutable camera/viewport snapshot for the current surface generation. */
struct World3DRuntimeCamera {
	uint64_t generation = 0;
	float position[3]{};
	float target[3]{};
	float vertical_fov_degrees = 0;
	float near_plane = 0;
	float far_plane = 0;
	World3DRuntimeDirtyRect logical_viewport{};
	World3DRuntimeDirtyRect drawable_viewport{};
};

bool World3DValidateRuntimeCamera(const World3DRuntimeCamera &camera, World3DRuntimeExtent logical, World3DRuntimeExtent drawable, uint64_t generation);

struct World3DRuntimeCounts {
	uint32_t engine = 0;
	uint32_t render_system = 0;
	uint32_t workspace = 0;
	uint32_t renderer_children = 0;
	uint32_t native_windows = 0;
	uint32_t active = 0;
};

/** Renderer-neutral proof retained only after one verified candidate present. */
struct World3DRuntimeFrameWitness {
	uint64_t generation;
	uint64_t upload_sequence;
	uint64_t render_sequence;
	uint64_t present_sequence;
	uint64_t root_identity;
	uint64_t render_system_identity;
	uint64_t workspace_identity;
	uint64_t readback_workspace_identity;
	uint64_t overlay_identity;
	uint64_t native_window_identity;
	uint64_t host_view_identity;
	uint32_t engine;
	uint32_t render_system;
	uint32_t workspace;
	uint32_t renderer_children;
	uint32_t native_windows;
	uint32_t active;
};

static_assert(std::is_standard_layout_v<World3DRuntimeFrameWitness> && std::is_trivial_v<World3DRuntimeFrameWitness>);

/** Value-only reasons why a candidate present witness was rejected. */
enum World3DRuntimePresentRejection : uint32_t {
	W3D_PRESENT_REJECT_BEFORE_GENERATION = 1u << 0,
	W3D_PRESENT_REJECT_AFTER_GENERATION = 1u << 1,
	W3D_PRESENT_REJECT_BEFORE_LIVE_COUNTS = 1u << 2,
	W3D_PRESENT_REJECT_AFTER_LIVE_COUNTS = 1u << 3,
	W3D_PRESENT_REJECT_BEFORE_IDENTITIES = 1u << 4,
	W3D_PRESENT_REJECT_AFTER_IDENTITIES = 1u << 5,
	W3D_PRESENT_REJECT_UNSTABLE_RESOURCES = 1u << 6,
	W3D_PRESENT_REJECT_BEFORE_SEQUENCE_LOCK = 1u << 7,
	W3D_PRESENT_REJECT_AFTER_SEQUENCE_LOCK = 1u << 8,
	W3D_PRESENT_REJECT_BEFORE_SEQUENCE_LIMIT = 1u << 9,
	W3D_PRESENT_REJECT_SEQUENCE_ADVANCE = 1u << 10,
};

/** Pure decomposition of the pre-r31 present acceptance predicate. */
uint32_t World3DRuntimePresentRejectionMask(const World3DRuntimeFrameWitness &before, const World3DRuntimeFrameWitness &after, uint64_t generation);

/** Read-only measurement of the actual embedded Metal device. */
struct World3DRuntimeMetalDeviceWitness {
	uint64_t device_identity;
	uint64_t current_allocated_size;
	uint32_t available;
};

static_assert(std::is_standard_layout_v<World3DRuntimeMetalDeviceWitness> && std::is_trivial_v<World3DRuntimeMetalDeviceWitness>);

/** Renderer-neutral proof for a fully released candidate bridge. */
struct World3DRuntimeCleanupWitness {
	uint64_t generation;
	uint64_t upload_sequence;
	uint64_t render_sequence;
	uint64_t present_sequence;
	uint64_t root_identity;
	uint64_t render_system_identity;
	uint64_t workspace_identity;
	uint64_t readback_workspace_identity;
	uint64_t overlay_identity;
	uint64_t native_window_identity;
	uint64_t host_view_identity;
	uint32_t engine;
	uint32_t render_system;
	uint32_t workspace;
	uint32_t renderer_children;
	uint32_t native_windows;
	uint32_t active;
	uint32_t destroy_completed;
	uint32_t library_close_completed;
};

static_assert(std::is_standard_layout_v<World3DRuntimeCleanupWitness> && std::is_trivial_v<World3DRuntimeCleanupWitness>);

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
/** Non-shippable W02-014 arm. The caller supplies only app-owned state. */
struct World3DRuntimeW02014FaultArm {
	uint64_t generation = 0;
	uint64_t expected_present_sequence = 0;
	uint64_t token_digest = 0;
};

/** Value-only proof retained across fail-closed bridge cleanup. */
struct World3DRuntimeW02014FailureWitness {
	uint64_t generation = 0;
	uint64_t present_sequence = 0;
	uint64_t token_digest = 0;
	uint64_t device_registry_id_before = 0;
	uint64_t device_registry_id_after = 0;
	uint32_t render_one_frame_entered = 0;
	uint32_t next_drawable_call_delta = 0;
	uint32_t next_drawable_returned_nil = 0;
	uint32_t device_restored = 0;
	uint32_t frame_aborted = 0;
	uint32_t complete = 0;
};

static_assert(std::is_standard_layout_v<World3DRuntimeW02014FaultArm> && std::is_trivially_copyable_v<World3DRuntimeW02014FaultArm>);
static_assert(std::is_standard_layout_v<World3DRuntimeW02014FailureWitness> && std::is_trivially_copyable_v<World3DRuntimeW02014FailureWitness>);
#endif

/** Owns one lazy renderer instance borrowed from the existing host view. */
class World3DRuntimeOwner : public World3D::Backend::IMeshStorage, public World3D::Backend::IMaterialStorage, public World3D::Backend::ITextureStorage, public World3D::Backend::IInstanceStorage, public World3D::Backend::IObjectStorage, public World3D::Backend::IFrameFence {
public:
	World3DRuntimeOwner();
	~World3DRuntimeOwner();

	bool Initialise(const char *executable, uintptr_t borrowed_view_handle, World3DRuntimeExtent logical, World3DRuntimeExtent drawable, uint64_t generation, std::string &error);
	bool InitialiseVoxel(const char *executable, uintptr_t borrowed_view_handle, World3DRuntimeExtent logical, World3DRuntimeExtent drawable, uint64_t generation, std::string &error);
	bool PresentVoxel(const World3DRuntimeCamera &camera, std::string &error);
	bool Present(const World3DRuntimeOverlay &overlay, std::string &error);
	bool Present(const World3DRuntimeOverlay &overlay, const World3DRuntimeCamera &camera, std::string &error);
	bool ReadbackRGBA8(std::vector<uint8_t> &pixels, World3DRuntimeExtent &extent, std::string &error);
	bool CaptureVisual(World3DVisualCapture &capture, std::string &error);
	bool SetActive(bool active, std::string &error);
	bool SetLandscape(bool enabled, std::string &error);
	/** Shadows as in gui.world3d_shadows and the height of the water that mirrors the world, or nothing. */
	bool SetLight(uint8_t shadows, std::optional<float> mirror, std::string &error);
	bool Shutdown(uint64_t generation, std::string &error);
	bool GetCounts(World3DRuntimeCounts &counts, std::string &error);
	bool GetResourceCounts(World3DResourceCounts &counts, std::string &error);
	World3D::Backend::Result<uint64_t> CreateNativeMesh(const World3D::Scene::MeshDescriptor &, bool) override;
	World3D::Backend::Result<uint64_t> CreateNativeMaterial(const World3D::Scene::MaterialDescriptor &) override;
	World3D::Backend::Result<uint64_t> CreateNativeIndexedMaterial(const World3D::Scene::MaterialDescriptor &, uint64_t, uint64_t) override;
	World3D::Backend::Status PublishIndexedMaterialCoverage(uint64_t material,uint64_t source_epoch,uint64_t palette_revision,uint64_t remap_revision);
	World3D::Backend::Status DestroyNativeMaterial(uint64_t) override;
	World3D::Backend::Result<uint64_t> CreateNativeTexture(const World3D::Scene::TextureDescriptor &, bool) override;
	World3D::Backend::Status UpdateNativeTexture(uint64_t, const World3D::Scene::TextureDescriptor &) override;
	World3D::Backend::Status DestroyNativeTexture(uint64_t) override;
	World3D::Backend::Result<uint64_t> NativeTextureCount();
	World3D::Backend::Result<uint64_t> CreateNativeInstances(uint64_t, uint64_t, const World3D::Scene::InstanceBatch &) override;
	World3D::Backend::Status UpdateNativeInstances(uint64_t, const World3D::Scene::InstanceBatch &) override;
	World3D::Backend::Status DestroyNativeInstances(uint64_t) override;
	World3D::Backend::Result<uint64_t> CreateNativeObject(uint64_t, uint64_t, const World3D::Backend::ObjectDescriptor &) override;
	World3D::Backend::Status UpdateNativeObject(uint64_t, const World3D::Backend::ObjectDescriptor &) override;
	World3D::Backend::Status DestroyNativeObject(uint64_t) override;
	World3D::Backend::Result<World3D::Backend::FrameProgress> Progress() override;
	World3D::Backend::Status WaitIdle() override;
	World3D::Backend::Status UpdateNativeMesh(uint64_t, const World3D::Scene::MeshDescriptor &) override;
	World3D::Backend::Status DestroyNativeMesh(uint64_t) override;
	World3D::Backend::Result<World3D::Backend::MeshInfo> NativeMeshInfo(uint64_t) override;
	bool GetLastPresentWitness(World3DRuntimeFrameWitness &witness, std::string &error) const;
	bool GetLastPresentMetalDeviceWitness(World3DRuntimeMetalDeviceWitness &witness, std::string &error) const;
	bool GetLastCleanupWitness(World3DRuntimeCleanupWitness &witness, std::string &error) const;
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
	bool ArmW02014OneShotFault(const World3DRuntimeW02014FaultArm &arm, std::string &error);
	bool GetLastW02014FailureWitness(World3DRuntimeW02014FailureWitness &witness, std::string &error) const;
#endif

private:
	World3D::Backend::Status LoadMeshApi();
	World3D::Backend::Status LoadMaterialApi();
	World3D::Backend::Status LoadTextureApi();
	World3D::Backend::Status LoadInstanceApi();
	World3D::Backend::Status LoadObjectApi();
	World3D::Backend::Status LoadFenceApi();
	struct Impl;
	std::unique_ptr<Impl> impl;

	void Clear();
	bool InitialiseInternal(const char *, uintptr_t, World3DRuntimeExtent, World3DRuntimeExtent, uint64_t, std::string &, bool voxel_frontend);
	bool PresentInternal(const World3DRuntimeOverlay &overlay, const World3DRuntimeCamera *camera, std::string &error);
	void Cleanup();
	bool FailClosed(std::string &error, std::string message);
};

#endif /* WORLD3D_RUNTIME_OWNER_H */
