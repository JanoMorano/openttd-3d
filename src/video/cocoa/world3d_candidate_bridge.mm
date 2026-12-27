/* Dynamically loaded candidate implementation; only this image owns OGRE
 * objects. */
#include "world3d_candidate_bridge_api.h"
#include "world3d_ogre_compositor.h"
#include "world3d_texture_bridge_codec.h"
#include "world3d_indexed_material_bridge_codec.h"
#include "world3d_platform.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <filesystem>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <unordered_set>

namespace {

struct CandidateBridge {
  World3DOgreCompositor compositor;
  uint64_t generation = 0;
  uint64_t upload_sequence = 0;
  uint64_t render_sequence = 0;
  uint64_t present_sequence = 0;
  bool voxel_frontend = false;
  bool submissions_started = false, visual_changed = true;
  std::unique_ptr<World3DVisualScene> visual;
  std::map<uint64_t,World3DIndexedMaterialValue> indexed_materials;
};

std::mutex bridge_mutex;
std::unordered_set<CandidateBridge *> bridge_instances;

bool ValidErrorBuffer(const W3DBridgeError *error) {
  return error != nullptr && ((error->data == 0 && error->capacity == 0) ||
                              (error->data != 0 && error->capacity != 0));
}

void ClearError(W3DBridgeError *error) {
  error->written = 0;
  if (error->capacity != 0)
    reinterpret_cast<char *>(static_cast<uintptr_t>(error->data))[0] = '\0';
}

int Fail(W3DBridgeError *error, const std::string &message) {
  if (!ValidErrorBuffer(error))
    return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  ClearError(error);
  if (error->capacity != 0) {
    const size_t length =
        std::min(message.size(), static_cast<size_t>(error->capacity - 1u));
    std::memcpy(reinterpret_cast<char *>(static_cast<uintptr_t>(error->data)),
                message.data(), length);
    reinterpret_cast<char *>(static_cast<uintptr_t>(error->data))[length] =
        '\0';
    error->written = static_cast<uint32_t>(length);
  }
  return W3D_CANDIDATE_BRIDGE_FAILED;
}

bool GetInstance(W3DBridgeHandle handle, CandidateBridge *&instance,
                 W3DBridgeError *error) {
  instance =
      reinterpret_cast<CandidateBridge *>(static_cast<uintptr_t>(handle));
  if (handle == 0 ||
      bridge_instances.find(instance) == bridge_instances.end()) {
    Fail(error, "candidate bridge handle is invalid");
    return false;
  }
  return true;
}

bool GetPath(uint64_t value, const char *field, std::string &path,
             W3DBridgeError *error) {
  if (value == 0) {
    Fail(error, std::string(field) + " is required");
    return false;
  }
  const char *const input =
      reinterpret_cast<const char *>(static_cast<uintptr_t>(value));
  const size_t length = strnlen(input, 4097u);
  if (length == 0 || length > 4096u ||
      !std::filesystem::path(input).is_absolute()) {
    Fail(error, std::string(field) + " must be a bounded absolute path");
    return false;
  }
  path.assign(input, length);
  return true;
}

int Create(W3DBridgeHandle *handle, W3DBridgeError *error) {
  if (!ValidErrorBuffer(error) || handle == nullptr)
    return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  ClearError(error);
  if (*handle != 0)
    return Fail(error, "candidate bridge output handle must be zero");
  try {
    std::unique_ptr<CandidateBridge> instance(new CandidateBridge());
    std::lock_guard<std::mutex> lock(bridge_mutex);
    bridge_instances.insert(instance.get());
    *handle = static_cast<W3DBridgeHandle>(
        reinterpret_cast<uintptr_t>(instance.release()));
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &exception) {
    return Fail(error, exception.what());
  } catch (...) {
    return Fail(error, "candidate bridge creation failed");
  }
}

int InitialiseInternal(W3DBridgeHandle handle, const W3DBridgeConfig *config,
               W3DBridgeError *error, bool voxel_frontend) {
  if (!ValidErrorBuffer(error) || config == nullptr ||
      config->size < sizeof(*config) ||
      config->version != W3D_CANDIDATE_BRIDGE_ABI_VERSION) {
    return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  }
  ClearError(error);
  try {
    std::string renderer_path;
    std::string media_path;
    std::string pbs_cache_path;
    std::string unlit_cache_path;
    if (!GetPath(config->renderer_path, "renderer path", renderer_path,
                 error) ||
        !GetPath(config->media_path, "media path", media_path, error)) {
      return W3D_CANDIDATE_BRIDGE_FAILED;
    }
#if !defined(_WIN32) // The Direct3D package ships no shader cache.
    if (!GetPath(config->pbs_cache_path, "PBS cache path", pbs_cache_path,
                 error) ||
        !GetPath(config->unlit_cache_path, "Unlit cache path", unlit_cache_path,
                 error)) {
      return W3D_CANDIDATE_BRIDGE_FAILED;
    }
#endif

    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle, instance, error))
      return W3D_CANDIDATE_BRIDGE_FAILED;
    if (instance->compositor.IsReady())
      return Fail(error, "candidate bridge is already initialised");
    World3DOgreCompositorConfig native{};
    native.borrowed_host_view = static_cast<uintptr_t>(config->host_view);
    native.logical = {config->logical.width, config->logical.height};
    native.drawable = {config->drawable.width, config->drawable.height};
    native.generation = config->generation;
    native.metal_plugin_path = renderer_path.c_str();
    native.hlms_media_path = media_path.c_str();
#if !defined(_WIN32)
    native.pbs_disk_cache_path = pbs_cache_path.c_str();
    native.unlit_disk_cache_path = unlit_cache_path.c_str();
#endif
    native.voxel_frontend = voxel_frontend;
    std::string compositor_error;
    if (!instance->compositor.Initialise(native, compositor_error))
      return Fail(error, compositor_error);
    instance->generation = config->generation;
    instance->upload_sequence = 0;
    instance->render_sequence = 0;
    instance->present_sequence = 0;
    instance->voxel_frontend = voxel_frontend;
    instance->submissions_started = false;
    instance->visual_changed = true;
    instance->visual.reset();
    instance->indexed_materials.clear();
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &exception) {
    return Fail(error, exception.what());
  } catch (...) {
    return Fail(error, "candidate bridge initialisation failed");
  }
}

int Initialise(W3DBridgeHandle handle, const W3DBridgeConfig *config, W3DBridgeError *error) {
  return InitialiseInternal(handle, config, error, false);
}

int InitialiseVoxel(W3DBridgeHandle handle, const W3DBridgeConfig *config, W3DBridgeError *error) {
  return InitialiseInternal(handle, config, error, true);
}

int PresentVoxel(W3DBridgeHandle handle, const W3DBridgeCamera *camera, W3DBridgeError *error) {
  if (!ValidErrorBuffer(error) || camera == nullptr) return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle, instance, error)) return W3D_CANDIDATE_BRIDGE_FAILED;
    if (!instance->voxel_frontend || instance->present_sequence == UINT64_MAX)
      return Fail(error, "voxel presentation mode/sequence rejected");
    const auto logical = instance->compositor.GetLogicalExtent();
    const auto drawable = instance->compositor.GetDrawableExtent();
    if (!W3DBridgeValidateCamera(*camera, {logical.width, logical.height}, {drawable.width, drawable.height}, instance->generation))
      return Fail(error, "voxel camera rejected");
    World3DOgreCamera view{};
    view.generation = camera->generation;
    std::copy_n(camera->position, 3, view.position); std::copy_n(camera->target, 3, view.target);
    view.vertical_fov_degrees = camera->vertical_fov_degrees; view.near_plane = camera->near_plane; view.far_plane = camera->far_plane;
    view.logical_viewport = {camera->logical_viewport.left, camera->logical_viewport.top, camera->logical_viewport.right, camera->logical_viewport.bottom};
    view.drawable_viewport = {camera->drawable_viewport.left, camera->drawable_viewport.top, camera->drawable_viewport.right, camera->drawable_viewport.bottom};
    std::string message;
    if (!instance->compositor.PresentVoxel(view, message)) return Fail(error, message);
    ++instance->render_sequence; ++instance->present_sequence;
    instance->visual_changed = false;
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &exception) { return Fail(error, exception.what()); }
  catch (...) { return Fail(error, "voxel presentation failed"); }
}

