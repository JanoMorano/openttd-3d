/* Stable C ABI between the engine-neutral runtime owner and candidate bridge.
 */
#ifndef WORLD3D_CANDIDATE_BRIDGE_API_H
#define WORLD3D_CANDIDATE_BRIDGE_API_H

#include <stdint.h>

#define W3D_CANDIDATE_BRIDGE_ABI_VERSION 1u
#define W3D_CANDIDATE_BRIDGE_ENTRY_POINT "World3DCandidateBridgeGetApiV1"
#define W3D_CANDIDATE_BRIDGE_OK 0
#define W3D_CANDIDATE_BRIDGE_FAILED 1
#define W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT 2

/*
 * This extension exists only in the non-shippable W02-014 renderer test
 * variant.  It is deliberately a second, test-only ABI instead of an append
 * to the production bridge ABI: a production bridge must not export an arm
 * entry point or contain a dormant renderer-fault control path.
 */
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
#define W3D_CANDIDATE_BRIDGE_TEST_ABI_VERSION 1u
#define W3D_CANDIDATE_BRIDGE_TEST_ENTRY_POINT "World3DCandidateBridgeGetW02014TestApiV1"
#define W3D_CANDIDATE_BRIDGE_TEST_FAULT_METAL_NEXT_DRAWABLE_UNAVAILABLE 1u
#define W3D_CANDIDATE_BRIDGE_TEST_FAULT_WITNESS_COMPLETE 1u
#endif

#if defined(__APPLE__)
#define W3D_CANDIDATE_BRIDGE_EXPORT __attribute__((visibility("default")))
#else
#define W3D_CANDIDATE_BRIDGE_EXPORT
#endif

