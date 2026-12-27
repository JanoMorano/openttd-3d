/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_INPUT_H
#define WORLD3D_UI_INPUT_H
#include "scene.h"
#include "../backend/coordinates.h"
#include <set>
namespace World3D::UI {
enum class UiEventKind { Move, Down, Up, Scroll, KeyDown, KeyUp, Text, FocusLost, FocusGained };
enum class UiButton { None, Left, Middle, Right };
enum class UiKey { None, Tab, Enter, Escape, Backspace, Delete, Left, Right, Home, End, Other };
struct UiInputEvent {
	UiEventKind kind;
	Backend::LogicalPoint point{};
	UiButton button = UiButton::None;
	UiKey key = UiKey::None;
	uint32_t native_key = 0;
	bool shift = false, control = false, alt = false, command = false, repeat = false;
	std::string text{};
	double scroll_x = 0, scroll_y = 0;
};
enum class UiActionKind { Activate, Cancel, Text, Edit, Adjust };
struct UiAction {
	UiActionKind kind;
	uint32_t target;
	UiKey key = UiKey::None;
	std::string text{};
	float value = 0;
};
struct UiInputResult {
	bool consumed = true;
	bool cancel_world = false; ///< Release held world navigation before applying this result.
	std::optional<UiAction> action{};
	std::optional<UiInputEvent> world{};
	bool pointer_over_ui = false; ///< Occlusion also applies while navigation owns the button release.
};
/** Owns only immutable presented values and UI capture. Never calls simulation. */
class UiInputRouter {
public:
	bool Present(std::shared_ptr<const UiScene>); ///< Returns whether world capture must be released.
	UiInputResult Route(const UiInputEvent &, Frontend::SceneStamp);
	void Reset();
	uint32_t Focused() const { return this->focused; }
	uint32_t Hovered() const { return this->hovered; }
private:
	const UiElement *Element(uint32_t) const;
	const UiElement *Hit(Backend::LogicalPoint) const;
	bool Eligible(const UiElement &) const;
	std::shared_ptr<const UiScene> scene;
	std::optional<Backend::LogicalPoint> pointer;
	uint32_t modal = 0, focused = 0, hovered = 0, pressed = 0;
	bool active = true;
	std::set<uint32_t> held_keys;
	std::set<UiButton> world_buttons;
};
}
#endif