int PresentInternal(W3DBridgeHandle handle, const W3DBridgeOverlay *overlay,
                    const W3DBridgeCamera *camera, W3DBridgeError *error) {
  if (!ValidErrorBuffer(error) || overlay == nullptr || overlay->pixels == 0) {
    return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  }
  ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle, instance, error))
      return W3D_CANDIDATE_BRIDGE_FAILED;
    if (instance->voxel_frontend) return Fail(error, "Classic overlay is forbidden in the voxel frontend");
    if (camera != nullptr) {
      const auto logical = instance->compositor.GetLogicalExtent();
      const auto drawable = instance->compositor.GetDrawableExtent();
      if (!W3DBridgeValidateCamera(*camera, {logical.width, logical.height}, {drawable.width, drawable.height}, instance->generation))
        return Fail(error, "candidate bridge camera snapshot rejected");
    }
    if (instance->generation != overlay->generation ||
        instance->upload_sequence == UINT64_MAX ||
        instance->render_sequence == UINT64_MAX ||
        instance->present_sequence == UINT64_MAX) {
      return Fail(error, "candidate bridge presentation generation or sequence rejected");
    }
    World3DOgreOverlay native{
        reinterpret_cast<const uint8_t *>(
            static_cast<uintptr_t>(overlay->pixels)),
        overlay->pitch_pixels,
        {overlay->left, overlay->top, overlay->right, overlay->bottom},
        overlay->generation};
    std::string compositor_error;
    if (!instance->compositor.UploadOverlay(native, compositor_error)) {
      return Fail(error, compositor_error);
    }
    ++instance->upload_sequence;
    if (camera != nullptr) {
      const World3DOgreCamera native_camera{camera->generation,
          {camera->position[0], camera->position[1], camera->position[2]}, {camera->target[0], camera->target[1], camera->target[2]},
          camera->vertical_fov_degrees, camera->near_plane, camera->far_plane,
          {camera->logical_viewport.left, camera->logical_viewport.top, camera->logical_viewport.right, camera->logical_viewport.bottom},
          {camera->drawable_viewport.left, camera->drawable_viewport.top, camera->drawable_viewport.right, camera->drawable_viewport.bottom}};
      if (!instance->compositor.PresentCamera(native, native_camera, compositor_error)) return Fail(error, compositor_error);
    } else if (!instance->compositor.RenderFrame(overlay->generation, compositor_error)) {
      return Fail(error, compositor_error);
    }
    ++instance->render_sequence;
    ++instance->present_sequence;
    instance->visual_changed = false;
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &exception) {
    return Fail(error, exception.what());
  } catch (...) {
    return Fail(error, "candidate bridge presentation failed");
  }
}

int Present(W3DBridgeHandle handle, const W3DBridgeOverlay *overlay, W3DBridgeError *error) {
  return PresentInternal(handle, overlay, nullptr, error);
}

int PresentCamera(W3DBridgeHandle handle, const W3DBridgeOverlay *overlay, const W3DBridgeCamera *camera, W3DBridgeError *error) {
  if (camera == nullptr) return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  return PresentInternal(handle, overlay, camera, error);
}

int GetFrameWitness(W3DBridgeHandle handle, W3DBridgeFrameWitness *witness,
                    W3DBridgeError *error) {
  if (!ValidErrorBuffer(error) || witness == nullptr)
    return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle, instance, error))
      return W3D_CANDIDATE_BRIDGE_FAILED;
    const World3DOgreCompositorFrameWitness native =
        instance->compositor.GetFrameWitness();
    *witness = {native.generation,
                instance->upload_sequence,
                instance->render_sequence,
                instance->present_sequence,
                native.root_identity,
                native.render_system_identity,
                native.workspace_identity,
                native.readback_workspace_identity,
                native.overlay_identity,
                native.native_window_identity,
                native.host_view_identity,
                {native.counts.root,
                 native.counts.render_system,
                 native.counts.workspaces,
                 native.counts.renderer_children,
                 native.counts.native_windows,
                 native.counts.active}};
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &exception) {
    return Fail(error, exception.what());
  } catch (...) {
    return Fail(error, "candidate bridge frame witness failed");
  }
}

int SetActive(W3DBridgeHandle handle, uint32_t active, W3DBridgeError *error) {
  if (!ValidErrorBuffer(error) || active > 1u)
    return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle, instance, error))
      return W3D_CANDIDATE_BRIDGE_FAILED;
    std::string compositor_error;
    if (!instance->compositor.SetActive(active != 0u, compositor_error))
      return Fail(error, compositor_error);
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &exception) {
    return Fail(error, exception.what());
  } catch (...) {
    return Fail(error, "candidate bridge activation failed");
  }
}

int GetMetalDeviceWitness(W3DBridgeHandle handle,
                          W3DBridgeMetalDeviceWitness *witness,
                          W3DBridgeError *error) {
  if (!ValidErrorBuffer(error) || witness == nullptr)
    return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle, instance, error))
      return W3D_CANDIDATE_BRIDGE_FAILED;
    const World3DOgreMetalDeviceWitness native =
        instance->compositor.GetMetalDeviceWitness();
    *witness = {native.device_identity, native.current_allocated_size,
                native.available, 0};
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &exception) {
    return Fail(error, exception.what());
  } catch (...) {
    return Fail(error, "candidate bridge Metal device witness failed");
  }
}

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
bool ValidW02014Arm(const W3DBridgeW02014FaultArm *arm) {
  return arm != nullptr && arm->size == sizeof(*arm) &&
         arm->version == W3D_CANDIDATE_BRIDGE_TEST_ABI_VERSION &&
         arm->fault == W3D_CANDIDATE_BRIDGE_TEST_FAULT_METAL_NEXT_DRAWABLE_UNAVAILABLE &&
         arm->reserved == 0 && arm->generation != 0 &&
         arm->expected_present_sequence != 0 && arm->token_digest != 0;
}

int ArmW02014OneShotFault(W3DBridgeHandle handle,
                          const W3DBridgeW02014FaultArm *arm,
                          W3DBridgeError *error) {
  if (!ValidErrorBuffer(error) || !ValidW02014Arm(arm))
    return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle, instance, error))
      return W3D_CANDIDATE_BRIDGE_FAILED;
    if (instance->generation != arm->generation ||
        arm->expected_present_sequence != instance->present_sequence + 1u) {
      return Fail(error, "W02-014 test fault generation or present sequence rejected");
    }
    std::string compositor_error;
    if (!instance->compositor.ArmW02014OneShotFault(
            {arm->generation, arm->expected_present_sequence, arm->token_digest},
            compositor_error))
      return Fail(error, compositor_error);
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &exception) {
    return Fail(error, exception.what());
  } catch (...) {
    return Fail(error, "W02-014 test fault arm failed");
  }
}

