/* Isolated W02-011 C1 controller. It borrows one existing NSView and never owns
 * an application loop. */
#if defined(__APPLE__)
#import <Cocoa/Cocoa.h>
#import <QuartzCore/CAMetalLayer.h>
#import <Metal/Metal.h>
#endif

#include "world3d_ogre_compositor.h"
#include "world3d_platform.h"
#include "world3d_ogre_mesh_resources.h"
#include "world3d_ogre_material_resources.h"
#include "world3d_ogre_instance_resources.h"
#include "world3d_ogre_object_resources.h"
#include "world3d_ogre_frame_fence.h"
#include "world3d_ogre_semantic_pass.h"
#include "world3d_ogre_instanced_hlms.h"
#include "world3d_candidate_bridge_api.h"
#include "world3d_ogre_compositor_topology.h"
#include "world3d_gui_upload_cache.h"
#include "world3d_light_groups.h"

#include "../../world3d/backend/gui_composite.h"
#include "../../world3d/ui/camera.h"
#include "../../world3d/frontend/sun_light.h"

#include "Compositor/OgreCompositorManager2.h"
#include "Compositor/OgreCompositorNodeDef.h"
#include "Compositor/OgreCompositorNode.h"
#include "Compositor/Pass/OgreCompositorPass.h"
#include "OgreRenderPassDescriptor.h"
#include "Compositor/OgreCompositorWorkspace.h"
#include "Compositor/OgreCompositorWorkspaceListener.h"
#include "Compositor/OgreCompositorWorkspaceDef.h"
#include "Compositor/Pass/PassScene/OgreCompositorPassSceneDef.h"
#include "OgreAbiUtils.h"
#include "OgreArchiveManager.h"
#include "OgreCamera.h"
#include "OgreDataStream.h"
#include "OgreHlmsDiskCache.h"
#include "OgreHlmsManager.h"
#include "OgreHlmsPbs.h"
#include "OgreHlmsPbsDatablock.h"
#include "OgreHlmsSamplerblock.h"
#include "OgreHlmsUnlit.h"
#include "OgreHlmsUnlitDatablock.h"
#include "OgreImage2.h"
#include "OgreLight.h"
#include "OgreManualObject2.h"
#include "OgreRoot.h"
#include "OgreRenderQueue.h"
#include "OgreRenderSystem.h"
#include "Vao/OgreVaoManager.h"
#include "OgreSceneManager.h"
#include "OgreStagingTexture.h"
#include "OgreTextureBox.h"
#include "OgreTextureGpu.h"
#include "OgreTextureGpuManager.h"
#include "OgreWindow.h"
#if defined(__APPLE__)
#include "OgreMetalDevice.h"
#include "OgreMetalTextureGpu.h"
#else
#include "OgreD3D11Plugin.h"
#endif
#include "OgrePixelFormatGpuUtils.h"
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
#include "OgreMetalWindow.h"
#endif

#include <algorithm>
#include <array>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <vector>
#include <chrono>
#include <unordered_set>

namespace {
void RegisterHlms(Ogre::Root &root, const char *media) {
  Ogre::ArchiveManager &archives = Ogre::ArchiveManager::getSingleton();
  Ogre::String main_path;
  Ogre::StringVector libraries;
  Ogre::HlmsUnlit::getDefaultPaths(main_path, libraries);
  Ogre::Archive *unlit =
      archives.load(Ogre::String(media) + "/" + main_path, "FileSystem", true);
  Ogre::ArchiveVec unlit_libs;
  for (const Ogre::String &path : libraries)
    unlit_libs.push_back(
        archives.load(Ogre::String(media) + "/" + path, "FileSystem", true));
  root.getHlmsManager()->registerHlms(
      OGRE_NEW Ogre::HlmsUnlit(unlit, &unlit_libs));
  Ogre::HlmsPbs::getDefaultPaths(main_path, libraries);
  Ogre::Archive *pbs =
      archives.load(Ogre::String(media) + "/" + main_path, "FileSystem", true);
  Ogre::ArchiveVec pbs_libs;
  for (const Ogre::String &path : libraries)
    pbs_libs.push_back(
        archives.load(Ogre::String(media) + "/" + path, "FileSystem", true));
  root.getHlmsManager()->registerHlms(OGRE_NEW World3DOgreInstancedHlms(pbs, &pbs_libs));
}

void ApplyHlmsDiskCache(Ogre::Root &root, const char *path,
                        Ogre::HlmsTypes expected_type) {
  if (path == nullptr || *path == '\0') {
    throw std::runtime_error("HLMS cache path is empty");
  }
  const std::string basename = std::filesystem::path(path).filename().string();
  if (basename.empty()) {
    throw std::runtime_error("HLMS cache path has no basename");
  }
  Ogre::HlmsManager *const manager = root.getHlmsManager();
  if (manager == nullptr) {
    throw std::runtime_error("HLMS cache " + basename +
                             ": HLMS manager is unavailable");
  }
  std::ifstream *file = new std::ifstream(path, std::ios::binary);
  if (!file->is_open()) {
    delete file;
    throw std::runtime_error("HLMS cache " + basename + ": cannot open");
  }

  Ogre::DataStreamPtr stream(
      OGRE_NEW Ogre::FileStreamDataStream(Ogre::String(path), file, true));
  Ogre::Hlms *const hlms = manager->getHlms(expected_type);
  if (hlms == nullptr)
    throw std::runtime_error("HLMS cache " + basename +
                             ": target HLMS is unavailable");

  Ogre::HlmsDiskCache cache(manager);
  cache.loadFrom(stream);
  if (cache.mCache.type != static_cast<Ogre::uint8>(expected_type)) {
    throw std::runtime_error("HLMS cache " + basename + ": HLMS type mismatch");
  }
  if (cache.mCache.sourceCode.empty() || cache.mCache.pso.empty()) {
    throw std::runtime_error("HLMS cache " + basename +
                             ": source-code or PSO payload is empty");
  }
  cache.applyTo(hlms);
  if (cache.mTemplatesOutOfDate) {
    throw std::runtime_error(
        "HLMS cache " + basename +
        ": exact profile does not match current templates");
  }
}

bool ValidRect(const World3DOgreDirtyRect &rect,
               const World3DOgreExtent &extent) {
  return rect.left < rect.right && rect.top < rect.bottom &&
         rect.right <= extent.width && rect.bottom <= extent.height;
}

#if defined(__APPLE__)
bool IsOgreMetalView(NSView *view) {
  return [NSStringFromClass(view.class) isEqualToString:@"OgreMetalView"];
}

void CountOgreMetalViews(NSView *view, NSView *host,
                         uintptr_t host_window_identity,
                         World3DOgreRendererTopology &topology) {
  if (IsOgreMetalView(view)) {
    topology.ObserveRendererChild(
        view.superview == host,
        reinterpret_cast<uintptr_t>(view.window) == host_window_identity);
  }
  for (NSView *child in view.subviews)
    CountOgreMetalViews(child, host, host_window_identity, topology);
}
#endif

struct StagingLease {
  Ogre::TextureGpuManager *textures;
  Ogre::StagingTexture *staging;
  bool mapped = false;

  StagingLease(Ogre::TextureGpuManager *textures, Ogre::StagingTexture *staging)
      : textures(textures), staging(staging) {}
  ~StagingLease() {
    if (this->staging == nullptr)
      return;
    try {
      if (this->mapped)
        this->staging->stopMapRegion();
      this->textures->removeStagingTexture(this->staging);
    } catch (...) {
    }
  }

  Ogre::TextureBox Map(uint32_t width, uint32_t height,
                       Ogre::PixelFormatGpu format) {
    this->staging->startMapRegion();
    this->mapped = true;
    return this->staging->mapRegion(width, height, 1u, 1u, format);
  }

  void Upload(const Ogre::TextureBox &source, Ogre::TextureGpu *destination,
              const Ogre::TextureBox &destination_box) {
    this->staging->stopMapRegion();
    this->mapped = false;
    this->staging->upload(source, destination, 0u, nullptr, &destination_box,
                          true);
  }
};
} // namespace

struct World3DOgreCompositor::Impl {
  Ogre::AbiCookie abi_cookie = Ogre::generateAbiCookie();
#if !defined(__APPLE__)
  std::unique_ptr<Ogre::D3D11Plugin> plugin; // Linked in; outlives the root that borrows it.
#endif
  std::unique_ptr<Ogre::Root> root;
  std::unique_ptr<World3DOgreMeshResources> meshes;
  std::unique_ptr<World3DOgreTextureResources> texture_resources;
  std::unique_ptr<World3DOgreMaterialResources> materials;
  std::unique_ptr<World3DOgreInstanceResources> instances;
  std::unique_ptr<World3DOgreObjectResources> objects;
  std::unique_ptr<World3DOgreFrameFence> fence;
  Ogre::RenderSystem *renderer = nullptr;
  Ogre::Window *window = nullptr;
  Ogre::SceneManager *scene = nullptr;
  Ogre::Camera *camera = nullptr;
  Ogre::Camera *gui_camera = nullptr;
  Ogre::CompositorWorkspace *workspace = nullptr;
  Ogre::CompositorWorkspace *readback_workspace = nullptr;
  Ogre::TextureGpu *overlay = nullptr;
  World3DGuiUploadCache gui_upload_cache;
  uint64_t gui_upload_frames = 0;
  Ogre::TextureGpu *readback = nullptr;
  std::array<Ogre::TextureGpu *, 2> ui_depth{};
  Ogre::HlmsUnlitDatablock *overlay_material = nullptr;
  Ogre::HlmsPbsDatablock *world_material = nullptr;
  Ogre::ManualObject *overlay_rectangle = nullptr;
  Ogre::ManualObject *world_rectangle = nullptr;
  std::vector<Ogre::ManualObject *> diagnostic_world;
#if defined(__APPLE__)
  NSView *host = nil;
#else
  void *host = nullptr; ///< Borrowed child window, presented to directly.
#endif
  uintptr_t borrowed_host_window = 0;
  uint64_t generation = 0;
  World3DOgreExtent logical_extent{};
  World3DOgreExtent drawable_extent{};
  bool ready = false;
  bool active = false;
  bool voxel_frontend = false;
  Ogre::TextureGpu *visual_depth = nullptr;
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
  World3DOgreW02014FaultArm w02_014_arm{};
  bool w02_014_armed = false;
  World3DOgreW02014FailureWitness w02_014_failure{};
  bool has_w02_014_failure = false;
#endif