#if defined(__cplusplus)
extern "C" {
#endif

typedef uint64_t W3DBridgeHandle;

typedef struct W3DBridgeExtent {
  uint32_t width;
  uint32_t height;
} W3DBridgeExtent;

typedef struct W3DBridgeError {
  /* data is a uint64_t representation of a writable char buffer on arm64. */
  uint64_t data;
  /* capacity includes the trailing NUL. written excludes it. */
  uint32_t capacity;
  uint32_t written;
} W3DBridgeError;

/*
 * Every nonzero API result describes its error here. If capacity is nonzero,
 * data must be nonzero and the bridge writes a NUL-terminated prefix no longer
 * than capacity - 1. written is the prefix length, even when it was truncated.
 */

typedef struct W3DBridgeConfig {
  uint32_t size;
  uint32_t version;
  uint64_t host_view;
  W3DBridgeExtent logical;
  W3DBridgeExtent drawable;
  uint64_t generation;
  uint64_t renderer_path;
  uint64_t media_path;
  uint64_t pbs_cache_path;
  uint64_t unlit_cache_path;
} W3DBridgeConfig;

typedef struct W3DBridgeOverlay {
  uint64_t pixels;
  uint32_t pitch_pixels;
  uint32_t left;
  uint32_t top;
  uint32_t right;
  uint32_t bottom;
  uint64_t generation;
} W3DBridgeOverlay;

typedef struct W3DBridgeCounts {
  uint32_t engine_root;
  uint32_t render_system;
  uint32_t workspaces;
  uint32_t renderer_children;
  uint32_t native_windows;
  uint32_t active;
} W3DBridgeCounts;

/* Opaque, renderer-neutral proof for one completed bridge present. */
typedef struct W3DBridgeFrameWitness {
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
  W3DBridgeCounts counts;
} W3DBridgeFrameWitness;

/** Renderer-neutral snapshot of the actual borrowed CAMetalLayer device. */
typedef struct W3DBridgeMetalDeviceWitness {
  uint64_t device_identity;
  uint64_t current_allocated_size;
  uint32_t available;
  uint32_t reserved;
} W3DBridgeMetalDeviceWitness;

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
/* Fixed, one-shot request. token_digest is generated and retained by the app;
 * an external process never chooses a failure class or a bridge sequence. */
typedef struct W3DBridgeW02014FaultArm {
  uint32_t size;
  uint32_t version;
  uint32_t fault;
  uint32_t reserved;
  uint64_t generation;
  uint64_t expected_present_sequence;
  uint64_t token_digest;
} W3DBridgeW02014FaultArm;

/* Native values copied out after the real OGRE frame has returned. */
typedef struct W3DBridgeW02014FailureWitness {
  uint32_t size;
  uint32_t version;
  uint32_t fault;
  uint32_t complete;
  uint64_t generation;
  uint64_t present_sequence;
  uint64_t token_digest;
  uint64_t device_registry_id_before;
  uint64_t device_registry_id_after;
  uint32_t render_one_frame_entered;
  uint32_t next_drawable_call_delta;
  uint32_t next_drawable_returned_nil;
  uint32_t device_restored;
  uint32_t frame_aborted;
  uint32_t reserved;
} W3DBridgeW02014FailureWitness;
#endif

typedef struct W3DBridgeApiV1 {
  uint32_t size;
  uint32_t version;
  int (*create)(W3DBridgeHandle *handle, W3DBridgeError *error);
  int (*initialise)(W3DBridgeHandle handle, const W3DBridgeConfig *config,
                    W3DBridgeError *error);
  int (*present)(W3DBridgeHandle handle, const W3DBridgeOverlay *overlay,
                 W3DBridgeError *error);
  int (*set_active)(W3DBridgeHandle handle, uint32_t active,
                    W3DBridgeError *error);
  int (*get_counts)(W3DBridgeHandle handle, W3DBridgeCounts *counts,
                    W3DBridgeError *error);
  int (*shutdown)(W3DBridgeHandle handle, uint64_t generation,
                  W3DBridgeError *error);
  void (*destroy)(W3DBridgeHandle handle);
  /* Appended in ABI v1: callers require this slot through minimum_size. */
  int (*get_frame_witness)(W3DBridgeHandle handle,
                           W3DBridgeFrameWitness *witness,
                           W3DBridgeError *error);
  /* Appended in ABI v1: no Metal or Cocoa type crosses this boundary. */
  int (*get_metal_device_witness)(W3DBridgeHandle handle,
                                  W3DBridgeMetalDeviceWitness *witness,
                                  W3DBridgeError *error);
} W3DBridgeApiV1;

/* Independent camera extension; no engine or native types cross this ABI. */
#define W3D_CANDIDATE_BRIDGE_CAMERA_ABI_VERSION 1u
#define W3D_CANDIDATE_BRIDGE_CAMERA_ENTRY_POINT "World3DCandidateBridgeGetCameraApiV1"

typedef struct W3DBridgeViewportRect {
  uint32_t left, top, right, bottom;
} W3DBridgeViewportRect;

typedef struct W3DBridgeCamera {
  uint32_t size, version;
  uint64_t generation;
  float position[3], target[3];
  float vertical_fov_degrees, near_plane, far_plane;
  W3DBridgeViewportRect logical_viewport, drawable_viewport;
} W3DBridgeCamera;

typedef struct W3DBridgeCameraApiV1 {
  uint32_t size, version;
  int (*present_camera)(W3DBridgeHandle handle, const W3DBridgeOverlay *overlay,
                         const W3DBridgeCamera *camera, W3DBridgeError *error);
} W3DBridgeCameraApiV1;

typedef const W3DBridgeCameraApiV1 *(*W3DBridgeGetCameraApiV1Fn)(uint32_t version, uint32_t minimum_size);

/* Independent V2 extension: no bitmap/overlay argument or upload operation. */
#define W3D_VOXEL_BRIDGE_ABI_VERSION 1u
#define W3D_VOXEL_BRIDGE_ENTRY_POINT "World3DCandidateBridgeGetVoxelApiV1"
typedef struct W3DBridgeVoxelApiV1 {
  uint32_t size, version;
  int (*initialise)(W3DBridgeHandle, const W3DBridgeConfig *, W3DBridgeError *);
  int (*present)(W3DBridgeHandle, const W3DBridgeCamera *, W3DBridgeError *);
} W3DBridgeVoxelApiV1;
typedef const W3DBridgeVoxelApiV1 *(*W3DBridgeGetVoxelApiV1Fn)(uint32_t, uint32_t);
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeVoxelApiV1 *World3DCandidateBridgeGetVoxelApiV1(uint32_t, uint32_t);

W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeCameraApiV1 *
World3DCandidateBridgeGetCameraApiV1(uint32_t version, uint32_t minimum_size);

/* Mesh extension: synchronous borrowed inputs; the bridge copies/uploads before
 * returning. category is 0 on success, or ErrorCategory ordinal + 1 on failure.
 * Counts/pointers describe the same owned descriptor streams as W08-001.
 * It does not alter the frozen production ABI v1 or camera/screenshot tables. */
#define W3D_CANDIDATE_BRIDGE_MESH_ENTRY_POINT "World3DCandidateBridgeGetMeshApiV1"
typedef struct W3DBridgeMeshDescriptor {
  uint32_t size, version;
  uint64_t generation, vertices, index_count;
  uint32_t dynamic, has_tangents;
  uint64_t positions, normals, uv0, colours, company_mask, indices, tangents;
  float bounds[6];
} W3DBridgeMeshDescriptor;
typedef struct W3DBridgeMeshInfo {
  uint32_t size, version;
  uint64_t vertices, index_count;
  uint32_t vertex_stride, index_bits, dynamic, reserved;
  float bounds[6];
} W3DBridgeMeshInfo;
typedef struct W3DBridgeMeshApiV1 {
  uint32_t size, version;
  int (*create_mesh)(W3DBridgeHandle, const W3DBridgeMeshDescriptor *, uint64_t *, uint32_t *, W3DBridgeError *);
  int (*update_mesh)(W3DBridgeHandle, uint64_t, const W3DBridgeMeshDescriptor *, uint32_t *, W3DBridgeError *);
  int (*destroy_mesh)(W3DBridgeHandle, uint64_t, uint64_t, uint32_t *, W3DBridgeError *);
  int (*mesh_info)(W3DBridgeHandle, uint64_t, uint64_t, W3DBridgeMeshInfo *, uint32_t *, W3DBridgeError *);
} W3DBridgeMeshApiV1;
typedef const W3DBridgeMeshApiV1 *(*W3DBridgeGetMeshApiV1Fn)(uint32_t, uint32_t);
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeMeshApiV1 *World3DCandidateBridgeGetMeshApiV1(uint32_t, uint32_t);

/* Synchronous texture transport. Existing V1 tables remain unchanged. */
#define W3D_CANDIDATE_BRIDGE_TEXTURE_ENTRY_POINT "World3DCandidateBridgeGetTextureApiV1"
typedef struct W3DBridgeTextureDescriptor {
  uint32_t size, version;
  uint64_t generation;
  uint32_t width, height, format, reserved;
  uint64_t byte_count, pixels;
} W3DBridgeTextureDescriptor;
typedef struct W3DBridgeTextureApiV1 {
  uint32_t size, version;
  int (*create_texture)(W3DBridgeHandle, const W3DBridgeTextureDescriptor *, uint32_t, uint64_t *, uint32_t *, W3DBridgeError *);
  int (*update_texture)(W3DBridgeHandle, uint64_t, const W3DBridgeTextureDescriptor *, uint32_t *, W3DBridgeError *);
  int (*destroy_texture)(W3DBridgeHandle, uint64_t, uint64_t, uint32_t *, W3DBridgeError *);
  int (*texture_count)(W3DBridgeHandle, uint64_t, uint64_t *, uint32_t *, W3DBridgeError *);
} W3DBridgeTextureApiV1;
typedef const W3DBridgeTextureApiV1 *(*W3DBridgeGetTextureApiV1Fn)(uint32_t, uint32_t);
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeTextureApiV1 *World3DCandidateBridgeGetTextureApiV1(uint32_t, uint32_t);

/* Separate optional extension: the frozen production ABI v1 is unchanged. */
#define W3D_CANDIDATE_BRIDGE_MATERIAL_ENTRY_POINT "World3DCandidateBridgeGetMaterialApiV1"
typedef struct W3DBridgeMaterialDescriptor {
  uint32_t size, version;
  uint64_t generation, texture;
  float base_colour[4];
  float roughness, metalness, alpha_cutoff;
  uint32_t mode, flags, reserved; /* flags: double-sided=1, cast=2, receive=4 */
} W3DBridgeMaterialDescriptor;
typedef struct W3DBridgeMaterialApiV1 {
  uint32_t size, version;
  int (*create_material)(W3DBridgeHandle, const W3DBridgeMaterialDescriptor *, uint64_t *, uint32_t *, W3DBridgeError *);
  int (*destroy_material)(W3DBridgeHandle, uint64_t, uint64_t, uint32_t *, W3DBridgeError *);
} W3DBridgeMaterialApiV1;
typedef const W3DBridgeMaterialApiV1 *(*W3DBridgeGetMaterialApiV1Fn)(uint32_t, uint32_t);
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeMaterialApiV1 *World3DCandidateBridgeGetMaterialApiV1(uint32_t, uint32_t);

/* Optional indexed pair transport; no existing V1 layout changes. */
#define W3D_CANDIDATE_BRIDGE_INDEXED_MATERIAL_ENTRY_POINT "World3DCandidateBridgeGetIndexedMaterialApiV1"
typedef struct W3DBridgeIndexedMaterialDescriptor {
  W3DBridgeMaterialDescriptor material; /* size is the complete 88-byte wire */
  uint64_t palette_texture, index_native_token, palette_native_token;
} W3DBridgeIndexedMaterialDescriptor;
typedef struct W3DBridgeIndexedMaterialApiV1 {
  uint32_t size, version;
  int (*create_indexed_material)(W3DBridgeHandle, const W3DBridgeIndexedMaterialDescriptor *, uint64_t *, uint32_t *, W3DBridgeError *);
} W3DBridgeIndexedMaterialApiV1;
typedef const W3DBridgeIndexedMaterialApiV1 *(*W3DBridgeGetIndexedMaterialApiV1Fn)(uint32_t, uint32_t);
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeIndexedMaterialApiV1 *World3DCandidateBridgeGetIndexedMaterialApiV1(uint32_t, uint32_t);

#define W3D_CANDIDATE_BRIDGE_INDEXED_COVERAGE_ENTRY_POINT "World3DCandidateBridgeGetIndexedCoverageApiV1"
typedef struct W3DBridgeIndexedCoverageDescriptor {
  uint32_t size, version;
  uint64_t generation, material, source_epoch, palette_revision, remap_revision;
} W3DBridgeIndexedCoverageDescriptor;
typedef struct W3DBridgeIndexedCoverageApiV1 {
  uint32_t size, version;
  int (*publish_coverage)(W3DBridgeHandle, const W3DBridgeIndexedCoverageDescriptor *, uint32_t *, W3DBridgeError *);
} W3DBridgeIndexedCoverageApiV1;
typedef const W3DBridgeIndexedCoverageApiV1 *(*W3DBridgeGetIndexedCoverageApiV1Fn)(uint32_t, uint32_t);
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeIndexedCoverageApiV1 *World3DCandidateBridgeGetIndexedCoverageApiV1(uint32_t, uint32_t);

#define W3D_CANDIDATE_BRIDGE_INSTANCE_ENTRY_POINT "World3DCandidateBridgeGetInstanceApiV1"
/* Instance records point to a synchronous, copied array of 96-byte neutral
 * records: transform[12], colour[4], company[4], object_id[4] (uint32). */
typedef struct W3DBridgeInstanceDescriptor {
  uint32_t size, version;
  uint64_t generation, mesh, material, mesh_handle, material_handle, count, records;
  uint32_t layer, flags, lod, reserved; /* cast=1, receive=2 */
} W3DBridgeInstanceDescriptor;
typedef struct W3DBridgeInstanceApiV1 {
  uint32_t size, version;
  int (*create_instances)(W3DBridgeHandle, const W3DBridgeInstanceDescriptor *, uint64_t *, uint32_t *, W3DBridgeError *);
  int (*update_instances)(W3DBridgeHandle, uint64_t, const W3DBridgeInstanceDescriptor *, uint32_t *, W3DBridgeError *);
  int (*destroy_instances)(W3DBridgeHandle, uint64_t, uint64_t, uint32_t *, W3DBridgeError *);
} W3DBridgeInstanceApiV1;
typedef const W3DBridgeInstanceApiV1 *(*W3DBridgeGetInstanceApiV1Fn)(uint32_t, uint32_t);
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeInstanceApiV1 *World3DCandidateBridgeGetInstanceApiV1(uint32_t, uint32_t);

#define W3D_CANDIDATE_BRIDGE_OBJECT_ENTRY_POINT "World3DCandidateBridgeGetObjectApiV1"
typedef struct W3DBridgeObjectDescriptor {
  uint32_t size, version;
  uint64_t generation, mesh, material, mesh_handle, material_handle, object_generation;
  uint32_t category, object_id, layer, reserved;
  float translation[3], rotation[4], scale[3];
} W3DBridgeObjectDescriptor;
typedef struct W3DBridgeObjectApiV1 {
  uint32_t size, version;
  int (*create_object)(W3DBridgeHandle, const W3DBridgeObjectDescriptor *, uint64_t *, uint32_t *, W3DBridgeError *);
  int (*update_object)(W3DBridgeHandle, uint64_t, const W3DBridgeObjectDescriptor *, uint32_t *, W3DBridgeError *);
  int (*destroy_object)(W3DBridgeHandle, uint64_t, uint64_t, uint32_t *, W3DBridgeError *);
} W3DBridgeObjectApiV1;
typedef const W3DBridgeObjectApiV1 *(*W3DBridgeGetObjectApiV1Fn)(uint32_t, uint32_t);
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeObjectApiV1 *World3DCandidateBridgeGetObjectApiV1(uint32_t, uint32_t);

#define W3D_CANDIDATE_BRIDGE_FENCE_ENTRY_POINT "World3DCandidateBridgeGetFenceApiV1"
#define W3D_CANDIDATE_BRIDGE_SCENE_ENTRY_POINT "World3DCandidateBridgeGetSceneApiV1"
/** Optional scene-control extension; the original80-byte base ABI is unchanged. */
typedef struct W3DBridgeSceneApiV1 {
  uint32_t size;
  uint32_t version;
  int (*set_landscape)(W3DBridgeHandle, uint64_t generation, uint32_t enabled, W3DBridgeError *);
  /** Shadows 0 to 3 as in gui.world3d_shadows; the mirror image of water at the given height, or none. */
  int (*set_light)(W3DBridgeHandle, uint64_t generation, uint32_t shadows, uint32_t mirror, float level, W3DBridgeError *);
} W3DBridgeSceneApiV1;
typedef const W3DBridgeSceneApiV1 *(*W3DBridgeGetSceneApiV1Fn)(uint32_t, uint32_t);
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeSceneApiV1 *World3DCandidateBridgeGetSceneApiV1(uint32_t, uint32_t);
typedef struct W3DBridgeFrameProgress {
  uint32_t size, version;
  uint64_t submitted, completed;
} W3DBridgeFrameProgress;
typedef struct W3DBridgeFenceApiV1 {
  uint32_t size, version;
  int (*progress)(W3DBridgeHandle, uint64_t, W3DBridgeFrameProgress *, uint32_t *, W3DBridgeError *);
  int (*wait_idle)(W3DBridgeHandle, uint64_t, uint32_t *, W3DBridgeError *);
} W3DBridgeFenceApiV1;
typedef const W3DBridgeFenceApiV1 *(*W3DBridgeGetFenceApiV1Fn)(uint32_t, uint32_t);
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeFenceApiV1 *World3DCandidateBridgeGetFenceApiV1(uint32_t, uint32_t);

/* Optional opt-in capture; borrowed output buffers are filled synchronously.
 * IDs are RGB24 indices into sorted keys; index zero is background. */
typedef struct W3DBridgeVisualKey {
  uint32_t category, authoritative_id;
  uint64_t generation;
  uint32_t layer, reserved;
} W3DBridgeVisualKey;
typedef struct W3DBridgeVisualOutput {
  uint32_t size, version;
  uint64_t colour, ids, depth, keys;
  uint64_t pixel_capacity, key_capacity;
  W3DBridgeExtent extent;
  uint32_t key_count, reverse_depth;
  uint64_t present_sequence;
} W3DBridgeVisualOutput;
typedef struct W3DBridgeVisualApiV1 {
  uint32_t size, version;
  int (*enable)(W3DBridgeHandle, uint64_t generation, W3DBridgeError *);
  int (*capture)(W3DBridgeHandle, uint64_t generation, uint64_t present_sequence, W3DBridgeVisualOutput *, W3DBridgeError *);
} W3DBridgeVisualApiV1;
typedef const W3DBridgeVisualApiV1 *(*W3DBridgeGetVisualApiV1Fn)(uint32_t, uint32_t);
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeVisualApiV1 *World3DCandidateBridgeGetVisualApiV1(uint32_t, uint32_t);

/* Independent read-only resource extension; the original ABI is unchanged. */
typedef struct W3DBridgeResourceCounts {
  uint64_t generation, meshes, materials, objects, instance_batches;
} W3DBridgeResourceCounts;
typedef struct W3DBridgeResourceApiV1 {
  uint32_t size, version;
  int (*get_counts)(W3DBridgeHandle, uint64_t generation, W3DBridgeResourceCounts *, W3DBridgeError *);
} W3DBridgeResourceApiV1;
typedef const W3DBridgeResourceApiV1 *(*W3DBridgeGetResourceApiV1Fn)(uint32_t, uint32_t);
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeResourceApiV1 *World3DCandidateBridgeGetResourceApiV1(uint32_t, uint32_t);

typedef struct W3DBridgeScreenshotApiV1 {
  uint32_t size;
  uint32_t version;
  int (*readback_rgba8)(W3DBridgeHandle handle, uint64_t generation,
                       uint64_t pixels, uint64_t capacity, W3DBridgeExtent *extent,
                       W3DBridgeError *error);
} W3DBridgeScreenshotApiV1;

typedef const W3DBridgeScreenshotApiV1 *(*W3DBridgeGetScreenshotApiV1Fn)(uint32_t version, uint32_t minimum_size);

W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeScreenshotApiV1 *
World3DCandidateBridgeGetScreenshotApiV1(uint32_t version, uint32_t minimum_size);

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
typedef struct W3DBridgeW02014TestApiV1 {
  uint32_t size;
  uint32_t version;
  int (*arm_one_shot_fault)(W3DBridgeHandle handle,
                            const W3DBridgeW02014FaultArm *arm,
                            W3DBridgeError *error);
  int (*get_last_failure_witness)(
      W3DBridgeHandle handle, W3DBridgeW02014FailureWitness *witness,
      W3DBridgeError *error);
} W3DBridgeW02014TestApiV1;
#endif

typedef const W3DBridgeApiV1 *(*W3DBridgeGetApiV1Fn)(uint32_t requested_version,
                                                     uint32_t minimum_size);

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
typedef const W3DBridgeW02014TestApiV1 *(*W3DBridgeGetW02014TestApiV1Fn)(
    uint32_t requested_version, uint32_t minimum_size);
#endif

/* Exported bridge entry point resolved by the runtime owner with dlsym(). */
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeApiV1 *
World3DCandidateBridgeGetApiV1(uint32_t requested_version,
                               uint32_t minimum_size);

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeW02014TestApiV1 *
World3DCandidateBridgeGetW02014TestApiV1(uint32_t requested_version,
                                          uint32_t minimum_size);
#endif

#if defined(__cplusplus)
}
#endif