int GetW02014FailureWitness(W3DBridgeHandle handle,
                            W3DBridgeW02014FailureWitness *witness,
                            W3DBridgeError *error) {
  if (!ValidErrorBuffer(error) || witness == nullptr)
    return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle, instance, error))
      return W3D_CANDIDATE_BRIDGE_FAILED;
    World3DOgreW02014FailureWitness native{};
    std::string compositor_error;
    if (!instance->compositor.TakeW02014FailureWitness(native, compositor_error))
      return Fail(error, compositor_error);
    *witness = {sizeof(*witness), W3D_CANDIDATE_BRIDGE_TEST_ABI_VERSION,
                W3D_CANDIDATE_BRIDGE_TEST_FAULT_METAL_NEXT_DRAWABLE_UNAVAILABLE,
                native.complete, native.generation, native.present_sequence,
                native.token_digest, native.device_registry_id_before,
                native.device_registry_id_after, native.render_one_frame_entered,
                native.next_drawable_call_delta, native.next_drawable_returned_nil,
                native.device_restored, native.frame_aborted, 0};
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &exception) {
    return Fail(error, exception.what());
  } catch (...) {
    return Fail(error, "W02-014 test fault witness failed");
  }
}
#endif

int GetCounts(W3DBridgeHandle handle, W3DBridgeCounts *counts,
              W3DBridgeError *error) {
  if (!ValidErrorBuffer(error) || counts == nullptr)
    return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle, instance, error))
      return W3D_CANDIDATE_BRIDGE_FAILED;
    const World3DOgreCompositorCounts native = instance->compositor.GetCounts();
    *counts = {native.root,           native.render_system,
               native.workspaces,     native.renderer_children,
               native.native_windows, native.active};
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &exception) {
    return Fail(error, exception.what());
  } catch (...) {
    return Fail(error, "candidate bridge counts failed");
  }
}

int Shutdown(W3DBridgeHandle handle, uint64_t generation,
             W3DBridgeError *error) {
  if (!ValidErrorBuffer(error))
    return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle, instance, error))
      return W3D_CANDIDATE_BRIDGE_FAILED;
    std::string compositor_error;
    if (!instance->compositor.Shutdown(generation, compositor_error))
      return Fail(error, compositor_error);
    instance->visual.reset();
    instance->generation = 0;
    instance->indexed_materials.clear();
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &exception) {
    return Fail(error, exception.what());
  } catch (...) {
    return Fail(error, "candidate bridge shutdown failed");
  }
}

void Destroy(W3DBridgeHandle handle) {
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *const instance =
        reinterpret_cast<CandidateBridge *>(static_cast<uintptr_t>(handle));
    const auto found = bridge_instances.find(instance);
    if (handle == 0 || found == bridge_instances.end())
      return;
    if (instance->compositor.IsReady()) {
      std::string ignored;
      instance->compositor.SetActive(false, ignored);
      instance->compositor.Shutdown(instance->generation, ignored);
    }
    bridge_instances.erase(found);
    delete instance;
  } catch (...) {
  }
}

int ReadbackRGBA8(W3DBridgeHandle handle, uint64_t generation, uint64_t pixels,
                 uint64_t capacity, W3DBridgeExtent *extent, W3DBridgeError *error) {
  if (!ValidErrorBuffer(error) || pixels == 0 || extent == nullptr)
    return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle, instance, error)) return W3D_CANDIDATE_BRIDGE_FAILED;
    const auto expected = instance->compositor.GetDrawableExtent();
    if (generation != instance->generation || instance->present_sequence == 0 ||
        capacity != uint64_t(expected.width) * expected.height * 4u)
      return Fail(error, "composed screenshot generation or capacity rejected");
    std::vector<uint8_t> captured;
    World3DOgreExtent actual{};
    std::string message;
    if (!instance->compositor.ReadbackRGBA8(generation, captured, actual, message))
      return Fail(error, message);
    if (captured.size() != capacity || actual.width != expected.width || actual.height != expected.height)
      return Fail(error, "composed screenshot extent rejected");
    std::memcpy(reinterpret_cast<void *>(static_cast<uintptr_t>(pixels)), captured.data(), captured.size());
    *extent = {actual.width, actual.height};
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &exception) {
    return Fail(error, exception.what());
  } catch (...) {
    return Fail(error, "composed screenshot readback failed");
  }
}

using World3D::Backend::Error;
using World3D::Backend::ErrorCategory;
using World3D::Backend::Status;
using World3D::Backend::Result;

Result<World3D::Scene::MeshDescriptor> CopyMeshDescriptor(const W3DBridgeMeshDescriptor *input) {
  if (input == nullptr || input->size != sizeof(*input) || input->version != 1u ||
      input->vertices < 3 || input->vertices > UINT32_MAX || input->index_count < 3 ||
      input->index_count > UINT32_MAX || input->index_count % 3 != 0 ||
      input->dynamic > 1 || input->has_tangents > 1 ||
      input->positions == 0 || input->normals == 0 || input->uv0 == 0 ||
      input->colours == 0 || input->company_mask == 0 || input->indices == 0 ||
      (input->has_tangents != 0 && input->tangents == 0))
    return Error(ErrorCategory::InvalidData, "invalid mesh ABI descriptor");
  World3D::Scene::MeshDescriptor mesh;
  const auto copy = [](auto &out, uint64_t pointer, size_t count) {
    using T = typename std::remove_reference_t<decltype(out)>::value_type;
    if (pointer % alignof(T) != 0) return false;
    const auto *source = reinterpret_cast<const T *>(static_cast<uintptr_t>(pointer));
    out.assign(source, source + count);
    return true;
  };
  if (!copy(mesh.positions,input->positions,input->vertices) || !copy(mesh.normals,input->normals,input->vertices) ||
      !copy(mesh.uv0,input->uv0,input->vertices) || !copy(mesh.colours,input->colours,input->vertices) ||
      !copy(mesh.company_mask,input->company_mask,input->vertices) || !copy(mesh.indices,input->indices,input->index_count) ||
      (input->has_tangents != 0 && !copy(mesh.tangents,input->tangents,input->vertices)))
    return Error(ErrorCategory::InvalidData, "misaligned mesh ABI stream");
  mesh.bounds = {{input->bounds[0],input->bounds[1],input->bounds[2]}, {input->bounds[3],input->bounds[4],input->bounds[5]}};
  if (!World3D::Scene::ValidateMeshDescriptor(mesh)) return Error(ErrorCategory::InvalidData,"invalid mesh streams");
  return mesh;
}

template <typename Call>
int MeshCall(W3DBridgeHandle handle, uint64_t generation, uint32_t *category, W3DBridgeError *error, Call call) {
  if (category == nullptr || !ValidErrorBuffer(error)) return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  *category = 0; ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle,instance,error)) { *category = 5; return W3D_CANDIDATE_BRIDGE_FAILED; }
    if (generation == 0 || generation != instance->generation) { *category = 5; return Fail(error,"stale mesh surface generation"); }
    auto *storage = instance->compositor.MeshStorage();
    if (storage == nullptr) { *category = 6; return Fail(error,"mesh compositor is not Ready"); }
    instance->submissions_started = true;
    const Status result = call(*storage, *instance);
    if (!result) { *category = static_cast<uint32_t>(result.GetError().Category())+1u; return Fail(error,result.GetError().Message()); }
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &e) { *category = 6; return Fail(error,e.what()); }
}

