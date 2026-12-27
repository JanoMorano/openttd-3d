/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_SCENE_H
#define WORLD3D_UI_SCENE_H
#include "layout.h"
#include "../content/voxel_pack.h"
#include "../frontend/contracts.h"
#include "../backend/object_resources.h"
#include "../backend/frame_fence.h"
#include <span>
#include <string_view>
namespace World3D::UI {
enum class UiControlKind { Button, Panel, TextField, Slider, Decoration };
struct UiControl {
	uint32_t id;
	std::string model;
	UiLayout layout;
	bool enabled = true, focused = false, modal = false;
	UiControlKind kind = UiControlKind::Button;
	uint32_t modal_scope = 0;
};
struct UiMesh { std::string model; Scene::MeshDescriptor descriptor; };
struct UiElement {
	uint32_t id;
	size_t mesh_index;
	UiRect logical_bounds;
	Scene::RenderTransform transform;
	Bounds3 world_bounds; ///< Exact presented 3D bounds, not a stale nominal hit rectangle.
	std::map<std::string, Vec3> anchors;
	bool enabled, focused, modal;
	UiControlKind kind = UiControlKind::Button;
	uint32_t modal_scope = 0;
};
/** Publish/consume as const owned value. No live FontCache, map, Cocoa or engine pointer. */
struct UiScene {
	Frontend::SceneStamp stamp{};
	Frontend::CameraFrame camera;
	UiView view;
	std::vector<UiMesh> meshes;
	std::vector<UiElement> elements;
	bool world_hud = false; ///< Native fixed 3D UI camera/pass; never a GUI framebuffer.
};
/** World HUD metadata must use the acknowledged strategy camera, other pages their own UI camera. */
inline std::optional<UiView> CaptureSceneView(const UiScene &scene, const std::optional<UiView> &world)
{
	return scene.world_hud ? world : std::optional(scene.view);
}
Backend::Result<Content::VoxelPack> ReadUiVoxelPack(std::string_view bytes);
Backend::Result<UiScene> BuildUiScene(const Content::VoxelPack &, Backend::SurfaceExtent,
	Frontend::SceneStamp, std::span<const UiControl>);

/** Borrowed managers/fence outlive this owner. Never creates/shuts down a Root or backend. */
class UiSceneResources {
public:
	UiSceneResources(Backend::MeshResources &meshes, Backend::MaterialResources &materials,
		Backend::ObjectResources &objects, Backend::IFrameFence &fence) : meshes(meshes), materials(materials), objects(objects), fence(fence) {}
	~UiSceneResources();
	UiSceneResources(const UiSceneResources &) = delete;
	UiSceneResources &operator=(const UiSceneResources &) = delete;
	Backend::Status Replace(const UiScene &);
	Backend::Status Clear();
private:
	Backend::MeshResources &meshes;
	Backend::MaterialResources &materials;
	Backend::ObjectResources &objects;
	Backend::IFrameFence &fence;
	std::vector<Backend::MeshHandle> mesh_handles;
	std::vector<Backend::ObjectHandle> object_handles;
	Backend::MaterialHandle material;
};
}
#endif