#if defined(__cplusplus)
#include <cstddef>
#include <cmath>
#include <type_traits>
static_assert(sizeof(W3DBridgeMeshDescriptor) == 120u && alignof(W3DBridgeMeshDescriptor) == 8u);
static_assert(sizeof(W3DBridgeMeshInfo) == 64u && alignof(W3DBridgeMeshInfo) == 8u);
static_assert(sizeof(W3DBridgeMeshApiV1) == 40u && offsetof(W3DBridgeMeshApiV1,create_mesh) == 8u);
static_assert(std::is_standard_layout_v<W3DBridgeMeshDescriptor> && std::is_trivial_v<W3DBridgeMeshDescriptor>);

/* Shared pure validation used on both sides before any camera/upload mutation. */
inline bool W3DBridgeValidateCamera(const W3DBridgeCamera &camera, W3DBridgeExtent logical, W3DBridgeExtent drawable, uint64_t generation)
{
  if (camera.size < sizeof(camera) || camera.version != W3D_CANDIDATE_BRIDGE_CAMERA_ABI_VERSION ||
      generation == 0 || camera.generation != generation || logical.width == 0 || logical.height == 0 || drawable.width == 0 || drawable.height == 0) return false;
  bool different = false;
  for (size_t i = 0; i < 3; ++i) {
    if (!std::isfinite(camera.position[i]) || !std::isfinite(camera.target[i])) return false;
    different |= camera.position[i] != camera.target[i];
  }
  if (!different || !std::isfinite(camera.vertical_fov_degrees) || !std::isfinite(camera.near_plane) || !std::isfinite(camera.far_plane)) return false;
  if (camera.vertical_fov_degrees < 25 || camera.vertical_fov_degrees > 80 || camera.near_plane <= 0 || camera.far_plane <= camera.near_plane) return false;
  auto inside = [](const W3DBridgeViewportRect &rect, W3DBridgeExtent extent) {
    return rect.left < rect.right && rect.top < rect.bottom && rect.right <= extent.width && rect.bottom <= extent.height;
  };
  if (!inside(camera.logical_viewport, logical) || !inside(camera.drawable_viewport, drawable)) return false;
  const double scale_x = double(drawable.width) / logical.width;
  const double scale_y = double(drawable.height) / logical.height;
  return camera.drawable_viewport.left == std::floor(camera.logical_viewport.left * scale_x) &&
      camera.drawable_viewport.top == std::floor(camera.logical_viewport.top * scale_y) &&
      camera.drawable_viewport.right == std::ceil(camera.logical_viewport.right * scale_x) &&
      camera.drawable_viewport.bottom == std::ceil(camera.logical_viewport.bottom * scale_y);
}