  /** A picture drawn before the world, for the shader of the world. */
  struct LightPass {
    Ogre::Camera *camera = nullptr;
    Ogre::TextureGpu *texture = nullptr;
    Ogre::CompositorWorkspace *workspace = nullptr;
  };
  LightPass sun, mirror;
  uint32_t shadows = 0;
  float mirror_level = 0;

  void DropLightPass(LightPass &pass) {
    if (pass.workspace != nullptr) this->root->getCompositorManager2()->removeWorkspace(pass.workspace);
    if (pass.texture != nullptr) this->renderer->getTextureGpuManager()->destroyTexture(pass.texture);
    if (pass.camera != nullptr) this->scene->destroyCamera(pass.camera);
    pass = {};
  }

  void MakeLightPass(LightPass &pass, const Ogre::String &name, uint32_t width, uint32_t height,
                     Ogre::PixelFormatGpu format, const Ogre::ColourValue &empty, uint32_t groups) {
    pass.camera = this->scene->createCamera(name);
    pass.texture = this->renderer->getTextureGpuManager()->createTexture(
        name, Ogre::GpuPageOutStrategy::Discard, Ogre::TextureFlags::RenderToTexture, Ogre::TextureTypes::Type2D);
    pass.texture->setResolution(width, height);
    pass.texture->setPixelFormat(format);
    pass.texture->_setDepthBufferDefaults(1u, true, Ogre::PFG_D32_FLOAT);
    pass.texture->scheduleTransitionTo(Ogre::GpuResidency::Resident);
    auto *compositor = this->root->getCompositorManager2();
    if (!compositor->hasWorkspaceDefinition(name)) {
      auto *node = compositor->addNodeDefinition(name + "-Node");
      node->addTextureSourceName("Picture", 0, Ogre::TextureDefinitionBase::TEXTURE_INPUT);
      node->setNumTargetPass(1);
      auto *target = node->addTargetPass("Picture");
      target->setNumPasses(1);
      auto *scene_pass = static_cast<Ogre::CompositorPassSceneDef *>(target->addPass(Ogre::PASS_SCENE));
      scene_pass->mIncludeOverlays = false;
      scene_pass->mFirstRQ = 0u;
      scene_pass->mLastRQ = 70u;
      scene_pass->mLoadActionColour[0] = Ogre::LoadAction::Clear;
      scene_pass->mLoadActionDepth = Ogre::LoadAction::Clear;
      scene_pass->mStoreActionDepth = Ogre::StoreAction::DontCare;
      scene_pass->mClearDepth = 1.0f;
      compositor->addWorkspaceDefinition(name)->connectExternal(0, node->getName(), 0);
    }
    auto *scene_pass = static_cast<Ogre::CompositorPassSceneDef *>(
        compositor->getNodeDefinitionNonConst(name + "-Node")->getTargetPass(0)->getCompositorPassesNonConst()[0]);
    scene_pass->mClearColour[0] = empty;
    scene_pass->setVisibilityMask(groups);
    pass.workspace = compositor->addWorkspace(this->scene, pass.texture, pass.camera, name, false, 0);
  }

  /** Aims both pictures for the camera of this frame. */
  void AimLight(const World3DOgreCamera &view, const Ogre::Matrix4 &world_to_view, float aspect) {
    World3DOgreInstancedHlms::Surroundings light;
    const World3D::Vec3 eye{view.position[0], view.position[1], view.position[2]};
    const auto area = this->sun.workspace ? World3D::Frontend::FitShadowArea(eye, {view.target[0], view.target[1], view.target[2]}, view.vertical_fov_degrees, aspect) : std::nullopt;
    if (this->sun.workspace) this->sun.workspace->setEnabled(this->active && area.has_value());
    if (area) {
      const Ogre::Vector3 to_sun(World3D::Frontend::TO_SUN.x, World3D::Frontend::TO_SUN.y, World3D::Frontend::TO_SUN.z);
      Ogre::Vector3 centre(area->centre.x, area->centre.y, area->centre.z);
      const Ogre::Vector3 right = Ogre::Vector3::UNIT_Y.crossProduct(to_sun).normalisedCopy(), up = to_sun.crossProduct(right);
      /* Whole texels only: the edges must stand still while the camera moves. */
      const float size = float(this->sun.texture->getWidth()), texel = 2 * area->half / size, reach = 1.5f * area->half + 40;
      const float across = centre.dotProduct(right), along = centre.dotProduct(up);
      centre += right * (std::floor(across / texel) * texel - across) + up * (std::floor(along / texel) * texel - along);
      auto *camera = this->sun.camera;
      camera->setProjectionType(Ogre::PT_ORTHOGRAPHIC);
      camera->setOrthoWindow(2 * area->half, 2 * area->half);
      camera->setNearClipDistance(0.1f);
      camera->setFarClipDistance(2 * reach);
      camera->setPosition(centre + to_sun * reach);
      camera->setOrientation(Ogre::Quaternion(right, up, to_sun));
      light.sun = camera;
      light.shadow = this->sun.texture;
      light.texel = texel;
      light.soft = this->shadows >= 3;
      const float scale = 0.5f / area->half;
      light.sun_rows = {right.x * scale, right.y * scale, right.z * scale, 0.5f - centre.dotProduct(right) * scale,
          -up.x * scale, -up.y * scale, -up.z * scale, 0.5f + centre.dotProduct(up) * scale,
          -to_sun.x / (2 * reach), -to_sun.y / (2 * reach), -to_sun.z / (2 * reach), 0.5f + centre.dotProduct(to_sun) / (2 * reach)};
    }
    const bool mirrored = this->mirror.workspace && view.position[1] > this->mirror_level + 0.05f && view.position[1] > view.target[1];
    if (this->mirror.workspace) this->mirror.workspace->setEnabled(this->active && mirrored);
    if (mirrored) {
      auto *camera = this->mirror.camera;
      camera->setProjectionType(Ogre::PT_PERSPECTIVE);
      camera->setFOVy(Ogre::Degree(view.vertical_fov_degrees));
      camera->setNearClipDistance(view.near_plane);
      camera->setFarClipDistance(view.far_plane);
      camera->setAspectRatio(aspect);
      camera->setPosition(view.position[0], 2 * this->mirror_level - view.position[1], view.position[2]);
      Ogre::Matrix4 flip = Ogre::Matrix4::IDENTITY;
      flip[1][1] = -1;
      flip[1][3] = 2 * this->mirror_level;
      camera->setCustomViewMatrix(true, world_to_view * flip);
      const Ogre::Matrix4 screen = camera->getProjectionMatrix() * world_to_view;
      for (size_t row = 0; row < 4; ++row) for (size_t column = 0; column < 4; ++column) light.screen[row * 4 + column] = float(screen[row][column]);
      light.mirror = camera;
      light.image = this->mirror.texture;
      light.level = this->mirror_level;
    }
    static_cast<World3DOgreInstancedHlms *>(this->root->getHlmsManager()->getHlms(Ogre::HLMS_PBS))->SetSurroundings(light);
  }

