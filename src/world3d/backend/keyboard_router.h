/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file keyboard_router.h Keyboard focus between text entry, hotkeys and the camera (W05-014). */

#ifndef WORLD3D_BACKEND_KEYBOARD_ROUTER_H
#define WORLD3D_BACKEND_KEYBOARD_ROUTER_H

#include "result.h"

#include "../../core/format.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace World3D::Backend {

/** Who a key press belongs to. */
enum class KeyConsumer : uint8_t {
	TextEntry, ///< A focused edit box: a company name, a search, a chat line.
	GlobalShortcut, ///< An OpenTTD hotkey, as it has always worked.
	CameraShortcut, ///< A World3D camera control.
	None, ///< Nothing wants it.
};

/** Stable identifier of a consumer. */
constexpr std::string_view KeyConsumerName(KeyConsumer consumer)
{
	switch (consumer) {
		case KeyConsumer::TextEntry: return "text-entry";
		case KeyConsumer::GlobalShortcut: return "global-shortcut";
		case KeyConsumer::CameraShortcut: return "camera-shortcut";
		case KeyConsumer::None: return "none";
	}
	return "none";
}

/**
 * One key press, described by what it *can* be rather than by what it is.
 *
 * A key is often several things at once: W is a letter, and it is also the
 * camera's forward control. Which one it turns out to be is the router's
 * answer, not a property of the key, and that is the whole difficulty this
 * class exists for.
 */
struct KeyPress {
	char32_t character = 0; ///< The text it would type, or 0 for a key that types nothing.
	bool editing_control = false; ///< Escape, Enter, Backspace, an arrow: a key an edit box uses.
	bool global_hotkey = false; ///< Bound to an OpenTTD hotkey.
	bool camera_control = false; ///< Bound to a World3D camera control.
	bool ctrl = false;
	bool cmd = false;
	bool alt = false;

	/** Whether the press would put a character into an edit box. */
	constexpr bool TypesText() const { return this->character != 0 && !this->ctrl && !this->cmd && !this->alt; }
};

/** What the GUI is doing when the key arrives. */
struct KeyboardFocus {
	bool edit_box_focused = false; ///< A text field has the focus.
	bool modal_open = false; ///< A modal window is up.
	bool viewport_active = false; ///< A viewport is being drawn in 3D and can be controlled.
};

/**
 * Decides who receives a key press.
 *
 * A focused edit box wins every key it could use — every character it would
 * type, and the editing keys that move and end the entry. Nothing else may take
 * those: a player typing a company name presses W and expects a W, not a camera
 * that slides forward. This is the rule the acceptance is written around, and
 * it is the one that would be missed.
 *
 * A key with Ctrl, Cmd or Alt types nothing, so it is not the edit box's even
 * while one is focused: Ctrl+S saves a game from inside a rename.
 *
 * Global hotkeys come next, because they are what the game has always done and
 * a 3D camera is not a reason to change them.
 *
 * Camera controls come last, and only while a viewport is actually being drawn
 * in 3D. A modal blocks them for the same reason it blocks the world's pointer
 * events: while a question is open, the game is not being played.
 */
class KeyboardRouter {
public:
	/** Routes @p key given @p focus. */
	KeyConsumer Route(const KeyPress &key, const KeyboardFocus &focus)
	{
		++this->routed;

		if (focus.edit_box_focused && (key.TypesText() || key.editing_control)) {
			++this->to_text;
			return KeyConsumer::TextEntry;
		}
		if (key.global_hotkey) {
			++this->to_global;
			return KeyConsumer::GlobalShortcut;
		}
		if (key.camera_control && focus.viewport_active && !focus.modal_open) {
			++this->to_camera;
			return KeyConsumer::CameraShortcut;
		}
		++this->dropped;
		return KeyConsumer::None;
	}

	uint64_t Routed() const { return this->routed; }
	uint64_t ToTextEntry() const { return this->to_text; }
	uint64_t ToGlobal() const { return this->to_global; }
	uint64_t ToCamera() const { return this->to_camera; }
	uint64_t Dropped() const { return this->dropped; }

	/** One line for a support dump. */
	std::string Describe() const
	{
		return fmt::format("{} keys: {} text, {} global, {} camera, {} dropped", this->routed, this->to_text, this->to_global, this->to_camera, this->dropped);
	}

private:
	uint64_t routed = 0;
	uint64_t to_text = 0;
	uint64_t to_global = 0;
	uint64_t to_camera = 0;
	uint64_t dropped = 0;
};

}

#endif /* WORLD3D_BACKEND_KEYBOARD_ROUTER_H */