static_assert(std::is_standard_layout_v<W3DBridgeCamera> && std::is_trivial_v<W3DBridgeCamera>);
static_assert(std::is_standard_layout_v<W3DBridgeViewportRect> && std::is_trivial_v<W3DBridgeViewportRect>);
static_assert(std::is_standard_layout_v<W3DBridgeCameraApiV1> && std::is_trivial_v<W3DBridgeCameraApiV1>);
static_assert(sizeof(W3DBridgeViewportRect) == 16u && alignof(W3DBridgeViewportRect) == 4u);
static_assert(sizeof(W3DBridgeCamera) == 88u && alignof(W3DBridgeCamera) == 8u);
static_assert(offsetof(W3DBridgeCamera, size) == 0u && offsetof(W3DBridgeCamera, version) == 4u &&
              offsetof(W3DBridgeCamera, generation) == 8u && offsetof(W3DBridgeCamera, position) == 16u &&
              offsetof(W3DBridgeCamera, target) == 28u && offsetof(W3DBridgeCamera, vertical_fov_degrees) == 40u &&
              offsetof(W3DBridgeCamera, near_plane) == 44u && offsetof(W3DBridgeCamera, far_plane) == 48u &&
              offsetof(W3DBridgeCamera, logical_viewport) == 52u && offsetof(W3DBridgeCamera, drawable_viewport) == 68u);
