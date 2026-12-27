/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_camera_rotate.cpp Strategy rotation, angular limits and capture lifetime. */

#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/backend/camera_rotate.h"

using namespace World3D;
using namespace World3D::Backend;

TEST_CASE("W06-009 rotate steps wrap exactly and clamp pitch without moving target")
{
	const CameraDomain domain{{{0, 0, 0}, {256, 64, 256}}, 1};
	CameraState state; state.target = {128, 4, 128};
	for (int i = 0; i < 72; ++i) REQUIRE(RotateCameraSteps(state, domain, 1, 0));
	CHECK(state.yaw == 225);
	REQUIRE(RotateCameraSteps(state, domain, -10, 20));
	CHECK(state.yaw == 175); CHECK(state.pitch == 85);
	REQUIRE(RotateCameraSteps(state, domain, 1, -20));
	CHECK(state.yaw == 180); CHECK(state.pitch == 20);
	CHECK(state.target.x == 128); CHECK(state.target.y == 4); CHECK(state.target.z == 128);
	CHECK(state.distance == 32); CHECK(state.fov == 45);
	CameraState invalid = state; invalid.yaw = NAN;
	CHECK_FALSE(RotateCameraSteps(invalid, domain, 1, 1));
	CHECK(std::isnan(invalid.yaw)); CHECK(invalid.pitch == 20);
	state.mode = CameraMode::DebugFreeFly;
	CHECK_FALSE(RotateCameraSteps(state, domain, 1, 1));
	CHECK(state.yaw == 180); CHECK(state.pitch == 20);
}

TEST_CASE("W06-009 drag has no initial jump and is logical scale invariant")
{
	const CameraDomain domain{{{0, 0, 0}, {256, 64, 256}}, 1};
	for (uint32_t size : {600U, 900U, 1200U}) {
		const SurfaceExtent extent{600, 600, size, size};
		CameraState state; state.target = {128, 4, 128};
		PointerCaptureController capture;
		CameraRotateController rotate;
		WorldViewportEventRouter router; router.SetEligibleViewport({0, 0, 600, 600});
		TransientOverlay transients;
		REQUIRE(rotate.Begin(state, domain, extent, {300, 300}, router.Route(300, 300, {}, transients), true, capture));
		CHECK(capture.Owner() == CaptureOwner::Camera);
		REQUIRE(rotate.Update(state, domain, extent, {300, 300}, capture));
		CHECK(state.yaw == 225); CHECK(state.pitch == 55);
		REQUIRE(rotate.Update(state, domain, extent, {320, 280}, capture));
		CHECK(state.yaw == 220); CHECK(state.pitch == 60);
		REQUIRE(rotate.Update(state, domain, extent, {1740, -1000}, capture));
		CHECK(state.yaw == 225); CHECK(state.pitch == 85);
		REQUIRE(rotate.Update(state, domain, extent, {280, 500}, capture));
		CHECK(state.yaw == 230); CHECK(state.pitch == 20);
		CHECK(state.target.x == 128); CHECK(state.target.y == 4); CHECK(state.target.z == 128);
		rotate.End(capture); CHECK_FALSE(capture.IsHeld());
	}
}

TEST_CASE("W06-009 capture refuses GUI and tool ownership and cancels stale rotations")
{
	const CameraDomain domain{{{0, 0, 0}, {256, 64, 256}}, 1};
	const SurfaceExtent extent{600, 600, 600, 600};
	CameraState state; state.target = {128, 4, 128};
	PointerCaptureController capture;
	CameraRotateController rotate;
	for (auto consumer : {PointerConsumer::Window, PointerConsumer::Transient, PointerConsumer::None}) {
		CHECK_FALSE(rotate.Begin(state, domain, extent, {300, 300}, {consumer, 1}, true, capture));
		CHECK_FALSE(capture.IsHeld());
	}
	CHECK_FALSE(rotate.Begin(state, domain, extent, {300, 300}, {PointerConsumer::World, 0}, false, capture));
	CHECK_FALSE(rotate.Begin(state, domain, {}, {300, 300}, {PointerConsumer::World, 0}, true, capture));
	CHECK_FALSE(rotate.Begin(state, domain, extent, {NAN, 300}, {PointerConsumer::World, 0}, true, capture));
	for (auto owner : {CaptureOwner::Gui, CaptureOwner::WorldTool, CaptureOwner::Camera}) {
		REQUIRE(capture.Acquire(owner).IsOk());
		CHECK_FALSE(rotate.Begin(state, domain, extent, {300, 300}, {PointerConsumer::World, 0}, true, capture));
		capture.FocusLost();
	}
	REQUIRE(rotate.Begin(state, domain, extent, {300, 300}, {PointerConsumer::World, 0}, true, capture));
	CHECK_FALSE(rotate.Update(state, domain, extent, {INFINITY, 300}, capture));
	CHECK(state.yaw == 225); CHECK(state.pitch == 55);
	capture.FocusLost();
	// Restart immediately, without an update to clear local activity.
	REQUIRE(rotate.Begin(state, domain, extent, {300, 300}, {PointerConsumer::World, 0}, true, capture));
	capture.FocusLost();
	REQUIRE(capture.Acquire(CaptureOwner::Camera).IsOk());
	CHECK_FALSE(rotate.Update(state, domain, extent, {320, 280}, capture));
	CHECK(state.yaw == 225); CHECK(state.pitch == 55);
	rotate.End(capture); CHECK(capture.IsHeld());
	capture.FocusLost();
	REQUIRE(rotate.Begin(state, domain, extent, {300, 300}, {PointerConsumer::World, 0}, true, capture));
	CHECK_FALSE(rotate.Update(state, domain, {600, 600, 1200, 1200}, {320, 280}, capture));
	CHECK_FALSE(capture.IsHeld());
	CHECK(state.yaw == 225); CHECK(state.pitch == 55);
	REQUIRE(rotate.Begin(state, domain, extent, {300, 300}, {PointerConsumer::World, 0}, true, capture));
	capture.Escape();
	CHECK_FALSE(rotate.Update(state, domain, extent, {320, 280}, capture));
	CHECK(state.yaw == 225); CHECK(state.pitch == 55);
}
