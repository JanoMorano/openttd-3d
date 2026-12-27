/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_H
#define WORLD3D_FRONTEND_H

#include "world3d_runtime_owner.h"
#include "../../world3d/frontend/lifecycle.h"
#include "../../world3d/ui/input.h"
#include "world3d_menu.h"

inline bool World3DValidateVoxelResources(const World3DRuntimeFrameWitness &value, uint64_t generation, bool active)
{
	return generation != 0 && value.generation == generation && value.overlay_identity == 0 && value.upload_sequence == 0 &&
		value.root_identity != 0 && value.render_system_identity != 0 && value.workspace_identity != 0 &&
		value.readback_workspace_identity != 0 && value.native_window_identity != 0 && value.host_view_identity != 0 &&
		value.engine == 1 && value.render_system == 1 && value.workspace == 2 && value.renderer_children == 1 &&
		value.native_windows == 1 && value.active == uint32_t(active);
}

/** V2 has no overlay: its independent predicate must not relax Classic's. */
inline bool World3DValidateVoxelPresent(const World3DRuntimeFrameWitness &before,
	const World3DRuntimeFrameWitness &after, uint64_t generation)
{
	return World3DValidateVoxelResources(before, generation, true) && World3DValidateVoxelResources(after, generation, true) &&
		before.root_identity == after.root_identity && before.render_system_identity == after.render_system_identity &&
		before.workspace_identity == after.workspace_identity && before.readback_workspace_identity == after.readback_workspace_identity &&
		before.native_window_identity == after.native_window_identity && before.host_view_identity == after.host_view_identity &&
		before.render_sequence == before.present_sequence && after.render_sequence == after.present_sequence &&
		before.present_sequence != UINT64_MAX && after.present_sequence == before.present_sequence + 1;
}

/** Main-thread renderer borrowing the existing Cocoa host; no map or OS loop. */
class World3DFrontend final {
public:
	~World3DFrontend();
	bool Start(const char *executable, void *host, uint64_t generation, std::string &error);
	bool Present(std::string &error);
	bool Present(World3D::Frontend::SceneStamp frame, std::string &error);
	bool SurfaceChanged(std::string &error);
	bool SetSuspended(bool suspended, std::string &error);
	bool FocusChanged(bool focused, std::string &error);
	bool DeviceLost(std::string &error);
	bool PublishScene(uint64_t revision, uint64_t world_epoch, std::string &error);
	bool SetCamera(const World3DRuntimeCamera &camera, std::string &error);
	bool QueueUiScene(std::shared_ptr<const World3D::UI::UiScene>, std::string &error);
	bool RouteUiInput(const World3D::UI::UiInputEvent &, World3D::Frontend::SceneStamp,
		World3D::UI::UiInputResult &, std::string &error);
	bool Stop(std::string &error);
	bool StartMenu(const char *executable, std::string &error);
	bool SetMenuVisible(bool visible, std::string &error);
	World3DMenu *Menu() const { return this->menu.get(); }
	bool MenuVisible() const { return this->menu_visible; }
	uint32_t UiFocused() const { return this->input.Focused(); }
	uint32_t UiHovered() const { return this->input.Hovered(); }
	World3DRuntimeOwner &Resources() { return this->owner; }
	const World3D::Frontend::FrontendLifecycle &Lifecycle() const { return this->lifecycle; }

private:
	bool OpenSurface(std::string &error);
	bool RetireSurface(std::string &error);
	void *host = nullptr; // Borrowed; accessed only on the OS main thread.
	std::string executable;
	World3DRuntimeOwner owner;
	World3DRuntimeCamera camera{};
	World3D::Frontend::FrontendLifecycle lifecycle;
	World3D::UI::UiInputRouter input;
	std::shared_ptr<const World3D::UI::UiScene> pending_ui;
	bool started = false;
	std::unique_ptr<World3DMenu> menu;
	bool menu_visible = true;
};

#endif