static_assert(sizeof(W3DBridgeCameraApiV1) == 16u && alignof(W3DBridgeCameraApiV1) == 8u);
static_assert(offsetof(W3DBridgeCameraApiV1, present_camera) == 8u);
static_assert(std::is_standard_layout_v<W3DBridgeExtent> &&
              std::is_trivial_v<W3DBridgeExtent>);
static_assert(std::is_standard_layout_v<W3DBridgeError> &&
              std::is_trivial_v<W3DBridgeError>);
static_assert(std::is_standard_layout_v<W3DBridgeConfig> &&
              std::is_trivial_v<W3DBridgeConfig>);
static_assert(std::is_standard_layout_v<W3DBridgeOverlay> &&
              std::is_trivial_v<W3DBridgeOverlay>);
static_assert(std::is_standard_layout_v<W3DBridgeCounts> &&
              std::is_trivial_v<W3DBridgeCounts>);
static_assert(std::is_standard_layout_v<W3DBridgeFrameWitness> &&
              std::is_trivial_v<W3DBridgeFrameWitness>);
static_assert(std::is_standard_layout_v<W3DBridgeMetalDeviceWitness> &&
              std::is_trivial_v<W3DBridgeMetalDeviceWitness>);
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
static_assert(std::is_standard_layout_v<W3DBridgeW02014FaultArm> &&
              std::is_trivial_v<W3DBridgeW02014FaultArm>);