int CreateMesh(W3DBridgeHandle handle, const W3DBridgeMeshDescriptor *input, uint64_t *token, uint32_t *category, W3DBridgeError *error) {
  return MeshCall(handle,input == nullptr ? 0 : input->generation,category,error,[&](World3D::Backend::IMeshStorage &storage, CandidateBridge &bridge) -> Status {
    if (token == nullptr || *token != 0) return World3D::Backend::Failure(ErrorCategory::InvalidData,"mesh output token must be zero");
    if (bridge.visual && !bridge.visual->CanRetainMesh(0,input->vertices,input->index_count)) {
      uint64_t retained = 0;
      for (const auto &[key, mesh] : bridge.visual->meshes) if (mesh) retained += mesh->positions.size()*80 + mesh->indices.size()*4;
      return World3D::Backend::Failure(ErrorCategory::Unsupported,"visual mesh capture bound exceeded: vertices="+std::to_string(input->vertices)+" indices="+std::to_string(input->index_count)+" retained="+std::to_string(retained)+" meshes="+std::to_string(bridge.visual->meshes.size()));
    }
    const auto mesh = CopyMeshDescriptor(input); if (!mesh) return mesh.GetError();
    const auto result = storage.CreateNativeMesh(mesh.Value(),input->dynamic != 0); if (!result) return result.GetError();
    *token = result.Value(); bridge.visual_changed = true;
    if (bridge.visual) bridge.visual->meshes[*token] = std::make_shared<World3D::Scene::MeshDescriptor>(mesh.Value());
    return Status::Ok();
  });
}
int UpdateMesh(W3DBridgeHandle handle, uint64_t token, const W3DBridgeMeshDescriptor *input, uint32_t *category, W3DBridgeError *error) {
  return MeshCall(handle,input == nullptr ? 0 : input->generation,category,error,[&](World3D::Backend::IMeshStorage &storage, CandidateBridge &bridge) -> Status {
    if (bridge.visual && !bridge.visual->CanRetainMesh(token,input->vertices,input->index_count)) return World3D::Backend::Failure(ErrorCategory::Unsupported,"visual mesh replacement capture bound exceeded");
    const auto mesh = CopyMeshDescriptor(input); if (!mesh) return mesh.GetError();
    const auto status = storage.UpdateNativeMesh(token,mesh.Value());
    if (status) { bridge.visual_changed = true; if (bridge.visual) bridge.visual->meshes[token] = std::make_shared<World3D::Scene::MeshDescriptor>(mesh.Value()); }
    return status;
  });
}
int DestroyMesh(W3DBridgeHandle handle, uint64_t generation, uint64_t token, uint32_t *category, W3DBridgeError *error) {
  return MeshCall(handle,generation,category,error,[&](World3D::Backend::IMeshStorage &storage, CandidateBridge &bridge) { const auto status = storage.DestroyNativeMesh(token); if (status) { bridge.visual_changed = true; if (bridge.visual) bridge.visual->meshes.erase(token); } return status; });
}
int MeshInfo(W3DBridgeHandle handle, uint64_t generation, uint64_t token, W3DBridgeMeshInfo *out, uint32_t *category, W3DBridgeError *error) {
  return MeshCall(handle,generation,category,error,[&](World3D::Backend::IMeshStorage &storage, CandidateBridge &) -> Status {
    if (out == nullptr || out->size != sizeof(*out) || out->version != 1u) return World3D::Backend::Failure(ErrorCategory::InvalidData,"mesh info ABI rejected");
    const auto info = storage.NativeMeshInfo(token); if (!info) return info.GetError(); const auto &i = info.Value();
    *out = {sizeof(*out),1u,i.vertices,i.indices,i.vertex_stride,i.index_width == World3D::Scene::IndexWidth::Bits16 ? 16u : 32u,i.dynamic ? 1u : 0u,0u,
      {i.bounds.min.x,i.bounds.min.y,i.bounds.min.z,i.bounds.max.x,i.bounds.max.y,i.bounds.max.z}};
    return Status::Ok();
  });
}

const W3DBridgeMeshApiV1 mesh_api{sizeof(W3DBridgeMeshApiV1),1u,CreateMesh,UpdateMesh,DestroyMesh,MeshInfo};

template <typename Call>
int TextureCall(W3DBridgeHandle handle, uint64_t generation, uint32_t *category, W3DBridgeError *error, Call call) {
  if (category == nullptr || !ValidErrorBuffer(error)) return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  *category = 0; ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle,instance,error)) { *category = 5; return W3D_CANDIDATE_BRIDGE_FAILED; }
    if (generation == 0 || generation != instance->generation) { *category = 5; return Fail(error,"stale texture surface generation"); }
    if (!World3DIsMainThread()) { *category = 6; return Fail(error,"texture storage requires its main-thread owner"); }
    auto *storage = instance->compositor.TextureStorage();
    if (storage == nullptr) { *category = 6; return Fail(error,"texture compositor is not Ready"); }
    const Status result = call(*storage,*instance);
    if (!result) { *category = static_cast<uint32_t>(result.GetError().Category())+1u; return Fail(error,result.GetError().Message()); }
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &e) { *category = 6; return Fail(error,e.what()); }
}
int CreateTexture(W3DBridgeHandle handle, const W3DBridgeTextureDescriptor *input, uint32_t dynamic, uint64_t *token, uint32_t *category, W3DBridgeError *error) {
  return TextureCall(handle,input ? input->generation : 0,category,error,[&](World3DOgreTextureResources &storage,CandidateBridge &bridge) -> Status {
    if (dynamic > 1 || !token || *token != 0) return World3D::Backend::Failure(ErrorCategory::InvalidData,"invalid texture create output or dynamic flag");
    const auto descriptor = World3DCopyTextureFromWire(*input,bridge.generation); if (!descriptor) return descriptor.GetError();
    if(bridge.visual && !bridge.visual->CanRetainTexture(0,descriptor.Value().format==World3D::Scene::TextureFormat::BC3_sRGB?0:descriptor.Value().bytes.size()))return World3D::Backend::Failure(ErrorCategory::Unsupported,"visual texture upload shadow bound exceeded");
    const auto &d=descriptor.Value();
    auto captured=!bridge.visual?nullptr:std::make_shared<const World3D::Scene::TextureDescriptor>(d.format==World3D::Scene::TextureFormat::BC3_sRGB?World3D::Scene::TextureDescriptor{d.width,d.height,d.format,{},d.steps}:d);
    const auto created = storage.CreateNativeTexture(descriptor.Value(),dynamic != 0); if (!created) return created.GetError();
    *token = created.Value(); bridge.visual_changed = true; bridge.submissions_started = true;
    if(bridge.visual)bridge.visual->textures[*token]=std::move(captured);
    return Status::Ok();
  });
}
int UpdateTexture(W3DBridgeHandle handle, uint64_t token, const W3DBridgeTextureDescriptor *input, uint32_t *category, W3DBridgeError *error) {
  return TextureCall(handle,input ? input->generation : 0,category,error,[&](World3DOgreTextureResources &storage,CandidateBridge &bridge) -> Status {
    const auto descriptor = World3DCopyTextureFromWire(*input,bridge.generation); if (!descriptor) return descriptor.GetError();
    if(bridge.visual && !bridge.visual->CanRetainTexture(token,descriptor.Value().bytes.size()))return World3D::Backend::Failure(ErrorCategory::Unsupported,"visual texture upload shadow bound exceeded");
    auto captured=bridge.visual?std::make_shared<const World3D::Scene::TextureDescriptor>(descriptor.Value()):nullptr;
    const auto status = storage.UpdateNativeTexture(token,descriptor.Value());
    if (status) { bridge.visual_changed = true; bridge.submissions_started = true;if(bridge.visual)bridge.visual->textures[token]=std::move(captured); }
    return status;
  });
}
int DestroyTexture(W3DBridgeHandle handle, uint64_t generation, uint64_t token, uint32_t *category, W3DBridgeError *error) {
  return TextureCall(handle,generation,category,error,[&](World3DOgreTextureResources &storage,CandidateBridge &bridge) {
    const auto status = storage.DestroyNativeTexture(token);
    if (status) { bridge.visual_changed = true; bridge.submissions_started = true;if(bridge.visual)bridge.visual->textures.erase(token); }
    return status;
  });
}
int TextureCount(W3DBridgeHandle handle, uint64_t generation, uint64_t *count, uint32_t *category, W3DBridgeError *error) {
  return TextureCall(handle,generation,category,error,[&](World3DOgreTextureResources &storage,CandidateBridge &) -> Status {
    if (!count) return World3D::Backend::Failure(ErrorCategory::InvalidData,"texture count output is null");
    *count = storage.LiveCount(); return Status::Ok();
  });
}
const W3DBridgeTextureApiV1 texture_api{sizeof(W3DBridgeTextureApiV1),1u,CreateTexture,UpdateTexture,DestroyTexture,TextureCount};

