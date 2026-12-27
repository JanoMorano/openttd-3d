/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_camera_animator.cpp Analytic critically damped response and stall safety. */

#include "../world3d/math/camera_animator.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"

using namespace World3D;

TEST_CASE("W06-011 unit step reaches 95 percent in quarter second without overshoot")
{
	const CameraDomain domain{{{0, 0, 0}, {256, 64, 256}}, 1};
	for (int frames : {5, 10, 25}) {
		CameraState state; state.target = {100, 10, 100};
		CameraState desired = state; desired.target = {101, 11, 101}; desired.distance = 33;
		CameraAnimator animator;
		for (int i = 0; i < frames; ++i) REQUIRE(animator.Advance(state, desired, domain, 0.25 / frames, true));
		CHECK(state.target.x == Approx(100.95).margin(1e-4));
		CHECK(state.target.y == Approx(10.95).margin(1e-4));
		CHECK(state.target.z == Approx(100.95).margin(1e-4));
		CHECK(state.distance == Approx(32.95).margin(1e-4));
		for (int i = 0; i < 100; ++i) {
			const CameraState before = state;
			REQUIRE(animator.Advance(state, desired, domain, 0.01, true));
			CHECK(state.target.x >= before.target.x); CHECK(state.target.x <= 101);
			CHECK(state.target.y >= before.target.y); CHECK(state.target.y <= 11);
			CHECK(state.target.z >= before.target.z); CHECK(state.target.z <= 101);
			CHECK(state.distance >= before.distance); CHECK(state.distance <= 33);
		}
		CHECK(state.target.x == Approx(101).margin(1e-4));
		CHECK(state.distance == Approx(33).margin(1e-4));
	}
}

TEST_CASE("W06-011 disabled smoothing is immediate and clears prior velocity")
{
	const CameraDomain domain{{{0, 0, 0}, {256, 64, 256}}, 1};
	CameraState state; state.target = {100, 10, 100};
	CameraState desired = state; desired.target = {110, 12, 105}; desired.distance = 42; desired.yaw = 355; desired.pitch = 60;
	CameraAnimator animator;
	REQUIRE(animator.Advance(state, desired, domain, 0.02, true));
	CHECK(state.target.x > 100); CHECK(state.target.x < 110);
	REQUIRE(animator.Advance(state, desired, domain, 0, false));
	CHECK(state.target.x == 110); CHECK(state.target.y == 12); CHECK(state.target.z == 105);
	CHECK(state.distance == 42); CHECK(state.yaw == 355); CHECK(state.pitch == 60);
	REQUIRE(animator.Advance(state, desired, domain, 0.05, true));
	CHECK(state.target.x == 110); CHECK(state.target.y == 12); CHECK(state.target.z == 105);
	CHECK(state.distance == 42);
}

TEST_CASE("W06-011 stalls are capped and invalid input does not alter subsequent response")
{
	const CameraDomain domain{{{0, 0, 0}, {256, 64, 256}}, 1};
	CameraState state; state.target = {100, 10, 100};
	CameraState reference = state;
	CameraState desired = state; desired.target = {110, 20, 110}; desired.distance = 42;
	CameraAnimator animator, normal;
	REQUIRE(animator.Advance(state, desired, domain, 30, true));
	REQUIRE(normal.Advance(reference, desired, domain, 0.05, true));
	CHECK(state.target.x == reference.target.x); CHECK(state.distance == reference.distance);
	for (double bad : {static_cast<double>(NAN), static_cast<double>(INFINITY), -1.0}) {
		CHECK_FALSE(animator.Advance(state, desired, domain, bad, true));
		CHECK(state.target.x == reference.target.x); CHECK(state.distance == reference.distance);
	}
	CameraState bad = desired; bad.target.y = NAN;
	CHECK_FALSE(animator.Advance(state, bad, domain, 0.01, true));
	CHECK_FALSE(animator.Advance(state, desired, {{{0, 0, 0}, {256, 64, 256}}, 0}, 0.01, true));
	for (int i = 0; i < 10; ++i) {
		REQUIRE(animator.Advance(state, desired, domain, 0.01, true));
		REQUIRE(normal.Advance(reference, desired, domain, 0.01, true));
		CHECK(state.target.x == reference.target.x); CHECK(state.target.y == reference.target.y);
		CHECK(state.target.z == reference.target.z); CHECK(state.distance == reference.distance);
	}
}
