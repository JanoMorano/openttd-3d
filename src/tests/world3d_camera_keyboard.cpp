/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_camera_keyboard.cpp Routed strategy bindings and frame-rate-independent motion. */

#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/backend/camera_keyboard.h"

using namespace World3D;
using namespace World3D::Backend;

TEST_CASE("W06-010 pan distance and diagonal speed are independent of render FPS")
{
	const CameraDomain domain{{{0, 0, 0}, {4096, 64, 4096}}, 1};
	const KeyboardFocus focus{false, false, true};
	for (int fps : {30, 60, 144}) {
		for (bool diagonal : {false, true}) {
			CameraState state; state.target = {128, 0, 128}; state.yaw = 0;
			CameraKeyboardController keyboard;
			REQUIRE(keyboard.KeyDown(state, domain, KeyPress{U'W'}, true, false, focus));
			if (diagonal) REQUIRE(keyboard.KeyDown(state, domain, KeyPress{U'D'}, true, false, focus));
			for (int i = 0; i < fps; ++i) REQUIRE(keyboard.Advance(state, domain, 1.0 / fps, true, focus));
			CHECK(std::hypot(state.target.x - 128, state.target.z - 128) == Approx(16).epsilon(0.01));
			if (diagonal) CHECK(state.target.z < 128); // Towards +X the map's -y is on the right.
			CHECK(state.target.y == 0); CHECK(state.distance == 32); CHECK(state.yaw == 0);
			if (!diagonal) { CHECK(state.target.x == Approx(144).margin(0.001)); CHECK(state.target.z == 128); }
			keyboard.KeyUp(U'W'); keyboard.KeyUp(U'D');
			const Vec3 target = state.target;
			CHECK_FALSE(keyboard.Advance(state, domain, 1, true, focus));
			CHECK(state.target.x == target.x); CHECK(state.target.z == target.z);
		}
	}
}

TEST_CASE("W06-010 rotation uses initial step and timed hold rather than OS repeats")
{
	const CameraDomain domain{{{0, 0, 0}, {4096, 64, 4096}}, 1};
	const KeyboardFocus focus{false, false, true};
	for (int fps : {30, 60, 144}) {
		CameraState state; state.target = {128, 0, 128};
		CameraKeyboardController keyboard;
		REQUIRE(keyboard.KeyDown(state, domain, KeyPress{U'e'}, true, false, focus));
		CHECK(state.yaw == 220);
		for (int i = 0; i < 10; ++i) REQUIRE(keyboard.KeyDown(state, domain, KeyPress{U'E'}, true, true, focus));
		CHECK(state.yaw == 220);
		for (int i = 0; i < fps; ++i) REQUIRE(keyboard.Advance(state, domain, 1.0 / fps, true, focus));
		CHECK(state.yaw == Approx(190).margin(0.001));
		keyboard.KeyUp(U'E');
		REQUIRE(keyboard.KeyDown(state, domain, KeyPress{U'Q'}, true, false, focus));
		CHECK(state.yaw == Approx(195).margin(0.001));
		keyboard.Cancel();
		CHECK_FALSE(keyboard.KeyDown(state, domain, KeyPress{U'Q'}, true, true, focus));
		CHECK_FALSE(keyboard.Advance(state, domain, 1, true, focus));
		CHECK(state.yaw == Approx(195).margin(0.001));
	}
}

TEST_CASE("W06-010 preserves text GUI and global bindings and cancels held keys")
{
	const CameraDomain domain{{{0, 0, 0}, {4096, 64, 4096}}, 1};
	const KeyboardFocus focus{false, false, true};
	CameraState state; state.target = {128, 0, 128}; state.yaw = 0;
	CameraKeyboardController keyboard;
	CHECK_FALSE(keyboard.KeyDown(state, domain, KeyPress{U'W'}, false, false, focus));
	CHECK_FALSE(keyboard.KeyDown(state, domain, KeyPress{U'Z'}, true, false, focus));
	for (auto blocked : {KeyboardFocus{true, false, true}, KeyboardFocus{false, true, true}, KeyboardFocus{false, false, false}}) {
		CHECK_FALSE(keyboard.KeyDown(state, domain, KeyPress{U'W'}, true, false, blocked));
		REQUIRE(keyboard.KeyDown(state, domain, KeyPress{U'W'}, true, false, focus));
		CHECK_FALSE(keyboard.Advance(state, domain, 1, true, blocked));
		CHECK_FALSE(keyboard.Advance(state, domain, 1, true, focus));
		CHECK(state.target.x == 128); CHECK(state.target.z == 128);
	}
	KeyPress key{U'W'}; key.global_hotkey = true;
	CHECK_FALSE(keyboard.KeyDown(state, domain, key, true, false, focus));
	key.global_hotkey = false;
	for (int modifier = 0; modifier < 3; ++modifier) {
		key.ctrl = modifier == 0; key.cmd = modifier == 1; key.alt = modifier == 2;
		CHECK_FALSE(keyboard.KeyDown(state, domain, key, true, false, focus));
	}
	REQUIRE(keyboard.KeyDown(state, domain, KeyPress{U'W'}, true, false, focus));
	CHECK_FALSE(keyboard.Advance(state, domain, 1, false, focus));
	CHECK_FALSE(keyboard.Advance(state, domain, 1, true, focus));
	REQUIRE(keyboard.KeyDown(state, domain, KeyPress{U'W'}, true, false, focus));
	CHECK_FALSE(keyboard.Advance(state, domain, NAN, true, focus));
	CHECK_FALSE(keyboard.Advance(state, domain, -1, true, focus));
	CHECK(state.target.x == 128); CHECK(state.yaw == 0);
	state.mode = CameraMode::DebugFreeFly;
	CHECK_FALSE(keyboard.Advance(state, domain, 1, true, focus));
	CHECK(state.target.x == 128); CHECK(state.yaw == 0);
}