int PublishIndexedCoverage(W3DBridgeHandle handle,const W3DBridgeIndexedCoverageDescriptor *input,uint32_t *category,W3DBridgeError *error) {
  return TextureCall(handle,input?input->generation:0,category,error,[&](World3DOgreTextureResources &storage,CandidateBridge &bridge) -> Status {
    if(!input)return World3D::Backend::Failure(ErrorCategory::InvalidData,"indexed coverage input missing");
    const auto value=World3DCopyIndexedCoverageFromWire(*input,bridge.generation);if(!value)return value.GetError();
    const auto binding=bridge.indexed_materials.find(value.Value().material);
    if(binding==bridge.indexed_materials.end() || !storage.FindNativeTexture(binding->second.index_token) || !storage.FindNativeTexture(binding->second.palette_token))return World3D::Backend::Failure(ErrorCategory::InvalidData,"indexed coverage material pair is stale");
    if(bridge.visual) {
      const auto &v=value.Value();const auto published=bridge.visual->PublishIndexedCoverage(v.material,v.source_epoch,v.palette_revision,v.remap_revision);if(!published)return published;
    }
    bridge.visual_changed=true;return Status::Ok();
  });
}
const W3DBridgeIndexedCoverageApiV1 indexed_coverage_api{sizeof(W3DBridgeIndexedCoverageApiV1),1u,PublishIndexedCoverage};

template <typename Call>
int MaterialCall(W3DBridgeHandle handle, uint64_t generation, uint32_t *category, W3DBridgeError *error, Call call) {
  if (category == nullptr || !ValidErrorBuffer(error)) return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  *category = 0; ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle,instance,error)) { *category = 5; return W3D_CANDIDATE_BRIDGE_FAILED; }
    if (generation == 0 || generation != instance->generation) { *category = 5; return Fail(error,"stale material surface generation"); }
    auto *storage = instance->compositor.MaterialStorage();
    if (storage == nullptr) { *category = 6; return Fail(error,"material compositor is not Ready"); }
    instance->submissions_started = true;
    const Status result = call(*storage, *instance);
    if (!result) { *category = static_cast<uint32_t>(result.GetError().Category())+1u; return Fail(error,result.GetError().Message()); }
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &e) { *category = 6; return Fail(error,e.what()); }
}
int CreateMaterial(W3DBridgeHandle handle, const W3DBridgeMaterialDescriptor *input, uint64_t *token, uint32_t *category, W3DBridgeError *error) {
  return MaterialCall(handle,input == nullptr ? 0 : input->generation,category,error,[&](World3D::Backend::IMaterialStorage &storage, CandidateBridge &bridge) -> Status {
    if (bridge.visual && bridge.visual->materials.size()>=65535) return World3D::Backend::Failure(ErrorCategory::Unsupported,"visual material capture bound exceeded");
    if (token == nullptr || *token != 0 || input == nullptr || input->size != sizeof(*input) || input->version != 1 || input->mode > 3 || input->flags > 127 || input->reserved != 0) return World3D::Backend::Failure(ErrorCategory::InvalidData,"material ABI descriptor rejected");
    World3D::Scene::MaterialDescriptor d;
    d.mode = static_cast<World3D::Scene::MaterialMode>(input->mode);
    std::copy_n(input->base_colour,4,d.base_colour.begin());
    d.texture = World3D::Backend::TextureHandle::FromValue(input->texture);
    d.roughness = input->roughness; d.metalness = input->metalness; d.alpha_cutoff = input->alpha_cutoff;
    d.double_sided = (input->flags & 1) != 0; d.cast_shadows = (input->flags & 2) != 0; d.receive_shadows = (input->flags & 4) != 0; d.own_light = (input->flags & 8) != 0;
    d.sky_cloud = (input->flags & 16) != 0; d.cloud_shadow = (input->flags & 32) != 0; d.water_shine = (input->flags & 64) != 0;
    const auto created = storage.CreateNativeMaterial(d); if (!created) return created.GetError();
    *token = created.Value(); bridge.visual_changed = true; if (bridge.visual) bridge.visual->materials[*token] = d; return Status::Ok();
  });
}
int DestroyMaterial(W3DBridgeHandle handle, uint64_t generation, uint64_t token, uint32_t *category, W3DBridgeError *error) {
  return MaterialCall(handle,generation,category,error,[&](World3D::Backend::IMaterialStorage &storage, CandidateBridge &bridge) { const auto status = storage.DestroyNativeMaterial(token); if (status) { bridge.visual_changed = true;bridge.indexed_materials.erase(token);if (bridge.visual) {bridge.visual->materials.erase(token);bridge.visual->indexed_materials.erase(token);} } return status; });
}
const W3DBridgeMaterialApiV1 material_api{sizeof(W3DBridgeMaterialApiV1),1u,CreateMaterial,DestroyMaterial};

int CreateIndexedMaterial(W3DBridgeHandle handle, const W3DBridgeIndexedMaterialDescriptor *input, uint64_t *token, uint32_t *category, W3DBridgeError *error) {
  return MaterialCall(handle,input ? input->material.generation : 0,category,error,[&](World3D::Backend::IMaterialStorage &storage, CandidateBridge &bridge) -> Status {
    if (!input || !token || *token) return World3D::Backend::Failure(ErrorCategory::InvalidData,"indexed material ABI input rejected");
    const auto value = World3DCopyIndexedMaterialFromWire(*input,bridge.generation); if (!value) return value.GetError();
    if (bridge.visual && bridge.visual->materials.size()>=65535) return World3D::Backend::Failure(ErrorCategory::Unsupported,"visual material capture bound exceeded");
    const auto &d = value.Value();
    const auto created = storage.CreateNativeIndexedMaterial(d.descriptor,d.index_token,d.palette_token); if (!created) return created.GetError();
    *token = created.Value();bridge.indexed_materials[*token]=d;bridge.visual_changed = true;
    if (bridge.visual) {bridge.visual->materials[*token] = d.descriptor;bridge.visual->indexed_materials[*token]={d.index_token,d.palette_token};}return Status::Ok();
  });
}
const W3DBridgeIndexedMaterialApiV1 indexed_material_api{sizeof(W3DBridgeIndexedMaterialApiV1),1u,CreateIndexedMaterial};

