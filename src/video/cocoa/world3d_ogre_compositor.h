/* Isolated W02-011 C1 OGRE compositor contract; not wired into OpenTTD. */
#ifndef WORLD3D_OGRE_COMPOSITOR_H
#define WORLD3D_OGRE_COMPOSITOR_H
#include "../../world3d/backend/mesh_resources.h"
#include "../../world3d/backend/material_resources.h"
#include "../../world3d/backend/instance_resources.h"
#include "../../world3d/backend/object_resources.h"
#include "../../world3d/backend/frame_fence.h"
#include "world3d_visual_capture.h"
#include "world3d_resource_counts.h"
#include "world3d_ogre_texture_resources.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct World3DOgreExtent {
  uint32_t width = 0;
  uint32_t height = 0;
};

struct World3DOgreDirtyRect {
  uint32_t left = 0;
  uint32_t top = 0;
  uint32_t right = 0;
  uint32_t bottom = 0;
};

struct World3DOgreOverlay {
  const uint8_t *premultiplied_rgba8 = nullptr;
  uint32_t pitch_pixels = 0;
  World3DOgreDirtyRect dirty{};
  uint64_t generation = 0;
};

struct World3DOgreCamera {
  uint64_t generation = 0;
  float position[3]{}, target[3]{};
  float vertical_fov_degrees = 0, near_plane = 0, far_plane = 0;
  World3DOgreDirtyRect logical_viewport{}, drawable_viewport{};
};

struct World3DOgreCompositorConfig {
  uintptr_t borrowed_host_view = 0;
  World3DOgreExtent logical{};
  World3DOgreExtent drawable{};
  uint64_t generation = 0;
  const char *metal_plugin_path = nullptr;
  const char *hlms_media_path = nullptr;
  bool fail_after_workspaces_for_test = false;
  const char *pbs_disk_cache_path = nullptr;
  const char *unlit_disk_cache_path = nullptr;
  bool voxel_frontend = false;
};

struct World3DOgreCompositorCounts {
  uint32_t root = 0;
  uint32_t render_system = 0;
  uint32_t workspaces = 0;
  uint32_t renderer_children = 0;
  uint32_t native_windows = 0;
  uint32_t active = 0;
};

struct World3DOgreCompositorFrameWitness {
  uint64_t generation = 0;
  uint64_t root_identity = 0;
  uint64_t render_system_identity = 0;
  uint64_t workspace_identity = 0;
  uint64_t readback_workspace_identity = 0;
  uint64_t overlay_identity = 0;
  uint64_t native_window_identity = 0;
  uint64_t host_view_identity = 0;
  World3DOgreCompositorCounts counts{};
};

/** Read-only Metal allocation observation for the borrowed OGRE child. */
struct World3DOgreMetalDeviceWitness {
  uint64_t device_identity = 0;
  uint64_t current_allocated_size = 0;
  uint32_t available = 0;
};

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
/** Test-package-only arm. The fixed fault is consumed by the next matching
 * OGRE frame; it is absent from the production compositor API. */
struct World3DOgreW02014FaultArm {
  uint64_t generation = 0;
  uint64_t expected_present_sequence = 0;
  uint64_t token_digest = 0;
};

/** Immutable result obtained from the patched MetalWindow after renderOneFrame.
 * A caller must reject every incomplete value; it is not a synthetic error. */
struct World3DOgreW02014FailureWitness {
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
#endif

/** Explicit-frame controller. The header intentionally exposes no Cocoa, Metal,
 * or OGRE type. */
class World3DOgreCompositor {
public:
  World3DOgreCompositor();
  ~World3DOgreCompositor();
  World3DOgreCompositor(const World3DOgreCompositor &) = delete;
  World3DOgreCompositor &operator=(const World3DOgreCompositor &) = delete;

  bool Initialise(const World3DOgreCompositorConfig &config,
                  std::string &error);
  bool UploadOverlay(const World3DOgreOverlay &overlay, std::string &error);
  bool RenderFrame(uint64_t generation, std::string &error);
  /** Applies a validated camera and renders the overlay already uploaded by the
   * bridge while it holds the same present mutex. */
  bool PresentCamera(const World3DOgreOverlay &overlay, const World3DOgreCamera &camera, std::string &error);
  bool PresentVoxel(const World3DOgreCamera &camera, std::string &error);
  bool SetActive(bool active, std::string &error);
  bool SetLandscape(bool enabled, std::string &error);
  /** Shadow map of the sun and mirror image of the water, drawn once before the picture and the readback. */
  bool SetLight(uint32_t shadows, bool mirror, float level, std::string &error);
  bool EnableVisualCapture(uint64_t generation, std::string &error);
  bool CaptureVisual(uint64_t generation, std::span<const World3D::Scene::SemanticPrimitive>, World3DVisualCapture &, std::string &error);
  bool ReadbackRGBA8(uint64_t generation, std::vector<uint8_t> &pixels,
                     World3DOgreExtent &extent, std::string &error);
  bool Shutdown(uint64_t generation, std::string &error);
  bool IsReady() const;
  World3D::Backend::IMeshStorage *MeshStorage();
  World3D::Backend::IMaterialStorage *MaterialStorage();
  World3DOgreTextureResources *TextureStorage();
  World3D::Backend::IInstanceStorage *InstanceStorage();
  World3D::Backend::IObjectStorage *ObjectStorage();
  World3D::Backend::IFrameFence *Fence();
  World3DOgreExtent GetLogicalExtent() const;
  World3DOgreExtent GetDrawableExtent() const;
  World3DOgreCompositorCounts GetCounts() const;
  World3DResourceCounts GetResourceCounts() const;
  World3DOgreCompositorFrameWitness GetFrameWitness() const;
  World3DOgreMetalDeviceWitness GetMetalDeviceWitness() const;
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
  bool ArmW02014OneShotFault(const World3DOgreW02014FaultArm &arm,
                             std::string &error);
  bool TakeW02014FailureWitness(World3DOgreW02014FailureWitness &witness,
                                std::string &error);
#endif

private:
  bool PresentView(const World3DOgreCamera &camera, std::string &error);
  struct Impl;
  std::unique_ptr<Impl> impl;
};

#endif
