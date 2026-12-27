/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_MENU_PRESENTER_H
#define WORLD3D_UI_MENU_PRESENTER_H
#include "input.h"
#include "text_mesh.h"
namespace World3D::UI {
void ReflowMenuBevel(Scene::MeshDescriptor &, UiRect);
enum class MenuChoice : uint32_t { Preview, NewGame, Load, Multiplayer, Settings, Quit };
enum class MenuIntent { OpenPreview, OpenSettings, Quit };
constexpr uint32_t MenuControlId(MenuChoice choice) { return 200 + uint32_t(choice); }
struct MenuEntryState { bool enabled = false; StringID reason = INVALID_STRING_ID; };
struct MenuState {
	MenuState();
	std::array<MenuEntryState, 6> entries;
	uint32_t focused = MenuControlId(MenuChoice::Preview), hovered = 0;
	StringID notice = INVALID_STRING_ID; ///< Copied localized return/cancel status; not a session phase.
};
struct MenuItem {
	uint32_t id;
	StringID label;
	bool enabled;
	StringID reason;
};
/** Pure value presentation; pack/text owners outlive this borrowed presenter. */
class MenuPresenter {
public:
	MenuPresenter(const Content::VoxelPack &pack, const std::map<StringID, TextRun> &text,
		Backend::SurfaceExtent extent, Frontend::SceneStamp stamp, uint8_t ui_scale = 1) : pack(pack), text(text), extent(extent), stamp(stamp), ui_scale(ui_scale) {}
	Backend::Result<UiScene> Present(Frontend::Phase, const MenuState &) const;
	static std::array<MenuItem, 6> Items(Frontend::Phase, const MenuState &);
	static std::vector<StringID> RequiredTextIds();
	static std::optional<MenuIntent> Resolve(Frontend::Phase, const MenuState &, const UiAction &);
private:
	const Content::VoxelPack &pack;
	const std::map<StringID, TextRun> &text;
	Backend::SurfaceExtent extent;
	Frontend::SceneStamp stamp;
	uint8_t ui_scale;
};
}
#endif