Result<World3D::Scene::InstanceBatch> CopyInstanceBatch(const W3DBridgeInstanceDescriptor *input) {
  using namespace World3D;
  using namespace World3D::Scene;
  if (!input || input->size != sizeof(*input) || input->version != 1 || input->layer > 6 || input->flags > 3 || input->lod > 255 || input->reserved || !input->count || !input->records || input->records % alignof(PackedInstance) || !input->mesh_handle || !input->material_handle) return Error(ErrorCategory::InvalidData,"instance wire descriptor rejected");
  if (input->count > 65536u-4096u) return Error(ErrorCategory::Unsupported,"instance draw-ID capacity exceeded");
  InstanceBatch batch;
  batch.key = {Backend::MeshHandle::FromValue(input->mesh_handle),Backend::MaterialHandle::FromValue(input->material_handle),static_cast<RenderLayer>(input->layer),(input->flags & 1) != 0,(input->flags & 2) != 0,static_cast<uint8_t>(input->lod)};
  const auto *records = reinterpret_cast<const PackedInstance *>(static_cast<uintptr_t>(input->records));
  batch.instances.assign(records,records+input->count);
  return batch;
}
template <typename Call>
int InstanceCall(W3DBridgeHandle handle,uint64_t generation,uint32_t *category,W3DBridgeError *error,Call call) {
  if (!category || !ValidErrorBuffer(error)) return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  *category = 0; ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle,instance,error)) { *category = 5; return W3D_CANDIDATE_BRIDGE_FAILED; }
    if (!generation || generation != instance->generation) { *category = 5; return Fail(error,"stale instance surface generation"); }
    auto *storage = instance->compositor.InstanceStorage();
    if (!storage) { *category = 6; return Fail(error,"instance compositor is not Ready"); }
    instance->submissions_started = true;
    const auto result = call(*storage, *instance);
    if (!result) { *category = static_cast<uint32_t>(result.GetError().Category())+1; return Fail(error,result.GetError().Message()); }
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &e) { *category = 6; return Fail(error,e.what()); }
}
int CreateInstances(W3DBridgeHandle handle,const W3DBridgeInstanceDescriptor *input,uint64_t *token,uint32_t *category,W3DBridgeError *error) {
  return InstanceCall(handle,input ? input->generation : 0,category,error,[&](World3D::Backend::IInstanceStorage &storage, CandidateBridge &bridge) -> Status {
    if (bridge.visual && !bridge.visual->CanRetainBatch(0,input->count)) return World3D::Backend::Failure(ErrorCategory::Unsupported,"visual instance capture bound exceeded");
    if (!token || *token) return World3D::Backend::Failure(ErrorCategory::InvalidData,"instance output token must be zero");
    const auto batch = CopyInstanceBatch(input); if (!batch) return batch.GetError();
    const auto created = storage.CreateNativeInstances(input->mesh,input->material,batch.Value()); if (!created) return created.GetError();
    *token = created.Value(); bridge.visual_changed = true;
    if (bridge.visual) bridge.visual->batches[*token] = {input->mesh,input->material,batch.Value()}; return Status::Ok();
  });
}
int UpdateInstances(W3DBridgeHandle handle,uint64_t token,const W3DBridgeInstanceDescriptor *input,uint32_t *category,W3DBridgeError *error) {
  return InstanceCall(handle,input ? input->generation : 0,category,error,[&](World3D::Backend::IInstanceStorage &storage, CandidateBridge &bridge) -> Status {
    if (bridge.visual && !bridge.visual->CanRetainBatch(token,input->count)) return World3D::Backend::Failure(ErrorCategory::Unsupported,"visual instance replacement capture bound exceeded");
    const auto batch = CopyInstanceBatch(input); if (!batch) return batch.GetError();
    const auto status = storage.UpdateNativeInstances(token,batch.Value());
    if (status) { bridge.visual_changed = true; if (bridge.visual) bridge.visual->batches.at(token).descriptor = batch.Value(); } return status;
  });
}
int DestroyInstances(W3DBridgeHandle handle,uint64_t generation,uint64_t token,uint32_t *category,W3DBridgeError *error) {
  return InstanceCall(handle,generation,category,error,[&](World3D::Backend::IInstanceStorage &storage, CandidateBridge &bridge) { const auto status = storage.DestroyNativeInstances(token); if (status) { bridge.visual_changed = true; if (bridge.visual) bridge.visual->batches.erase(token); } return status; });
}
const W3DBridgeInstanceApiV1 instance_api{sizeof(W3DBridgeInstanceApiV1),1u,CreateInstances,UpdateInstances,DestroyInstances};

Result<World3D::Backend::ObjectDescriptor> CopyObject(const W3DBridgeObjectDescriptor *input) {
  using namespace World3D;
  using namespace World3D::Backend;
  if (!input || input->size!=sizeof(*input) || input->version!=1 || input->category>8 || input->layer>6 || input->reserved) return Error(ErrorCategory::InvalidData,"object wire descriptor rejected");
  ObjectDescriptor object;
  object.mesh=MeshHandle::FromValue(input->mesh_handle); object.material=MaterialHandle::FromValue(input->material_handle);
  object.key={static_cast<RenderObjectCategory>(input->category),input->object_id,input->object_generation}; object.layer=static_cast<Scene::RenderLayer>(input->layer);
  object.transform={{input->translation[0],input->translation[1],input->translation[2]}, {input->rotation[0],input->rotation[1],input->rotation[2],input->rotation[3]}, {input->scale[0],input->scale[1],input->scale[2]}};
  return object;
}
template <typename Call>
int ObjectCall(W3DBridgeHandle handle,uint64_t generation,uint32_t *category,W3DBridgeError *error,Call call) {
  if (!category || !ValidErrorBuffer(error)) return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  *category = 0; ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex);
    CandidateBridge *instance = nullptr;
    if (!GetInstance(handle,instance,error)) { *category = 5; return W3D_CANDIDATE_BRIDGE_FAILED; }
    if (!generation || generation != instance->generation) { *category = 5; return Fail(error,"stale object surface generation"); }
    auto *storage = instance->compositor.ObjectStorage();
    if (!storage) { *category = 6; return Fail(error,"object compositor is not Ready"); }
    instance->submissions_started = true;
    const auto result = call(*storage, *instance);
    if (!result) { *category = static_cast<uint32_t>(result.GetError().Category())+1; return Fail(error,result.GetError().Message()); }
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &e) { *category = 6; return Fail(error,e.what()); }
}
int CreateObject(W3DBridgeHandle handle,const W3DBridgeObjectDescriptor *input,uint64_t *token,uint32_t *category,W3DBridgeError *error) {
  return ObjectCall(handle,input ? input->generation : 0,category,error,[&](World3D::Backend::IObjectStorage &storage, CandidateBridge &bridge) -> Status {
    if (bridge.visual && bridge.visual->objects.size()>=65535) return World3D::Backend::Failure(ErrorCategory::Unsupported,"visual object capture bound exceeded");
    if (!token || *token) return World3D::Backend::Failure(ErrorCategory::InvalidData,"object output token must be zero");
    const auto batch = CopyObject(input); if (!batch) return batch.GetError();
    const auto created = storage.CreateNativeObject(input->mesh,input->material,batch.Value()); if (!created) return created.GetError();
    *token = created.Value(); bridge.visual_changed = true;
    if (bridge.visual) bridge.visual->objects[*token] = {input->mesh,input->material,batch.Value()}; return Status::Ok();
  });
}
int UpdateObject(W3DBridgeHandle handle,uint64_t token,const W3DBridgeObjectDescriptor *input,uint32_t *category,W3DBridgeError *error) {
  return ObjectCall(handle,input ? input->generation : 0,category,error,[&](World3D::Backend::IObjectStorage &storage, CandidateBridge &bridge) -> Status {
    const auto batch = CopyObject(input); if (!batch) return batch.GetError();
    const auto status = storage.UpdateNativeObject(token,batch.Value());
    if (status) { bridge.visual_changed = true; if (bridge.visual) bridge.visual->objects.at(token).descriptor = batch.Value(); } return status;
  });
}
int DestroyObject(W3DBridgeHandle handle,uint64_t generation,uint64_t token,uint32_t *category,W3DBridgeError *error) {
  return ObjectCall(handle,generation,category,error,[&](World3D::Backend::IObjectStorage &storage, CandidateBridge &bridge) { const auto status = storage.DestroyNativeObject(token); if (status) { bridge.visual_changed = true; if (bridge.visual) bridge.visual->objects.erase(token); } return status; });
}
const W3DBridgeObjectApiV1 object_api{sizeof(W3DBridgeObjectApiV1),1u,CreateObject,UpdateObject,DestroyObject};