static_assert(std::is_standard_layout_v<W3DBridgeW02014FailureWitness> &&
              std::is_trivial_v<W3DBridgeW02014FailureWitness>);
#endif
static_assert(sizeof(W3DBridgeHandle) == 8u);
static_assert(sizeof(W3DBridgeExtent) == 8u && alignof(W3DBridgeExtent) == 4u);
static_assert(offsetof(W3DBridgeExtent, width) == 0u &&
              offsetof(W3DBridgeExtent, height) == 4u);
static_assert(sizeof(W3DBridgeError) == 16u && alignof(W3DBridgeError) == 8u);
static_assert(offsetof(W3DBridgeError, data) == 0u &&
              offsetof(W3DBridgeError, capacity) == 8u &&
              offsetof(W3DBridgeError, written) == 12u);
static_assert(sizeof(W3DBridgeConfig) == 72u && alignof(W3DBridgeConfig) == 8u);
static_assert(offsetof(W3DBridgeConfig, size) == 0u &&
              offsetof(W3DBridgeConfig, version) == 4u &&
              offsetof(W3DBridgeConfig, host_view) == 8u &&
              offsetof(W3DBridgeConfig, logical) == 16u &&
              offsetof(W3DBridgeConfig, drawable) == 24u &&
              offsetof(W3DBridgeConfig, generation) == 32u &&
              offsetof(W3DBridgeConfig, renderer_path) == 40u &&
              offsetof(W3DBridgeConfig, media_path) == 48u &&
              offsetof(W3DBridgeConfig, pbs_cache_path) == 56u &&
              offsetof(W3DBridgeConfig, unlit_cache_path) == 64u);