  bool Cleanup(bool require_exact_child) noexcept {
    bool exact = true;
    if (this->fence && !this->fence->WaitIdle()) exact = false;
    try {
      if (this->root &&
          (this->readback_workspace != nullptr || this->workspace != nullptr)) {
        Ogre::CompositorManager2 *compositor =
            this->root->getCompositorManager2();
        if (this->readback_workspace != nullptr) {
          compositor->removeWorkspace(this->readback_workspace);
          this->readback_workspace = nullptr;
        }
        if (this->workspace != nullptr) {
          compositor->removeWorkspace(this->workspace);
          this->workspace = nullptr;
        }
      }
    } catch (...) {
      exact = false;
    }
    this->readback_workspace = nullptr;
    this->workspace = nullptr;
    try {
      if (this->root && this->scene != nullptr) {
        this->DropLightPass(this->sun);
        this->DropLightPass(this->mirror);
      }
    } catch (...) {
      exact = false;
    }
    this->sun = this->mirror = {};
    this->shadows = 0;
    try {
      if (this->renderer != nullptr) {
        Ogre::TextureGpuManager *textures =
            this->renderer->getTextureGpuManager();
        if (this->readback != nullptr)
          textures->destroyTexture(this->readback);
        if (this->overlay != nullptr)
          textures->destroyTexture(this->overlay);
        for (auto *depth : this->ui_depth)
          if (depth != nullptr) textures->destroyTexture(depth);
      }
    } catch (...) {
      exact = false;
    }
    this->readback = nullptr;
    this->overlay = nullptr;
    this->ui_depth = {};
    this->gui_upload_cache = {};
    this->gui_upload_frames = 0;
    this->overlay_rectangle = nullptr;
    this->world_rectangle = nullptr;
    this->diagnostic_world.clear();
    this->overlay_material = nullptr;
    this->world_material = nullptr;
    this->instances.reset(); // Batch Items must disappear before their scene/materials.
    this->objects.reset();
    try {
      if (this->root && this->scene != nullptr)
        this->root->destroySceneManager(this->scene);
    } catch (...) {
      exact = false;
    }
    this->scene = nullptr;
    this->camera = nullptr;
    this->gui_camera = nullptr;
    this->meshes.reset(); // Scene references are gone; GPU owner still exists.
    this->materials.reset();
    this->texture_resources.reset(); // Material references are gone; Root is still live.
    this->fence.reset();
    try {
      if (this->root) {
        if (auto *hlms = dynamic_cast<World3DOgreInstancedHlms *>(
                this->root->getHlmsManager()->getHlms(Ogre::HLMS_PBS)))
          hlms->ReleaseStreams();
        this->root->shutdown();
      }
    } catch (...) {
      exact = false;
    }
    this->root.reset();
    this->renderer = nullptr;
    this->window = nullptr;
#if defined(__APPLE__)
    @autoreleasepool {
      NSView *ogre_child = nil;
      for (NSView *child in this->host.subviews)
        if ([NSStringFromClass(child.class) isEqualToString:@"OgreMetalView"]) {
          if (ogre_child != nil)
            exact = false;
          ogre_child = child;
        }
      if (ogre_child != nil)
        [ogre_child removeFromSuperview];
      else if (require_exact_child)
        exact = false;
      if (this->host != nil && this->host.subviews.count != 0)
        exact = false;
    }
    this->host = nil;
#else
    this->plugin.reset();
    this->host = nullptr;
#endif
    this->generation = 0;
    this->logical_extent = {};
    this->drawable_extent = {};
    this->ready = false;
    this->active = false;
    this->visual_depth = nullptr;
    return exact;
  }
};

World3DOgreCompositor::World3DOgreCompositor()
    : impl(std::make_unique<Impl>()) {}
World3DOgreCompositor::~World3DOgreCompositor() { this->impl->Cleanup(false); }