template <typename Call>
int FenceCall(W3DBridgeHandle handle,uint64_t generation,uint32_t *category,W3DBridgeError *error,Call call) {
  if (!category || !ValidErrorBuffer(error)) return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  *category=0; ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex); CandidateBridge *instance=nullptr;
    if (!GetInstance(handle,instance,error)) { *category=5; return W3D_CANDIDATE_BRIDGE_FAILED; }
    if (!generation || generation!=instance->generation) { *category=5; return Fail(error,"stale fence surface generation"); }
    auto *fence=instance->compositor.Fence(); if (!fence) { *category=6; return Fail(error,"fence compositor is not Ready"); }
    const auto status=call(*fence);
    if (!status) { *category=static_cast<uint32_t>(status.GetError().Category())+1; return Fail(error,status.GetError().Message()); }
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &e) { *category=6; return Fail(error,e.what()); }
}
int FenceProgress(W3DBridgeHandle handle,uint64_t generation,W3DBridgeFrameProgress *output,uint32_t *category,W3DBridgeError *error) {
  return FenceCall(handle,generation,category,error,[&](World3D::Backend::IFrameFence &fence) -> Status {
    if (!output || output->size!=sizeof(*output) || output->version!=1) return World3D::Backend::Failure(ErrorCategory::InvalidData,"invalid fence progress output");
    const auto progress=fence.Progress(); if (!progress) return progress.GetError();
    *output={sizeof(*output),1,progress.Value().submitted,progress.Value().completed}; return Status::Ok();
  });
}
int FenceWaitIdle(W3DBridgeHandle handle,uint64_t generation,uint32_t *category,W3DBridgeError *error) {
  return FenceCall(handle,generation,category,error,[](World3D::Backend::IFrameFence &fence) { return fence.WaitIdle(); });
}
const W3DBridgeFenceApiV1 fence_api{sizeof(W3DBridgeFenceApiV1),1,FenceProgress,FenceWaitIdle};

const W3DBridgeApiV1 bridge_api{
    sizeof(W3DBridgeApiV1),
    W3D_CANDIDATE_BRIDGE_ABI_VERSION,
    Create,
    Initialise,
    Present,
    SetActive,
  GetCounts,
  Shutdown,
  Destroy,
  GetFrameWitness,
  GetMetalDeviceWitness,
};

int EnableVisual(W3DBridgeHandle handle, uint64_t generation, W3DBridgeError *error) {
  if (!ValidErrorBuffer(error)) return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex); CandidateBridge *instance = nullptr;
    if (!GetInstance(handle, instance, error)) return W3D_CANDIDATE_BRIDGE_FAILED;
    if (!generation || generation != instance->generation ||
        instance->submissions_started || instance->present_sequence || instance->visual)
      return Fail(error, "visual capture must be enabled before native submissions/presentation");
    std::string message;
    if (!instance->compositor.EnableVisualCapture(generation, message)) return Fail(error, message);
    instance->visual = std::make_unique<World3DVisualScene>(); return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &e) { return Fail(error,e.what()); }
}
int CaptureVisual(W3DBridgeHandle handle, uint64_t generation, uint64_t present,
    W3DBridgeVisualOutput *output, W3DBridgeError *error) {
  if (!ValidErrorBuffer(error) || !output || output->size != sizeof(*output) || output->version != 1 ||
      !output->colour || !output->ids || !output->depth || !output->keys ||
      output->depth % alignof(float) || output->keys % alignof(W3DBridgeVisualKey)) return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
  ClearError(error);
  try {
    std::lock_guard<std::mutex> lock(bridge_mutex); CandidateBridge *instance = nullptr;
    if (!GetInstance(handle, instance, error)) return W3D_CANDIDATE_BRIDGE_FAILED;
    const auto size = instance->compositor.GetDrawableExtent();
    if (!World3DVisualCaptureAdmitted(instance->visual != nullptr, generation, instance->generation,
        present, size.width, size.height, instance->visual_changed) || present != instance->present_sequence ||
        output->pixel_capacity != uint64_t(size.width)*size.height || output->key_capacity != 65535)
      return Fail(error,"visual capture current frame/capacity rejected");
    std::string message;
    const auto primitives = instance->visual->Primitives(&message);
    if (!primitives) return Fail(error,message);
    uint64_t expanded = 0; for (const auto &primitive : *primitives) expanded += primitive.mesh->indices.size();
    std::fprintf(stderr,"W38-002 live_visual primitives=%zu expanded_vertices=%llu meshes=%zu batches=%zu\n",primitives->size(),static_cast<unsigned long long>(expanded),instance->visual->meshes.size(),instance->visual->batches.size());
    World3DVisualCapture captured;
    if (!instance->compositor.CaptureVisual(generation,*primitives,captured,message)) return Fail(error,message);
    const auto keys = captured.ids.table.Keys();
    if (keys.size() > output->key_capacity) return Fail(error,"visual key capacity exceeded");
    auto *wire = reinterpret_cast<W3DBridgeVisualKey *>(static_cast<uintptr_t>(output->keys));
    for (size_t i=0;i<keys.size();++i) wire[i] = {static_cast<uint32_t>(keys[i].object.category),
      keys[i].object.authoritative_id,keys[i].object.generation,static_cast<uint32_t>(keys[i].layer),0};
    std::memcpy(reinterpret_cast<void *>(static_cast<uintptr_t>(output->colour)),captured.colour.data(),captured.colour.size());
    std::memcpy(reinterpret_cast<void *>(static_cast<uintptr_t>(output->ids)),captured.ids.rgba.data(),captured.ids.rgba.size());
    std::memcpy(reinterpret_cast<void *>(static_cast<uintptr_t>(output->depth)),captured.depth.data(),captured.depth.size()*sizeof(float));
    output->extent={size.width,size.height}; output->key_count=static_cast<uint32_t>(keys.size());
    output->reverse_depth=captured.reverse_depth ? 1u : 0u; output->present_sequence=present;
    return W3D_CANDIDATE_BRIDGE_OK;
  } catch (const std::exception &e) { return Fail(error,e.what()); }
}
const W3DBridgeScreenshotApiV1 screenshot_api{sizeof(W3DBridgeScreenshotApiV1), 1u, ReadbackRGBA8};
const W3DBridgeCameraApiV1 camera_api{sizeof(W3DBridgeCameraApiV1), W3D_CANDIDATE_BRIDGE_CAMERA_ABI_VERSION, PresentCamera};
const W3DBridgeVoxelApiV1 voxel_api{sizeof(W3DBridgeVoxelApiV1), W3D_VOXEL_BRIDGE_ABI_VERSION, InitialiseVoxel, PresentVoxel};

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
const W3DBridgeW02014TestApiV1 w02_014_test_api{
    sizeof(W3DBridgeW02014TestApiV1), W3D_CANDIDATE_BRIDGE_TEST_ABI_VERSION,
    ArmW02014OneShotFault, GetW02014FailureWitness};