static_assert(sizeof(W3DBridgeOverlay) == 40u &&
              alignof(W3DBridgeOverlay) == 8u);
static_assert(offsetof(W3DBridgeOverlay, pixels) == 0u &&
              offsetof(W3DBridgeOverlay, pitch_pixels) == 8u &&
              offsetof(W3DBridgeOverlay, left) == 12u &&
              offsetof(W3DBridgeOverlay, top) == 16u &&
              offsetof(W3DBridgeOverlay, right) == 20u &&
              offsetof(W3DBridgeOverlay, bottom) == 24u &&
              offsetof(W3DBridgeOverlay, generation) == 32u);
static_assert(sizeof(W3DBridgeCounts) == 24u && alignof(W3DBridgeCounts) == 4u);
static_assert(offsetof(W3DBridgeCounts, engine_root) == 0u &&
              offsetof(W3DBridgeCounts, render_system) == 4u &&
              offsetof(W3DBridgeCounts, workspaces) == 8u &&
              offsetof(W3DBridgeCounts, renderer_children) == 12u &&
              offsetof(W3DBridgeCounts, native_windows) == 16u &&
              offsetof(W3DBridgeCounts, active) == 20u);
static_assert(sizeof(W3DBridgeFrameWitness) == 112u &&
              alignof(W3DBridgeFrameWitness) == 8u);
