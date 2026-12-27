/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_keyboard_router.cpp Tests for keyboard routing (W05-014). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/keyboard_router.h"

#include <array>
#include <string>

#include "../safeguards.h"

using World3D::Backend::KeyboardFocus;
using World3D::Backend::KeyboardRouter;
using World3D::Backend::KeyConsumer;
using World3D::Backend::KeyPress;

namespace {

/** W, A, S and D: letters, and the camera's own controls. */
KeyPress Wasd(char32_t letter)
{
	KeyPress key;
	key.character = letter;
	key.camera_control = true;
	return key;
}

/** Escape: an editing key, and a global hotkey when nothing is being typed. */
KeyPress EscapeKey()
{
	KeyPress key;
	key.editing_control = true;
	key.global_hotkey = true;
	return key;
}

constexpr KeyboardFocus TYPING{true, false, true};
constexpr KeyboardFocus PLAYING{false, false, true};
constexpr KeyboardFocus PLAYING_CLASSIC{false, false, false};
constexpr KeyboardFocus MODAL{false, true, true};

constexpr std::array<char32_t, 4> WASD{U'W', U'A', U'S', U'D'};

}

TEST_CASE("W05-014 WASD types into a focused edit box and moves the camera otherwise")
{
	KeyboardRouter router;

	for (char32_t letter : WASD) {
		INFO("key " << static_cast<uint32_t>(letter));
		/* A player naming a company presses W and expects a W. */
		REQUIRE(router.Route(Wasd(letter), TYPING) == KeyConsumer::TextEntry);
		/* With nothing focused and a 3D viewport up, the same key is the camera's. */
		REQUIRE(router.Route(Wasd(letter), PLAYING) == KeyConsumer::CameraShortcut);
	}

	CHECK(router.ToTextEntry() == 4);
	CHECK(router.ToCamera() == 4);
}

TEST_CASE("W05-014 camera controls need a viewport that is actually 3D")
{
	KeyboardRouter router;

	/* Classic rendering: the camera control is bound to nothing that exists. */
	CHECK(router.Route(Wasd(U'W'), PLAYING_CLASSIC) == KeyConsumer::None);

	/* A modal is up: the game is not being played. */
	CHECK(router.Route(Wasd(U'W'), MODAL) == KeyConsumer::None);

	/* And with the viewport back, it works again. */
	CHECK(router.Route(Wasd(U'W'), PLAYING) == KeyConsumer::CameraShortcut);
}

TEST_CASE("W05-014 a hotkey with a modifier works while text is being typed")
{
	KeyboardRouter router;

	KeyPress save;
	save.character = U'S';
	save.ctrl = true;
	save.global_hotkey = true;
	save.camera_control = true; ///< S is also the camera's, unmodified.

	/* Ctrl+S types nothing, so it is not the edit box's, even mid-rename. */
	CHECK(router.Route(save, TYPING) == KeyConsumer::GlobalShortcut);
	CHECK(router.Route(save, PLAYING) == KeyConsumer::GlobalShortcut);

	/* The same key without the modifier is text while typing. */
	KeyPress plain = save;
	plain.ctrl = false;
	CHECK(router.Route(plain, TYPING) == KeyConsumer::TextEntry);

	/* Cmd and Alt behave the same way. */
	for (bool KeyPress::*modifier : {&KeyPress::cmd, &KeyPress::alt}) {
		KeyPress key = plain;
		key.*modifier = true;
		CHECK(router.Route(key, TYPING) == KeyConsumer::GlobalShortcut);
	}
}

TEST_CASE("W05-014 an editing key belongs to the edit box that is open")
{
	KeyboardRouter router;

	/* Escape while typing cancels the entry rather than closing the game's
	 * window behind it. */
	CHECK(router.Route(EscapeKey(), TYPING) == KeyConsumer::TextEntry);

	/* With nothing focused it is the global hotkey it has always been. */
	CHECK(router.Route(EscapeKey(), PLAYING) == KeyConsumer::GlobalShortcut);

	KeyPress arrow;
	arrow.editing_control = true;
	CHECK(router.Route(arrow, TYPING) == KeyConsumer::TextEntry);
	CHECK(router.Route(arrow, PLAYING) == KeyConsumer::None);
}

TEST_CASE("W05-014 a global hotkey beats the camera for the same key")
{
	KeyboardRouter router;

	KeyPress both;
	both.character = U'X';
	both.global_hotkey = true;
	both.camera_control = true;

	/* The game's own binding is what the player already knows; a 3D camera is
	 * not a reason to change it. */
	CHECK(router.Route(both, PLAYING) == KeyConsumer::GlobalShortcut);

	KeyPress camera_only = both;
	camera_only.global_hotkey = false;
	CHECK(router.Route(camera_only, PLAYING) == KeyConsumer::CameraShortcut);
}

TEST_CASE("W05-014 every combination lands somewhere and the counts add up")
{
	KeyboardRouter router;

	for (int combination = 0; combination < 256; ++combination) {
		KeyPress key;
		key.character = (combination & 1) != 0 ? U'W' : 0;
		key.editing_control = (combination & 2) != 0;
		key.global_hotkey = (combination & 4) != 0;
		key.camera_control = (combination & 8) != 0;
		key.ctrl = (combination & 16) != 0;

		KeyboardFocus focus;
		focus.edit_box_focused = (combination & 32) != 0;
		focus.modal_open = (combination & 64) != 0;
		focus.viewport_active = (combination & 128) != 0;

		const KeyConsumer consumer = router.Route(key, focus);
		INFO("combination " << combination);

		/* Whatever the answer, it follows from the rules. */
		if (consumer == KeyConsumer::TextEntry) {
			REQUIRE(focus.edit_box_focused);
			REQUIRE((key.TypesText() || key.editing_control));
		} else if (consumer == KeyConsumer::GlobalShortcut) {
			REQUIRE(key.global_hotkey);
		} else if (consumer == KeyConsumer::CameraShortcut) {
			REQUIRE(key.camera_control);
			REQUIRE(focus.viewport_active);
			REQUIRE_FALSE(focus.modal_open);
			REQUIRE_FALSE(key.global_hotkey);
		}

		/* And a key a focused edit box could use never goes anywhere else. */
		if (focus.edit_box_focused && (key.TypesText() || key.editing_control)) {
			REQUIRE(consumer == KeyConsumer::TextEntry);
		}
	}

	CHECK(router.Routed() == 256);
	CHECK(router.Routed() == router.ToTextEntry() + router.ToGlobal() + router.ToCamera() + router.Dropped());
	CHECK(router.Describe().find("256 keys") != std::string::npos);
}