bool World3DOgreCompositor::Initialise(
    const World3DOgreCompositorConfig &config, std::string &error) {
  const bool has_pbs_cache = config.pbs_disk_cache_path != nullptr;
  const bool has_unlit_cache = config.unlit_disk_cache_path != nullptr;
  if (this->impl->ready || config.borrowed_host_view == 0 ||
      config.generation == 0 || config.logical.width == 0 ||
      config.logical.height == 0 || config.drawable.width == 0 ||
      config.drawable.height == 0 || config.metal_plugin_path == nullptr ||
      config.hlms_media_path == nullptr || has_pbs_cache != has_unlit_cache) {
    error = "invalid or duplicate compositor initialisation";
    return false;
  }
#if defined(__APPLE__)
  @autoreleasepool {
    this->impl->host = reinterpret_cast<NSView *>(config.borrowed_host_view);
    this->impl->borrowed_host_window = 0;
    if (this->impl->host.window == nil ||
        this->impl->host.subviews.count != 0) {
      error = "borrowed host must be attached and child-free";
      return false;
    }
    this->impl->borrowed_host_window =
        reinterpret_cast<uintptr_t>(this->impl->host.window);
    const World3DOgreExtent host_drawable{
        static_cast<uint32_t>(this->impl->host.bounds.size.width *
                              this->impl->host.window.backingScaleFactor),
        static_cast<uint32_t>(this->impl->host.bounds.size.height *
                              this->impl->host.window.backingScaleFactor)};
#else
  {
    this->impl->host = reinterpret_cast<void *>(config.borrowed_host_view);
    this->impl->borrowed_host_window = config.borrowed_host_view;
    World3DOgreExtent host_drawable{};
    World3DHostExtent(this->impl->host, host_drawable.width, host_drawable.height);
#endif
    if (host_drawable.width != config.drawable.width ||
        host_drawable.height != config.drawable.height) {
      error =
          "borrowed host drawable extent drifted before OGRE initialisation";
      return false;
    }
    try {
#if defined(__APPLE__)
      const Ogre::String log = Ogre::BLANKSTRING;
#else
      /* Shaders are compiled on the player's machine: their errors are only here. */
      Ogre::String log = World3DExecutablePath();
      log = log.substr(0, log.find_last_of('\\') + 1) + "OpenTTD-3D-graphics-log.txt";
#endif
      this->impl->root = std::make_unique<Ogre::Root>(
          &this->impl->abi_cookie, Ogre::BLANKSTRING, Ogre::BLANKSTRING, log);
#if defined(__APPLE__)
      this->impl->root->loadPlugin(config.metal_plugin_path, false, nullptr);
      this->impl->renderer =
          this->impl->root->getRenderSystemByName("Metal Rendering Subsystem");
      if (this->impl->renderer == nullptr)
        throw std::runtime_error("Metal OGRE render system unavailable");
#else
      this->impl->plugin = std::make_unique<Ogre::D3D11Plugin>();
      this->impl->root->installPlugin(this->impl->plugin.get(), nullptr);
      this->impl->renderer =
          this->impl->root->getRenderSystemByName("Direct3D11 Rendering Subsystem");
      if (this->impl->renderer == nullptr)
        throw std::runtime_error("Direct3D 11 OGRE render system unavailable");
#endif
      this->impl->renderer->setConfigOption("sRGB Gamma Conversion", "Yes");
      this->impl->root->setRenderSystem(this->impl->renderer);
      this->impl->root->initialise(false);
      Ogre::NameValuePairList params;
      params["externalWindowHandle"] =
          Ogre::StringConverter::toString(config.borrowed_host_view);
      params["gamma"] = "Yes";
      this->impl->window = this->impl->root->createRenderWindow(
          "W02-011 borrowed host", config.logical.width, config.logical.height,
          false, &params);
      if (this->impl->window->getWidth() == 0 ||
          this->impl->window->getHeight() == 0)
        throw std::runtime_error("zero-size OGRE drawable");
      if (this->impl->window->getTexture()->getWidth() !=
              config.drawable.width ||
          this->impl->window->getTexture()->getHeight() !=
              config.drawable.height)
        throw std::runtime_error(
            "OGRE drawable extent differs from borrowed host drawable extent");
#if defined(__APPLE__)
      if (this->impl->host.subviews.count != 1 ||
          ![NSStringFromClass(this->impl->host.subviews.firstObject.class)
              isEqualToString:@"OgreMetalView"])
        throw std::runtime_error(
            "OGRE did not create exactly one borrowed-host child");
      /* W05-007: what the renderer presents is opaque. The window server
       * otherwise blends the drawable's alpha over the classic view under the
       * host, and the transparent viewport region of the GUI overlay then shows
       * the classic image faintly through the 3D world. The composite pass
       * writes an opaque alpha for the same reason; this tells CoreAnimation not
       * to read it at all. */
      if (World3D::Backend::GUI_COMPOSITE_PASS.writes_opaque_alpha) {
        this->impl->host.subviews.firstObject.layer.opaque = YES;
      }
#endif
      Ogre::TextureGpuManager::BudgetEntryVec upload_reserve;
      upload_reserve.emplace_back(Ogre::PixelFormatGpuUtils::getFamily(Ogre::PFG_RGBA8_UNORM), 1024u, 2u);
      this->impl->renderer->getTextureGpuManager()->setWorkerThreadMinimumBudget(upload_reserve, 1024u);
      RegisterHlms(*this->impl->root, config.hlms_media_path);
      if (has_pbs_cache) {
        ApplyHlmsDiskCache(*this->impl->root, config.pbs_disk_cache_path,
                           Ogre::HLMS_PBS);
        ApplyHlmsDiskCache(*this->impl->root, config.unlit_disk_cache_path,
                           Ogre::HLMS_UNLIT);
      }
      this->impl->scene = this->impl->root->createSceneManager(
          Ogre::ST_GENERIC, 1u, "W02-011-C1-Scene");
      this->impl->scene->getRenderQueue()->setRenderQueueMode(250u, Ogre::RenderQueue::FAST);
      this->impl->camera = this->impl->scene->createCamera("W02-011-C1-Camera");
      this->impl->camera->setPosition(0, 0, 5);
      this->impl->camera->lookAt(0, 0, 0);
      this->impl->camera->setNearClipDistance(0.1f);
      this->impl->camera->setProjectionType(Ogre::PT_ORTHOGRAPHIC);
      this->impl->camera->setOrthoWindow(2.0f, 2.0f);
      if (config.voxel_frontend) {
        const auto ui = World3D::UI::BuildFixedUiCamera({config.logical.width, config.logical.height, config.drawable.width, config.drawable.height}, config.generation);
        if (!ui) throw std::runtime_error("fixed voxel UI camera rejected");
        this->impl->gui_camera = this->impl->scene->createCamera("W39-UI-Camera");
        const auto &v = ui->view;
        this->impl->gui_camera->setPosition(v.position.x, v.position.y, v.position.z);
        this->impl->gui_camera->lookAt(v.target.x, v.target.y, v.target.z);
        this->impl->gui_camera->setProjectionType(Ogre::PT_PERSPECTIVE);
        this->impl->gui_camera->setFOVy(Ogre::Degree(v.vertical_fov));
        this->impl->gui_camera->setNearClipDistance(v.near_plane);
        this->impl->gui_camera->setFarClipDistance(v.far_plane);
        this->impl->gui_camera->setAspectRatio(float(config.logical.width) / config.logical.height);
      }
      if (!config.voxel_frontend) {
      this->impl->gui_camera = this->impl->scene->createCamera("W06-GUI-Camera");
      this->impl->gui_camera->setPosition(0, 0, 5);
      this->impl->gui_camera->lookAt(0, 0, 0);
      this->impl->gui_camera->setNearClipDistance(0.1f);
      this->impl->gui_camera->setProjectionType(Ogre::PT_ORTHOGRAPHIC);
      this->impl->gui_camera->setOrthoWindow(2.0f, 2.0f);
      }
      Ogre::TextureGpuManager *textures =
          this->impl->renderer->getTextureGpuManager();
      if (!config.voxel_frontend) {
      this->impl->overlay = textures->createTexture(
          "global_W02-011-C1-Overlay", Ogre::GpuPageOutStrategy::Discard,
          Ogre::TextureFlags::ManualTexture, Ogre::TextureTypes::Type2D);
      this->impl->overlay->setResolution(config.drawable.width,
                                         config.drawable.height);
      this->impl->overlay->setPixelFormat(Ogre::PFG_RGBA8_UNORM_SRGB);
      this->impl->overlay->_transitionTo(Ogre::GpuResidency::Resident,
                                         static_cast<Ogre::uint8 *>(nullptr));
      this->impl->overlay->_setNextResidencyStatus(
          Ogre::GpuResidency::Resident);
      }
      this->impl->meshes = std::make_unique<World3DOgreMeshResources>(*this->impl->root);
      this->impl->texture_resources = std::make_unique<World3DOgreTextureResources>(*this->impl->root);
      this->impl->materials = std::make_unique<World3DOgreMaterialResources>(*this->impl->root,this->impl->texture_resources.get());
      this->impl->instances = std::make_unique<World3DOgreInstanceResources>(*this->impl->root,*this->impl->scene,
          *static_cast<World3DOgreInstancedHlms *>(this->impl->root->getHlmsManager()->getHlms(Ogre::HLMS_PBS)),*this->impl->meshes,*this->impl->materials);
      this->impl->objects = std::make_unique<World3DOgreObjectResources>(*this->impl->root,*this->impl->scene,*this->impl->meshes,*this->impl->materials);
      this->impl->fence = std::make_unique<World3DOgreFrameFence>(*this->impl->root);
      this->impl->readback = textures->createTexture(
          "W02-011-C1-Readback", Ogre::GpuPageOutStrategy::Discard,
          Ogre::TextureFlags::RenderToTexture, Ogre::TextureTypes::Type2D);
      this->impl->readback->setResolution(config.drawable.width,
                                          config.drawable.height);
      this->impl->readback->setPixelFormat(Ogre::PFG_RGBA8_UNORM_SRGB);
      this->impl->readback->_setDepthBufferDefaults(1u, true,
                                                    Ogre::PFG_D32_FLOAT);
      this->impl->readback->scheduleTransitionTo(Ogre::GpuResidency::Resident);
      auto *unlit = static_cast<Ogre::HlmsUnlit *>(
          this->impl->root->getHlmsManager()->getHlms(Ogre::HLMS_UNLIT));
      if (!config.voxel_frontend) {
      Ogre::HlmsMacroblock macro;
      macro.mDepthCheck = false;
      macro.mDepthWrite = false;
      Ogre::HlmsBlendblock blend;
      blend.mSourceBlendFactor = Ogre::SBF_ONE;
      blend.mDestBlendFactor = Ogre::SBF_ONE_MINUS_SOURCE_ALPHA;
      this->impl->overlay_material = static_cast<Ogre::HlmsUnlitDatablock *>(
          unlit->createDatablock("W02-011-C1-Overlay", "W02-011-C1-Overlay",
                                 macro, blend, Ogre::HlmsParamVec()));
      Ogre::HlmsSamplerblock nearest;
      nearest.mMinFilter = Ogre::FO_POINT;
      nearest.mMagFilter = Ogre::FO_POINT;
      nearest.mMipFilter = Ogre::FO_NONE;
      this->impl->overlay_material->setTexture(0u, this->impl->overlay,
                                               &nearest);
      auto *pbs = static_cast<Ogre::HlmsPbs *>(
          this->impl->root->getHlmsManager()->getHlms(Ogre::HLMS_PBS));
      this->impl->world_material =
          static_cast<Ogre::HlmsPbsDatablock *>(pbs->createDatablock(
              "W02-011-C1-World", "W02-011-C1-World", Ogre::HlmsMacroblock(),
              Ogre::HlmsBlendblock(), Ogre::HlmsParamVec()));
      this->impl->world_material->setDiffuse(
          Ogre::Vector3(0.06f, 0.38f, 0.78f));
      this->impl->world_material->setRoughness(0.5f);
      }
      Ogre::Light *light = this->impl->scene->createLight();
      light->setType(Ogre::Light::LT_DIRECTIONAL);
      this->impl->scene->getRootSceneNode(Ogre::SCENE_DYNAMIC)
          ->createChildSceneNode(Ogre::SCENE_DYNAMIC)
          ->attachObject(light);
      light->setDirection(Ogre::Vector3(-1.0f, -0.5f, -1.0f).normalisedCopy());
      light->setPowerScale(Ogre::Math::PI);
      auto add_quad = [&](const Ogre::String &name, float half_extent,
                          uint8_t queue) {
        Ogre::ManualObject *quad = this->impl->scene->createManualObject();
        quad->begin(name, Ogre::OT_TRIANGLE_LIST);
        quad->position(-half_extent, -half_extent, 0.0f);
        quad->normal(Ogre::Vector3::UNIT_Z);
        quad->textureCoord(0.0f, 1.0f);
        quad->position(half_extent, -half_extent, 0.0f);
        quad->normal(Ogre::Vector3::UNIT_Z);
        quad->textureCoord(1.0f, 1.0f);
        quad->position(half_extent, half_extent, 0.0f);
        quad->normal(Ogre::Vector3::UNIT_Z);
        quad->textureCoord(1.0f, 0.0f);
        quad->position(-half_extent, half_extent, 0.0f);
        quad->normal(Ogre::Vector3::UNIT_Z);
        quad->textureCoord(0.0f, 0.0f);
        quad->triangle(0u, 1u, 2u);
        quad->triangle(0u, 2u, 3u);
        quad->end();
        quad->setDatablock(0u, name);
        quad->setRenderQueueGroup(queue);
        this->impl->scene->getRootSceneNode(Ogre::SCENE_DYNAMIC)
            ->createChildSceneNode(Ogre::SCENE_DYNAMIC)
            ->attachObject(quad);
        return quad;
      };
      const char *probe_mode = std::getenv("OPENTTD_W05_020");
      const char *probe_output = std::getenv("OUTPUT");
      const bool strategy_fixture = probe_mode != nullptr && std::strcmp(probe_mode, "strategy-v1") == 0 &&
          probe_output != nullptr && std::filesystem::path(probe_output).is_absolute() &&
          !std::filesystem::path(probe_output).filename().empty();
      if (!config.voxel_frontend && strategy_fixture) {
        /* Only the approved gameplay-512 fixture, not production terrain. */
        const std::array<Ogre::ColourValue, 5> colours{{
            Ogre::ColourValue(0.24f, 0.48f, 0.16f, 1), Ogre::ColourValue(0.30f, 0.55f, 0.20f, 1),
            Ogre::ColourValue(0.06f, 0.38f, 0.78f, 1), Ogre::ColourValue(0.9f, 0.12f, 0.08f, 1),
            Ogre::ColourValue(0.95f, 0.75f, 0.08f, 1)}};
        std::array<Ogre::String, 5> names;
        for (size_t i = 0; i < names.size(); ++i) {
          names[i] = "W06-Synthetic-" + std::to_string(i);
          auto *material = static_cast<Ogre::HlmsUnlitDatablock *>(unlit->createDatablock(
              names[i], names[i], Ogre::HlmsMacroblock(), Ogre::HlmsBlendblock(), Ogre::HlmsParamVec()));
          material->setUseColour(true);
          material->setColour(colours[i]);
        }
        auto ground = [&](size_t material, float x, float z, float width, float depth, float y) {
          Ogre::ManualObject *quad = this->impl->scene->createManualObject();
          quad->begin(names[material], Ogre::OT_TRIANGLE_LIST);
          for (auto corner : std::array<Ogre::Vector3, 4>{{{x, y, z}, {x, y, z + depth},
              {x + width, y, z + depth}, {x + width, y, z}}}) {
            quad->position(corner); quad->normal(Ogre::Vector3::UNIT_Y); quad->textureCoord(0, 0);
          }
          quad->triangle(0u, 1u, 2u); quad->triangle(0u, 2u, 3u); quad->end();
          quad->setDatablock(0u, names[material]); quad->setRenderQueueGroup(10u);
          this->impl->scene->getRootSceneNode(Ogre::SCENE_DYNAMIC)
              ->createChildSceneNode(Ogre::SCENE_DYNAMIC)->attachObject(quad);
          this->impl->diagnostic_world.push_back(quad);
        };
        for (int z = 0; z < 512; z += 32)
          for (int x = 0; x < 512; x += 32) ground(((x + z) / 32) % 2, x, z, 32, 32, 0);
        ground(2, 256, 256, 24, 20, 0.02f);
        ground(3, 240, 248, 40, 0.8f, 0.04f); // +X east
        ground(4, 248, 240, 0.8f, 40, 0.06f); // +Z south
      } else if (!config.voxel_frontend) {
        this->impl->world_rectangle = add_quad("W02-011-C1-World", 0.64f, 10u);
        this->impl->diagnostic_world.push_back(this->impl->world_rectangle);
      }
      if (!config.voxel_frontend)
        this->impl->overlay_rectangle = add_quad("W02-011-C1-Overlay", 1.0f, 250u);
      Ogre::CompositorManager2 *compositor =
          this->impl->root->getCompositorManager2();
      Ogre::CompositorNodeDef *node =
          compositor->addNodeDefinition("W02-011-C1-Node");
      node->addTextureSourceName("WindowRT", 0,
                                 Ogre::TextureDefinitionBase::TEXTURE_INPUT);
      node->setNumTargetPass(1);
      Ogre::CompositorTargetDef *target = node->addTargetPass("WindowRT");
      target->setNumPasses(2);
      auto *world_pass = static_cast<Ogre::CompositorPassSceneDef *>(
          target->addPass(Ogre::PASS_SCENE));
      world_pass->mIncludeOverlays = false;
      world_pass->mFirstRQ = 0u;
      world_pass->mLastRQ = config.voxel_frontend ? 70u : 250u;
      world_pass->mViewportModifierMask = 1u;
      world_pass->mLoadActionColour[0] = Ogre::LoadAction::Clear;
      world_pass->mClearColour[0] =
          Ogre::ColourValue(0.03f, 0.07f, 0.14f, 1.0f);
      world_pass->mLoadActionDepth = Ogre::LoadAction::Clear;
      world_pass->mClearDepth = 1.0f;
      if (config.voxel_frontend) {
      auto *ui_pass = static_cast<Ogre::CompositorPassSceneDef *>(target->addPass(Ogre::PASS_SCENE));
      ui_pass->mIncludeOverlays = false;
      ui_pass->mFirstRQ = 70u; ui_pass->mLastRQ = 80u;
      ui_pass->mCameraName = "W39-UI-Camera";
      ui_pass->mViewportModifierMask = 0u;
      ui_pass->mLoadActionColour[0] = Ogre::LoadAction::Load;
      ui_pass->mLoadActionDepth = Ogre::LoadAction::Clear;
      ui_pass->mClearDepth = 1.0f;
      }
      if (!config.voxel_frontend) {
      auto *overlay_pass = static_cast<Ogre::CompositorPassSceneDef *>(
          target->addPass(Ogre::PASS_SCENE));
      overlay_pass->mIncludeOverlays = false;
      overlay_pass->mFirstRQ = 250u;
      overlay_pass->mLastRQ = 251u;
      overlay_pass->mCameraName = "W06-GUI-Camera";
      overlay_pass->mViewportModifierMask = 0u;
      overlay_pass->mLoadActionColour[0] = Ogre::LoadAction::Load;
      overlay_pass->mLoadActionDepth = Ogre::LoadAction::Load;
      }
      Ogre::CompositorWorkspaceDef *definition =
          compositor->addWorkspaceDefinition("W02-011-C1-Workspace");
      definition->connectExternal(0, node->getName(), 0);
      this->impl->workspace = compositor->addWorkspace(
          this->impl->scene, this->impl->window->getTexture(),
          this->impl->camera, definition->getName(), true);
      this->impl->readback_workspace = compositor->addWorkspace(
          this->impl->scene, this->impl->readback, this->impl->camera,
          definition->getName(), true);
      if (config.voxel_frontend) {
        size_t index = 0;
        for (auto *workspace : {this->impl->workspace, this->impl->readback_workspace}) for (auto *part : workspace->getNodeSequence()) {
          const auto &passes = part->_getPasses();
          if (passes.size() != 2) throw std::runtime_error("voxel world/UI pass closure changed");
          if (index >= this->impl->ui_depth.size()) throw std::runtime_error("voxel UI target closure changed");
          auto *render = passes[1]->getRenderPassDesc(); auto *colour = render->mColour[0].texture;
          // OGRE requires window-specific depth for a window, and ordinary RTT depth for readback.
          const uint32_t flags = Ogre::TextureFlags::RenderToTexture | (colour->isRenderWindowSpecific() ? Ogre::TextureFlags::RenderWindowSpecific : 0u);
          auto *depth = textures->createTexture("World3D-VoxelUi-Depth-"+std::to_string(index), Ogre::GpuPageOutStrategy::Discard, flags, Ogre::TextureTypes::Type2D);
          this->impl->ui_depth[index++] = depth;
          depth->setResolution(colour->getInternalWidth(), colour->getInternalHeight());
          depth->setSampleDescription(colour->getSampleDescription()); depth->setPixelFormat(Ogre::PFG_D32_FLOAT);
          depth->scheduleTransitionTo(Ogre::GpuResidency::Resident);
          if (!depth->supportsAsDepthBufferFor(colour)) throw std::runtime_error("voxel UI depth target mismatch");
          render->mDepth.texture = depth;
          render->mDepth.storeAction = Ogre::StoreAction::Store; render->entriesModified(Ogre::RenderPassDescriptor::Depth);
        }
      }
      if (config.fail_after_workspaces_for_test)
        throw std::runtime_error("requested post-workspace failure injection");
      this->impl->generation = config.generation;
      this->impl->logical_extent = config.logical;
      this->impl->drawable_extent = config.drawable;
      this->impl->ready = true;
      this->impl->voxel_frontend = config.voxel_frontend;
      if (!this->SetActive(false, error))
        throw std::runtime_error(error);
      return true;
    } catch (const std::exception &exception) {
      error = exception.what();
      this->impl->Cleanup(false);
    }
  }
  return false;
}

bool World3DOgreCompositor::UploadOverlay(const World3DOgreOverlay &input,
                                          std::string &error) {
  if (this->impl->voxel_frontend || !this->impl->ready || input.generation != this->impl->generation ||
      input.premultiplied_rgba8 == nullptr ||
      input.pitch_pixels < this->impl->drawable_extent.width ||
      !ValidRect(input.dirty, this->impl->drawable_extent)) {
    error = "invalid overlay upload or generation drift";
    return false;
  }
  try {
    Ogre::TextureGpuManager *textures =
        this->impl->renderer->getTextureGpuManager();
    if (input.pitch_pixels > 128u * 1024u * 1024u / this->impl->drawable_extent.height / 4u) {
      error = "overlay pitched input exceeds bounded GUI storage";
      return false;
    }
    if (this->impl->gui_upload_frames == 0 &&
        !this->impl->gui_upload_cache.Reset(this->impl->drawable_extent.width, this->impl->drawable_extent.height)) {
      error = "overlay shadow exceeds bounded GUI storage";
      return false;
    }
    const std::span<const uint8_t> pixels(input.premultiplied_rgba8,
        size_t(input.pitch_pixels) * this->impl->drawable_extent.height * 4u);
    const bool uploaded = this->impl->gui_upload_cache.Update(pixels, input.pitch_pixels,
        {int(input.dirty.left), int(input.dirty.top), int(input.dirty.right), int(input.dirty.bottom)}, [&](const auto &rect) {
      const uint32_t width = rect.right - rect.left, height = rect.bottom - rect.top;
      StagingLease staging(textures, textures->getStagingTexture(width, height, 1u, 1u, this->impl->overlay->getPixelFormat()));
      Ogre::TextureBox box = staging.Map(width, height, this->impl->overlay->getPixelFormat());
      for (uint32_t y = 0; y < height; ++y)
        std::memcpy(box.at(0, y, 0u), pixels.data() + ((size_t(rect.top) + y) * input.pitch_pixels + rect.left) * 4u, width * 4u);
      Ogre::TextureBox destination = box;
      destination.x = rect.left; destination.y = rect.top;
      staging.Upload(box, this->impl->overlay, destination);
      return true;
    });
    ++this->impl->gui_upload_frames;
    const auto metrics = this->impl->gui_upload_cache.Last();
    if (std::getenv("OPENTTD_W09_039_METRICS") != nullptr && (this->impl->gui_upload_frames <= 3 || metrics.bytes != 0))
      std::fprintf(stderr, "W09-039 GUI frame=%llu bytes=%llu regions=%u largest=%u shadow=%zu\n",
          static_cast<unsigned long long>(this->impl->gui_upload_frames), static_cast<unsigned long long>(metrics.bytes),
          metrics.regions, metrics.largest_region_bytes, this->impl->gui_upload_cache.StorageBytes());
    return uploaded;
  } catch (const std::exception &exception) {
    error = exception.what();
    return false;
  }
}

bool World3DOgreCompositor::RenderFrame(uint64_t generation,
                                        std::string &error) {
  if (!this->impl->ready || generation != this->impl->generation ||
      this->impl->window->getWidth() == 0 ||
      this->impl->window->getHeight() == 0) {
    error = "render rejected for stale generation or zero size";
    return false;
  }
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
  bool w02_014_render_entered = false;
  const bool w02_014_armed = this->impl->w02_014_armed;
  if (w02_014_armed) w02_014_render_entered = true;
#endif
  struct DrawFrameWitness final : Ogre::CompositorWorkspaceListener {
    Ogre::CompositorManager2 &manager;
    Ogre::CompositorWorkspace *workspace;
    Ogre::Window *window;
    bool entered = false;
    uint64_t drawable_bytes = 0;
    DrawFrameWitness(Ogre::CompositorManager2 &manager, Ogre::CompositorWorkspace *workspace, Ogre::Window *window)
        : manager(manager), workspace(workspace), window(window) {
      this->manager.addListener(this);
      if (workspace) workspace->addListener(this);
    }
    ~DrawFrameWitness() { if (workspace) workspace->removeListener(this); this->manager.removeListener(this); }
    void allWorkspacesBeginUpdate() override { this->entered = true; }
    void workspacePosUpdate(Ogre::CompositorWorkspace *) override {
#if defined(__APPLE__)
      auto *texture = dynamic_cast<Ogre::MetalTextureGpu *>(window->getTexture());
      if (texture) drawable_bytes = texture->getFinalTextureName().allocatedSize;
#endif
    }
  } witness(*this->impl->root->getCompositorManager2(), std::getenv("OPENTTD_W09_029") ? this->impl->workspace : nullptr, this->impl->window);
  auto *renderer = this->impl->renderer;
  const uint32_t frame_before = renderer->getVaoManager()->getFrameCount();
  bool rendered = false;
  try {
#if defined(__APPLE__)
    if (std::getenv("OPENTTD_W09_029") != nullptr) {
      Ogre::MetalDevice *device = nullptr;
      this->impl->window->getCustomAttribute("MetalDevice", &device);
      if (device && device->mCurrentCommandBuffer) {
        const double queued = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
        [device->mCurrentCommandBuffer addCompletedHandler:^(id<MTLCommandBuffer> buffer) {
          std::fprintf(stderr, "W09-046 {\"type\":\"gpu\",\"queued_seconds\":%.9f,\"start_seconds\":%.9f,\"end_seconds\":%.9f,\"status\":%ld}\n",
              queued, buffer.GPUStartTime, buffer.GPUEndTime, static_cast<long>(buffer.status));
        }];
      }
    }
#endif
    rendered = this->impl->root->renderOneFrame();
#if defined(__APPLE__)
    if (std::getenv("OPENTTD_W09_029") != nullptr && (frame_before < 3 || frame_before % 60 == 0)) {
      Ogre::VaoManager::MemoryStatsEntryVec entries;
      size_t capacity = 0, free = 0;
      bool includes_textures = false, complete = witness.drawable_bytes != 0;
      renderer->getVaoManager()->getMemoryStats(entries, capacity, free, nullptr, includes_textures);
      uint64_t textures_bytes = 0;
      std::unordered_set<const void *> seen;
      const auto observe = [&](Ogre::TextureGpu *resource) {
        if (!resource) return;
        auto *texture = dynamic_cast<Ogre::MetalTextureGpu *>(resource);
        if (!texture) { complete = false; return; }
        for (id<MTLTexture> native : {texture->getFinalTextureName(), texture->getMsaaFramebufferName()}) {
          if (!native) continue;
          while (native.parentTexture) native = native.parentTexture;
          if (seen.insert((__bridge const void *)native).second) textures_bytes += native.allocatedSize;
        }
      };
      auto *textures = renderer->getTextureGpuManager();
      const auto &reserve = textures->getBudget();
      const bool reserve_profile = reserve.size() == 1 && reserve[0].formatFamily == Ogre::PixelFormatGpuUtils::getFamily(Ogre::PFG_RGBA8_UNORM) && reserve[0].minResolution == 1024 && reserve[0].minNumSlices == 2;
      for (const auto &entry : textures->getEntries()) observe(entry.second.texture);
      observe(this->impl->window->getDepthBuffer());
      observe(this->impl->window->getStencilBuffer());
      size_t cpu = 0, gpu = 0, staging_a = 0, staging_b = 0;
      textures->getMemoryStats(cpu, gpu, staging_a, staging_b);
      auto *layer = static_cast<CAMetalLayer *>(this->impl->host.subviews.firstObject.layer);
      const uint64_t drawables = witness.drawable_bytes * layer.maximumDrawableCount;
      const uint64_t owned = capacity + (includes_textures ? 0 : textures_bytes) + staging_a + staging_b + drawables;
      const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
      std::fprintf(stderr, "W09-046 {\"type\":\"resources\",\"seconds\":%.9f,\"complete\":%s,\"reserve_profile\":%s,\"buffer_capacity\":%zu,\"native_textures\":%llu,\"staging\":%zu,\"drawable_capacity\":%llu,\"owned_bytes\":%llu,\"logical\":[%u,%u]}\n",
          seconds, complete ? "true" : "false", reserve_profile ? "true" : "false", capacity, static_cast<unsigned long long>(textures_bytes), staging_a + staging_b,
          static_cast<unsigned long long>(drawables), static_cast<unsigned long long>(owned), this->impl->logical_extent.width, this->impl->logical_extent.height);
    }
#endif
  } catch (const std::exception &exception) {
    error = exception.what();
    // A draw exception bypasses the SDK's update/end pair. Commit that witnessed
    // frame before teardown; never end a frame already updated by the SDK.
    if (witness.entered && renderer->getVaoManager()->getFrameCount() == frame_before) {
      renderer->endRenderPassDescriptor();
      renderer->_update();
      renderer->_endFrameOnce();
    }
    return false;
  }
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
  if (w02_014_armed) {
    this->impl->w02_014_armed = false;
    this->impl->has_w02_014_failure = false;
    auto *window = dynamic_cast<Ogre::MetalWindow *>(this->impl->window);
    Ogre::W02014MetalNextDrawableWitness native{};
    if (window == nullptr || !window->takeW02014MetalNextDrawableWitness(native)) {
      error = "W02-014 test fault native witness was unavailable";
      return false;
    }
    this->impl->w02_014_failure = {
        native.generation, native.present_sequence, native.token_digest,
        native.device_registry_id_before, native.device_registry_id_after,
        w02_014_render_entered ? 1u : 0u, native.next_drawable_call_delta,
        native.next_drawable_returned_nil, native.device_restored,
        native.frame_aborted, native.complete};
    this->impl->has_w02_014_failure = true;
    if (!rendered || native.generation != generation ||
        native.present_sequence != this->impl->w02_014_arm.expected_present_sequence ||
        native.token_digest != this->impl->w02_014_arm.token_digest ||
        native.complete != 1u || native.next_drawable_call_delta != 1u ||
        native.next_drawable_returned_nil != 1u || native.device_restored != 1u ||
        native.frame_aborted != 1u || native.device_registry_id_before == 0 ||
        native.device_registry_id_before != native.device_registry_id_after) {
      error = "W02-014 test fault native witness was incomplete";
      return false;
    }
    error = "W02-014-test-renderer-failure:metal-next-drawable-unavailable";
    return false;
  }
#endif
  if (!rendered) {
    error = "explicit OGRE frame failed";
    return false;
  }
  return true;
}

bool World3DOgreCompositor::PresentCamera(const World3DOgreOverlay &overlay,
                                          const World3DOgreCamera &camera, std::string &error) {
  if (this->impl->voxel_frontend || overlay.generation != camera.generation) {
    error = "Classic presentation is not available in the voxel frontend";
    return false;
  }
  return this->PresentView(camera, error);
}

bool World3DOgreCompositor::PresentVoxel(const World3DOgreCamera &camera, std::string &error) {
  if (!this->impl->voxel_frontend) {
    error = "voxel presentation requires the voxel frontend";
    return false;
  }
  return this->PresentView(camera, error);
}

bool World3DOgreCompositor::PresentView(const World3DOgreCamera &camera, std::string &error) {
  const W3DBridgeCamera value{sizeof(W3DBridgeCamera), W3D_CANDIDATE_BRIDGE_CAMERA_ABI_VERSION, camera.generation,
      {camera.position[0], camera.position[1], camera.position[2]}, {camera.target[0], camera.target[1], camera.target[2]},
      camera.vertical_fov_degrees, camera.near_plane, camera.far_plane,
      {camera.logical_viewport.left, camera.logical_viewport.top, camera.logical_viewport.right, camera.logical_viewport.bottom},
      {camera.drawable_viewport.left, camera.drawable_viewport.top, camera.drawable_viewport.right, camera.drawable_viewport.bottom}};
  if (!this->impl->ready || !this->impl->active ||
      !W3DBridgeValidateCamera(value, {this->impl->logical_extent.width, this->impl->logical_extent.height},
          {this->impl->drawable_extent.width, this->impl->drawable_extent.height}, this->impl->generation)) {
    error = "strategy camera snapshot rejected";
    return false;
  }
  this->impl->camera->setProjectionType(Ogre::PT_PERSPECTIVE);
  this->impl->camera->setPosition(camera.position[0], camera.position[1], camera.position[2]);
  this->impl->camera->lookAt(camera.target[0], camera.target[1], camera.target[2]);
  // Turned left to right like BuildCameraMatrices. World views always look down; the fixed interface view is level.
  if (camera.position[1] > camera.target[1]) {
    const auto view = Ogre::Math::makeViewMatrix(this->impl->camera->getPosition(), this->impl->camera->getOrientation());
    this->impl->camera->setCustomViewMatrix(true, Ogre::Matrix4::getScale(-1, 1, 1) * view);
    // OGRE draws faces of a reflected camera the right way round, but clips at its mirror: this plane has everything on its near side.
    Ogre::Plane everything;
    everything.normal = Ogre::Vector3::ZERO;
    everything.d = 1;
    this->impl->camera->enableReflection(everything);
  } else {
    this->impl->camera->setCustomViewMatrix(false);
    this->impl->camera->disableReflection();
  }
  this->impl->camera->setFOVy(Ogre::Degree(camera.vertical_fov_degrees));
  this->impl->camera->setNearClipDistance(camera.near_plane);
  this->impl->camera->setFarClipDistance(camera.far_plane);
  const auto &rect = camera.drawable_viewport;
  this->impl->camera->setAspectRatio(float(rect.right - rect.left) / (rect.bottom - rect.top));
  const Ogre::Vector4 viewport(float(rect.left) / this->impl->drawable_extent.width,
      float(rect.top) / this->impl->drawable_extent.height,
      float(rect.right - rect.left) / this->impl->drawable_extent.width,
      float(rect.bottom - rect.top) / this->impl->drawable_extent.height);
  const bool raised = camera.position[1] > camera.target[1];
  try {
    this->impl->AimLight(camera, raised ? this->impl->camera->getViewMatrix(true) : Ogre::Matrix4::IDENTITY, this->impl->camera->getAspectRatio());
  } catch (const std::exception &exception) {
    error = exception.what();
    return false;
  }
  this->impl->workspace->setViewportModifierMask(1u);
  this->impl->workspace->setViewportModifier(viewport);
  this->impl->readback_workspace->setViewportModifierMask(1u);
  this->impl->readback_workspace->setViewportModifier(viewport);
  return this->RenderFrame(camera.generation, error);
}

bool World3DOgreCompositor::SetActive(bool active, std::string &error) {
  if (!this->impl->ready || this->impl->workspace == nullptr ||
      this->impl->readback_workspace == nullptr) {
    error = "active state requires an initialised compositor";
    return false;
  }
#if defined(__APPLE__)
  NSView *child = nil;
  for (NSView *view in this->impl->host.subviews)
    if ([NSStringFromClass(view.class) isEqualToString:@"OgreMetalView"]) {
      if (child != nil) {
        error = "borrowed host has multiple renderer children";
        return false;
      }
      child = view;
    }
  if (child == nil) {
    error = "borrowed host renderer child is missing";
    return false;
  }
#endif
  if (!active) for (auto *pass : {&this->impl->sun, &this->impl->mirror}) if (pass->workspace) pass->workspace->setEnabled(false);
  this->impl->workspace->setEnabled(active);
  this->impl->readback_workspace->setEnabled(active);
#if defined(__APPLE__)
  child.hidden = !active;
#endif
  const bool transitioned =
      this->impl->workspace->getEnabled() == active &&
#if defined(__APPLE__)
      child.hidden == !active &&
#endif
      this->impl->readback_workspace->getEnabled() == active;
  if (transitioned)
    this->impl->active = active;
  return transitioned;
}

bool World3DOgreCompositor::SetLandscape(bool enabled, std::string &error) {
  if (!World3DIsMainThread() || !this->impl->ready || !this->impl->scene) {
    error = "landscape mode requires its live main-thread compositor";
    return false;
  }
  for (auto *object : this->impl->diagnostic_world) object->setVisible(!enabled);
  this->impl->scene->setAmbientLight(Ogre::ColourValue(enabled ? .25f : 0, enabled ? .25f : 0, enabled ? .25f : 0),
      Ogre::ColourValue(enabled ? .12f : 0, enabled ? .12f : 0, enabled ? .12f : 0), Ogre::Vector3::UNIT_Y);
  return true;
}

bool World3DOgreCompositor::SetLight(uint32_t shadows, bool mirror, float level, std::string &error) {
  auto &state = *this->impl;
  if (!World3DIsMainThread() || !state.ready || !state.scene || shadows > 3) {
    error = "light needs its live main-thread compositor";
    return false;
  }
  try {
    state.mirror_level = level;
    if (shadows == state.shadows && mirror == (state.mirror.workspace != nullptr)) return true;
    state.renderer->getVaoManager()->waitForSpecificFrameToFinish(state.renderer->getVaoManager()->getFrameCount());
    /* The shader must not keep a texture that goes away. */
    static_cast<World3DOgreInstancedHlms *>(state.root->getHlmsManager()->getHlms(Ogre::HLMS_PBS))->SetSurroundings({});
    if (shadows != state.shadows) {
      state.DropLightPass(state.sun);
      state.shadows = 0;
      const uint32_t size = shadows == 3 ? 4096u : 2048u;
      if (shadows) state.MakeLightPass(state.sun, "World3D-Sun", size, size, Ogre::PFG_R32_FLOAT, Ogre::ColourValue(1, 1, 1, 1), World3DShadowCasters(shadows));
      state.shadows = shadows;
    }
    if (mirror != (state.mirror.workspace != nullptr)) {
      state.DropLightPass(state.mirror);
      if (mirror) state.MakeLightPass(state.mirror, "World3D-Mirror", std::max(1u, state.drawable_extent.width / 2), std::max(1u, state.drawable_extent.height / 2),
          Ogre::PFG_RGBA8_UNORM_SRGB, Ogre::ColourValue(0, 0, 0, 0), W3D_GROUP_MIRRORED);
    }
    return true;
  } catch (const std::exception &exception) {
    error = exception.what();
    return false;
  }
}

bool World3DOgreCompositor::ReadbackRGBA8(uint64_t generation,
                                          std::vector<uint8_t> &pixels,
                                          World3DOgreExtent &extent,
                                          std::string &error) {
  if (!this->impl->ready || generation != this->impl->generation) {
    error = "readback rejected for stale generation";
    return false;
  }
  try {
    Ogre::Image2 image;
    image.convertFromTexture(this->impl->readback, 0u, 0u);
    const Ogre::TextureBox source = image.getData(0u);
    if (source.width != this->impl->readback->getWidth() ||
        source.height != this->impl->readback->getHeight() ||
        source.bytesPerPixel != 4u)
      throw std::runtime_error(
          "bounded GPU readback is not drawable-sized RGBA8");
    pixels.resize(size_t(source.width) * source.height * 4u);
    for (uint32_t y = 0; y < source.height; ++y)
      std::memcpy(pixels.data() + size_t(y) * source.width * 4u,
                  source.at(0u, y, 0u), size_t(source.width) * 4u);
    extent = {source.width, source.height};
    return true;
  } catch (const std::exception &exception) {
    error = exception.what();
    return false;
  }
}

bool World3DOgreCompositor::EnableVisualCapture(uint64_t generation, std::string &error) {
  if (!this->impl->ready || generation != this->impl->generation || this->impl->visual_depth) {
    error = "visual capture requires a fresh voxel surface"; return false;
  }
  try {
    for (auto *node : this->impl->readback_workspace->getNodeSequence()) for (auto *pass : node->_getPasses()) {
      auto *render = pass->getRenderPassDesc();
      if (render && render->mDepth.texture && !this->impl->visual_depth) {
        render->mDepth.storeAction = Ogre::StoreAction::Store;
        render->entriesModified(Ogre::RenderPassDescriptor::Depth);
        this->impl->visual_depth = render->mDepth.texture;
      }
    }
    if (!this->impl->visual_depth || this->impl->visual_depth->getPixelFormat() != Ogre::PFG_D32_FLOAT)
      throw std::runtime_error("actual visual D32 attachment unavailable");
    return true;
  } catch (const std::exception &e) { this->impl->visual_depth = nullptr; error = e.what(); return false; }
}

bool World3DOgreCompositor::CaptureVisual(uint64_t generation,
    std::span<const World3D::Scene::SemanticPrimitive> primitives, World3DVisualCapture &output, std::string &error) {
  auto &state = *this->impl;
  if (!state.active || !World3DVisualCaptureAdmitted(state.visual_depth != nullptr, generation, state.generation,
      1, state.drawable_extent.width, state.drawable_extent.height, false)) {
    error = "visual capture surface rejected"; return false;
  }
  try {
    World3DVisualCapture captured; World3DOgreExtent size{};
    captured.generation = generation; captured.reverse_depth = state.renderer->isReverseDepth();
    if (!this->ReadbackRGBA8(generation, captured.colour, size, error)) return false;
    Ogre::Image2 image; image.convertFromTexture(state.visual_depth, 0u, 0u); const auto box = image.getData(0u);
    if (box.width != size.width || box.height != size.height || box.bytesPerPixel != sizeof(float))
      throw std::runtime_error("visual depth extent/format rejected");
    captured.depth.resize(size_t(size.width) * size.height);
    for (size_t y = 0; y < size.height; ++y)
      std::memcpy(captured.depth.data() + y * size.width, box.at(0u, y, 0u), size.width * sizeof(float));
    for (float value : captured.depth) if (!std::isfinite(value) || value < 0 || value > 1)
      throw std::runtime_error("visual GPU depth is nonfinite or outside device range");
    std::vector<float> ui_depth;
    if (state.ui_depth[1]) {
      Ogre::Image2 ui_image; ui_image.convertFromTexture(state.ui_depth[1], 0u, 0u); const auto ui_box = ui_image.getData(0u);
      if (ui_box.width != size.width || ui_box.height != size.height || ui_box.bytesPerPixel != sizeof(float))
        throw std::runtime_error("visual UI depth extent/format rejected");
      ui_depth.resize(captured.depth.size());
      for (size_t y = 0; y < size.height; ++y)
        std::memcpy(ui_depth.data() + y * size.width, ui_box.at(0u, y, 0u), size.width * sizeof(float));
      for (float value : ui_depth) if (!std::isfinite(value) || value < 0 || value > 1)
        throw std::runtime_error("visual UI GPU depth is nonfinite or outside device range");
    }
    for (auto *pass : {&state.sun, &state.mirror}) if (pass->workspace) pass->workspace->setEnabled(false); // The next frame aims them again.
    World3DOgreSemanticPass semantic(*state.root, *state.scene, *state.camera, *state.workspace, *state.meshes, state.readback_workspace);
    auto ids = semantic.Render(primitives, size.width, size.height, 200000);
    if (!ids) throw std::runtime_error(ids.GetError().Message());
    captured.ids = std::move(ids.Value());
    for (size_t i = 0; i < captured.depth.size(); ++i) {
      const auto *rgb = captured.ids.rgba.data() + i * 4;
      const auto key = captured.ids.table.Decode({rgb[0], rgb[1], rgb[2]});
      if (key && key->layer == World3D::Scene::RenderLayer::Selection) {
        if (ui_depth.empty()) throw std::runtime_error("visual UI depth attachment missing");
        captured.depth[i] = ui_depth[i];
      }
    }
    std::vector<uint8_t> restored;
    if (!this->ReadbackRGBA8(generation, restored, size, error) || restored != captured.colour)
      throw std::runtime_error("semantic capture changed the presented colour buffer");
    output = std::move(captured); return true;
  } catch (const std::exception &e) { error = e.what(); return false; }
}

bool World3DOgreCompositor::Shutdown(uint64_t generation, std::string &error) {
  if (!this->impl->ready || generation != this->impl->generation) {
    error = "shutdown rejected for stale generation";
    return false;
  }
  if (!this->impl->Cleanup(true)) {
    error =
        "ordered cleanup failed to restore the borrowed-host child snapshot";
    return false;
  }
  return true;
}

bool World3DOgreCompositor::IsReady() const { return this->impl->ready; }
World3D::Backend::IMeshStorage *World3DOgreCompositor::MeshStorage() { return this->impl->ready ? this->impl->meshes.get() : nullptr; }
World3D::Backend::IMaterialStorage *World3DOgreCompositor::MaterialStorage() { return this->impl->ready ? this->impl->materials.get() : nullptr; }
World3DOgreTextureResources *World3DOgreCompositor::TextureStorage() { return this->impl->ready ? this->impl->texture_resources.get() : nullptr; }
World3D::Backend::IInstanceStorage *World3DOgreCompositor::InstanceStorage() { return this->impl->ready ? this->impl->instances.get() : nullptr; }
World3D::Backend::IObjectStorage *World3DOgreCompositor::ObjectStorage() { return this->impl->ready ? this->impl->objects.get() : nullptr; }
World3D::Backend::IFrameFence *World3DOgreCompositor::Fence() { return this->impl->ready ? this->impl->fence.get() : nullptr; }
World3DOgreExtent World3DOgreCompositor::GetLogicalExtent() const {
  return this->impl->logical_extent;
}
World3DOgreExtent World3DOgreCompositor::GetDrawableExtent() const {
  return this->impl->drawable_extent;
}
World3DResourceCounts World3DOgreCompositor::GetResourceCounts() const {
  if (!World3DIsMainThread() || !this->impl->ready) return {};
  return {this->impl->generation, this->impl->meshes->LiveCount(),
          this->impl->materials->LiveCount(), this->impl->objects->LiveCount(),
          this->impl->instances->LiveCount()};
}
World3DOgreCompositorCounts World3DOgreCompositor::GetCounts() const {
  World3DOgreCompositorCounts counts{};
  if (!World3DIsMainThread()) return counts;
  counts.root = this->impl->root != nullptr;
  counts.render_system = this->impl->renderer != nullptr;
  counts.workspaces = (this->impl->workspace != nullptr) +
                      (this->impl->readback_workspace != nullptr);
  counts.active = this->impl->active;
#if defined(__APPLE__)
  @autoreleasepool {
    World3DOgreRendererTopology topology{};
    for (NSWindow *window in NSApp.windows) {
      topology.ObserveWindow(reinterpret_cast<uintptr_t>(window) ==
                             this->impl->borrowed_host_window);
      if (window.contentView != nil)
        CountOgreMetalViews(window.contentView, this->impl->host,
                            this->impl->borrowed_host_window, topology);
    }
    if (this->impl->host != nil) {
      NSWindow *host_window = this->impl->host.window;
      topology.ObserveHost(
          host_window != nil && reinterpret_cast<uintptr_t>(host_window) ==
                                    this->impl->borrowed_host_window,
          static_cast<uint32_t>(this->impl->host.subviews.count));
    }
    counts.renderer_children = topology.renderer_children;
    counts.native_windows = topology.NativeWindowCount();
  }
#else
  /* The engine presents to the borrowed child window itself: it is the one
   * renderer surface and it belongs to the one game window while it lives. */
  uint32_t width = 0, height = 0;
  World3DHostExtent(reinterpret_cast<void *>(this->impl->borrowed_host_window), width, height);
  counts.native_windows = width != 0;
  counts.renderer_children = this->impl->window != nullptr && width != 0;
#endif
  return counts;
}

World3DOgreCompositorFrameWitness
World3DOgreCompositor::GetFrameWitness() const {
  World3DOgreCompositorFrameWitness witness{};
  witness.generation = this->impl->generation;
  witness.root_identity = static_cast<uint64_t>(
      reinterpret_cast<uintptr_t>(this->impl->root.get()));
  witness.render_system_identity = static_cast<uint64_t>(
      reinterpret_cast<uintptr_t>(this->impl->renderer));
  witness.workspace_identity = static_cast<uint64_t>(
      reinterpret_cast<uintptr_t>(this->impl->workspace));
  witness.readback_workspace_identity = static_cast<uint64_t>(
      reinterpret_cast<uintptr_t>(this->impl->readback_workspace));
  witness.overlay_identity = static_cast<uint64_t>(
      reinterpret_cast<uintptr_t>(this->impl->overlay));
  witness.native_window_identity = static_cast<uint64_t>(
      reinterpret_cast<uintptr_t>(this->impl->window));
  witness.host_view_identity = static_cast<uint64_t>(
      reinterpret_cast<uintptr_t>(this->impl->host));
  witness.counts = this->GetCounts();
  return witness;
}

World3DOgreMetalDeviceWitness
World3DOgreCompositor::GetMetalDeviceWitness() const {
  World3DOgreMetalDeviceWitness witness{};
#if defined(__APPLE__)
  @autoreleasepool {
    if (this->impl->host == nil) return witness;
    NSView *metal_view = nil;
    for (NSView *view in this->impl->host.subviews) {
      if (![NSStringFromClass(view.class) isEqualToString:@"OgreMetalView"])
        continue;
      if (metal_view != nil) return World3DOgreMetalDeviceWitness{};
      metal_view = view;
    }
    if (metal_view == nil || ![metal_view.layer isKindOfClass:[CAMetalLayer class]]) return witness;
    id<MTLDevice> device = ((CAMetalLayer *)metal_view.layer).device;
    if (device == nil) return witness;
    witness.available = 1;
    witness.device_identity = device.registryID;
    witness.current_allocated_size = device.currentAllocatedSize;
  }
#else
  if (this->impl->renderer == nullptr || this->impl->window == nullptr) return witness;
  void *device = nullptr;
  this->impl->renderer->getCustomAttribute("D3DDEVICE", &device);
  if (device == nullptr) return witness;
  witness.available = 1;
  witness.device_identity = reinterpret_cast<uintptr_t>(device);
#endif
  return witness;
}

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
bool World3DOgreCompositor::ArmW02014OneShotFault(
    const World3DOgreW02014FaultArm &arm, std::string &error) {
  if (!this->impl->ready || this->impl->w02_014_armed || arm.generation == 0 ||
      arm.generation != this->impl->generation ||
      arm.expected_present_sequence == 0 || arm.token_digest == 0) {
    error = "W02-014 test fault arm rejected";
    return false;
  }
  auto *window = dynamic_cast<Ogre::MetalWindow *>(this->impl->window);
  if (window == nullptr ||
      !window->armW02014MetalNextDrawableFailure(
          {arm.generation, arm.expected_present_sequence, arm.token_digest})) {
    error = "W02-014 test fault could not arm the native Metal window";
    return false;
  }
  this->impl->w02_014_arm = arm;
  this->impl->w02_014_armed = true;
  this->impl->has_w02_014_failure = false;
  return true;
}

bool World3DOgreCompositor::TakeW02014FailureWitness(
    World3DOgreW02014FailureWitness &witness, std::string &error) {
  witness = {};
  if (!this->impl->has_w02_014_failure) {
    error = "W02-014 test fault failure witness is unavailable";
    return false;
  }
  witness = this->impl->w02_014_failure;
  this->impl->w02_014_failure = {};
  this->impl->has_w02_014_failure = false;
  return true;
}
#endif