static_assert(offsetof(W3DBridgeFrameWitness, generation) == 0u &&
              offsetof(W3DBridgeFrameWitness, upload_sequence) == 8u &&
              offsetof(W3DBridgeFrameWitness, render_sequence) == 16u &&
              offsetof(W3DBridgeFrameWitness, present_sequence) == 24u &&
              offsetof(W3DBridgeFrameWitness, root_identity) == 32u &&
              offsetof(W3DBridgeFrameWitness, render_system_identity) == 40u &&
              offsetof(W3DBridgeFrameWitness, workspace_identity) == 48u &&
              offsetof(W3DBridgeFrameWitness, readback_workspace_identity) == 56u &&
              offsetof(W3DBridgeFrameWitness, overlay_identity) == 64u &&
              offsetof(W3DBridgeFrameWitness, native_window_identity) == 72u &&
              offsetof(W3DBridgeFrameWitness, host_view_identity) == 80u &&
              offsetof(W3DBridgeFrameWitness, counts) == 88u);
static_assert(sizeof(W3DBridgeMetalDeviceWitness) == 24u &&
              alignof(W3DBridgeMetalDeviceWitness) == 8u);
static_assert(offsetof(W3DBridgeMetalDeviceWitness, device_identity) == 0u &&
              offsetof(W3DBridgeMetalDeviceWitness, current_allocated_size) == 8u &&
              offsetof(W3DBridgeMetalDeviceWitness, available) == 16u);
static_assert(sizeof(W3DBridgeApiV1) == 80u && alignof(W3DBridgeApiV1) == 8u);
static_assert(offsetof(W3DBridgeApiV1, size) == 0u &&
              offsetof(W3DBridgeApiV1, version) == 4u &&
              offsetof(W3DBridgeApiV1, create) == 8u &&
              offsetof(W3DBridgeApiV1, initialise) == 16u &&
              offsetof(W3DBridgeApiV1, present) == 24u &&
              offsetof(W3DBridgeApiV1, set_active) == 32u &&
              offsetof(W3DBridgeApiV1, get_counts) == 40u &&
              offsetof(W3DBridgeApiV1, shutdown) == 48u &&
              offsetof(W3DBridgeApiV1, destroy) == 56u &&
              offsetof(W3DBridgeApiV1, get_frame_witness) == 64u &&
              offsetof(W3DBridgeApiV1, get_metal_device_witness) == 72u);
static_assert(sizeof(W3DBridgeGetApiV1Fn) == 8u);
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
static_assert(sizeof(W3DBridgeW02014FaultArm) == 40u &&
              alignof(W3DBridgeW02014FaultArm) == 8u);
static_assert(offsetof(W3DBridgeW02014FaultArm, size) == 0u &&
              offsetof(W3DBridgeW02014FaultArm, generation) == 16u &&
              offsetof(W3DBridgeW02014FaultArm, token_digest) == 32u);
static_assert(sizeof(W3DBridgeW02014FailureWitness) == 80u &&
              alignof(W3DBridgeW02014FailureWitness) == 8u);
static_assert(offsetof(W3DBridgeW02014FailureWitness, generation) == 16u &&
              offsetof(W3DBridgeW02014FailureWitness, token_digest) == 32u &&
              offsetof(W3DBridgeW02014FailureWitness, render_one_frame_entered) == 56u);
static_assert(sizeof(W3DBridgeW02014TestApiV1) == 24u &&
              alignof(W3DBridgeW02014TestApiV1) == 8u);
static_assert(sizeof(W3DBridgeGetW02014TestApiV1Fn) == 8u);
#endif
#endif

#endif