#endif

} // namespace

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeApiV1 *
World3DCandidateBridgeGetApiV1(uint32_t requested_version,
                               uint32_t minimum_size) {
  if (requested_version != W3D_CANDIDATE_BRIDGE_ABI_VERSION ||
      minimum_size > sizeof(bridge_api))
    return nullptr;
  return &bridge_api;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeScreenshotApiV1 *
World3DCandidateBridgeGetScreenshotApiV1(uint32_t version, uint32_t minimum_size) {
  return version == 1u && minimum_size <= sizeof(screenshot_api) ? &screenshot_api : nullptr;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeVoxelApiV1 *
World3DCandidateBridgeGetVoxelApiV1(uint32_t version, uint32_t minimum_size) {
  return version == W3D_VOXEL_BRIDGE_ABI_VERSION && minimum_size <= sizeof(voxel_api) ? &voxel_api : nullptr;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeSceneApiV1 *
World3DCandidateBridgeGetSceneApiV1(uint32_t version, uint32_t minimum_size) {
  static const W3DBridgeSceneApiV1 api{sizeof(W3DBridgeSceneApiV1), 1u,
      [](W3DBridgeHandle handle, uint64_t generation, uint32_t enabled, W3DBridgeError *error) -> int {
        if (!ValidErrorBuffer(error)) return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
        ClearError(error);
        try {
          std::lock_guard<std::mutex> lock(bridge_mutex);
          CandidateBridge *instance = nullptr;
          if (!GetInstance(handle, instance, error)) return W3D_CANDIDATE_BRIDGE_FAILED;
          if (enabled > 1 || !generation || generation != instance->generation) return Fail(error, "landscape mode/generation rejected");
          std::string message;
          return instance->compositor.SetLandscape(enabled != 0, message) ? W3D_CANDIDATE_BRIDGE_OK : Fail(error, message);
        } catch (const std::exception &e) { return Fail(error, e.what()); }
      },
      [](W3DBridgeHandle handle, uint64_t generation, uint32_t shadows, uint32_t mirror, float level, W3DBridgeError *error) -> int {
        if (!ValidErrorBuffer(error)) return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
        ClearError(error);
        try {
          std::lock_guard<std::mutex> lock(bridge_mutex);
          CandidateBridge *instance = nullptr;
          if (!GetInstance(handle, instance, error)) return W3D_CANDIDATE_BRIDGE_FAILED;
          if (shadows > 3 || mirror > 1 || !std::isfinite(level) || !generation || generation != instance->generation) return Fail(error, "light mode/generation rejected");
          std::string message;
          return instance->compositor.SetLight(shadows, mirror != 0, level, message) ? W3D_CANDIDATE_BRIDGE_OK : Fail(error, message);
        } catch (const std::exception &e) { return Fail(error, e.what()); }
      }};
  return version == 1 && minimum_size <= sizeof(api) ? &api : nullptr;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeVisualApiV1 *
World3DCandidateBridgeGetVisualApiV1(uint32_t version, uint32_t minimum_size) {
  static const W3DBridgeVisualApiV1 api{sizeof(W3DBridgeVisualApiV1),1u,EnableVisual,CaptureVisual};
  return version == 1 && minimum_size <= sizeof(api) ? &api : nullptr;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeResourceApiV1 *
World3DCandidateBridgeGetResourceApiV1(uint32_t version, uint32_t minimum_size) {
  static const W3DBridgeResourceApiV1 api{sizeof(W3DBridgeResourceApiV1),1u,
      [](W3DBridgeHandle handle, uint64_t generation, W3DBridgeResourceCounts *output, W3DBridgeError *error) -> int {
        if (!ValidErrorBuffer(error) || output == nullptr) return W3D_CANDIDATE_BRIDGE_INVALID_ARGUMENT;
        *output = {}; ClearError(error);
        try {
          std::lock_guard<std::mutex> lock(bridge_mutex);
          CandidateBridge *instance = nullptr;
          if (!GetInstance(handle, instance, error)) return W3D_CANDIDATE_BRIDGE_FAILED;
          if (generation == 0 || generation != instance->generation) return Fail(error,"resource generation rejected");
          const auto counts = instance->compositor.GetResourceCounts();
          if (!World3DResourceCountsAdmitted(counts,generation)) return Fail(error,"resource counts unavailable on this thread/surface");
          *output = {counts.generation,counts.meshes,counts.materials,counts.objects,counts.instance_batches};
          return W3D_CANDIDATE_BRIDGE_OK;
        } catch (const std::exception &e) { return Fail(error,e.what()); }
      }};
  return version == 1 && minimum_size <= sizeof(api) ? &api : nullptr;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeCameraApiV1 *
World3DCandidateBridgeGetCameraApiV1(uint32_t version, uint32_t minimum_size) {
  return version == W3D_CANDIDATE_BRIDGE_CAMERA_ABI_VERSION && minimum_size <= sizeof(camera_api) ? &camera_api : nullptr;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeMeshApiV1 *
World3DCandidateBridgeGetMeshApiV1(uint32_t version, uint32_t minimum_size) {
  return version == 1u && minimum_size <= sizeof(mesh_api) ? &mesh_api : nullptr;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeTextureApiV1 *
World3DCandidateBridgeGetTextureApiV1(uint32_t version, uint32_t minimum_size) {
  return version == 1u && minimum_size <= sizeof(texture_api) ? &texture_api : nullptr;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeMaterialApiV1 *
World3DCandidateBridgeGetMaterialApiV1(uint32_t version, uint32_t minimum_size) {
  return version == 1u && minimum_size <= sizeof(material_api) ? &material_api : nullptr;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeIndexedMaterialApiV1 *
World3DCandidateBridgeGetIndexedMaterialApiV1(uint32_t version, uint32_t minimum_size) {
  return version == 1u && minimum_size <= sizeof(indexed_material_api) ? &indexed_material_api : nullptr;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeIndexedCoverageApiV1 *
World3DCandidateBridgeGetIndexedCoverageApiV1(uint32_t version, uint32_t minimum_size) {
  return version==1u && minimum_size<=sizeof(indexed_coverage_api)?&indexed_coverage_api:nullptr;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeInstanceApiV1 *
World3DCandidateBridgeGetInstanceApiV1(uint32_t version, uint32_t minimum_size) {
  return version == 1u && minimum_size <= sizeof(instance_api) ? &instance_api : nullptr;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeObjectApiV1 *
World3DCandidateBridgeGetObjectApiV1(uint32_t version, uint32_t minimum_size) {
  return version==1u && minimum_size<=sizeof(object_api) ? &object_api : nullptr;
}

extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeFenceApiV1 *
World3DCandidateBridgeGetFenceApiV1(uint32_t version, uint32_t minimum_size) {
  return version==1 && minimum_size<=sizeof(fence_api) ? &fence_api : nullptr;
}

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
extern "C" W3D_CANDIDATE_BRIDGE_EXPORT const W3DBridgeW02014TestApiV1 *
World3DCandidateBridgeGetW02014TestApiV1(uint32_t requested_version,
                                          uint32_t minimum_size) {
  if (requested_version != W3D_CANDIDATE_BRIDGE_TEST_ABI_VERSION ||
      minimum_size > sizeof(w02_014_test_api))
    return nullptr;
  return &w02_014_test_api;
}
#endif
