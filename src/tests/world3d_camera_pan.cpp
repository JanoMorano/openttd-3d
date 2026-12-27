/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_camera_pan.cpp Anchored pan through real router/capture contracts. */

#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/backend/camera_pan.h"

using namespace World3D;
using namespace World3D::Backend;

TEST_CASE("W06-007 ground anchor follows pointer and motion scales with distance")
{
	const CameraDomain domain{{{0, 0, 0}, {4096, 64, 4096}}, 1};
	for (uint32_t size : {600U, 900U, 1200U}) {
		const SurfaceExtent extent{600, 600, size, size};
		float displacement[2]{};
		for (int index = 0; index < 2; ++index) {
			CameraState state; state.target = {128, 0, 128}; state.distance = 16 * (index + 1);
			PointerCaptureController capture;
			CameraPanController pan;
			WorldViewportEventRouter router; router.SetEligibleViewport({0, 0, 600, 600});
			TransientOverlay transients;
			const auto route = router.Route(300, 300, {}, transients);
			const auto before = BuildCameraMatrices(state, domain);
			REQUIRE(before.has_value());
			const auto ray = ScreenPointToRay(*before, LogicalPoint{300, 300}, extent);
			REQUIRE(ray.has_value());
			const double t = -static_cast<double>(ray->origin.y) / ray->direction.y;
			const Vec3 anchor{static_cast<float>(ray->origin.x + t * ray->direction.x), 0, static_cast<float>(ray->origin.z + t * ray->direction.z)};
			REQUIRE(pan.Begin(state, domain, extent, {300, 300}, route, true, capture));
			CHECK(capture.Owner() == CaptureOwner::Camera);
			REQUIRE(pan.Update(state, domain, extent, {330, 320}, capture));
			const auto after = BuildCameraMatrices(state, domain);
			REQUIRE(after.has_value());
			const auto &m = after->view_projection.values;
			const double w = m[3] * anchor.x + m[7] * anchor.y + m[11] * anchor.z + m[15];
			const double sx = (m[0] * anchor.x + m[4] * anchor.y + m[8] * anchor.z + m[12]) / w;
			const double sy = (m[1] * anchor.x + m[5] * anchor.y + m[9] * anchor.z + m[13]) / w;
			const auto pixel = ToDrawable({330, 320}, extent);
			CHECK(std::abs((sx + 1) * size / 2 - (pixel.x + 0.5)) <= 1);
			CHECK(std::abs((1 - sy) * size / 2 - (pixel.y + 0.5)) <= 1);
			displacement[index] = std::hypot(state.target.x - 128, state.target.z - 128);
			pan.End(capture);
			CHECK_FALSE(capture.IsHeld());
		}
		CHECK(displacement[1] / displacement[0] == Approx(2).margin(1e-4));
	}
}

TEST_CASE("W06-007 refuses GUI tool capture and cancels stale drag")
{
	CameraState state; state.target = {16, 0, 16};
	const CameraDomain domain{{{0, 0, 0}, {32, 8, 32}}, 1};
	const SurfaceExtent extent{600, 600, 600, 600};
	PointerCaptureController capture;
	CameraPanController pan;
	CHECK_FALSE(pan.Begin(state, domain, extent, {300, 300}, {PointerConsumer::Window, 1}, true, capture));
	CHECK_FALSE(pan.Begin(state, domain, extent, {300, 300}, {PointerConsumer::World, 0}, false, capture));
	REQUIRE(capture.Acquire(CaptureOwner::WorldTool).IsOk());
	CHECK_FALSE(pan.Begin(state, domain, extent, {300, 300}, {PointerConsumer::World, 0}, true, capture));
	capture.FocusLost();
	REQUIRE(pan.Begin(state, domain, extent, {300, 300}, {PointerConsumer::World, 0}, true, capture));
	CHECK_FALSE(pan.Update(state, domain, extent, {NAN, 0}, capture));
	CHECK(state.target.x == 16);
	CHECK(state.target.z == 16);
	REQUIRE(pan.Update(state, domain, extent, {0, 599}, capture));
	CHECK(state.target.x >= 0); CHECK(state.target.x <= 32);
	CHECK(state.target.z >= 0); CHECK(state.target.z <= 32);
	capture.FocusLost();
	REQUIRE(pan.Begin(state, domain, extent, {300, 300}, {PointerConsumer::World, 0}, true, capture));
	pan.End(capture);
	REQUIRE(pan.Begin(state, domain, extent, {300, 300}, {PointerConsumer::World, 0}, true, capture));
	capture.FocusLost();
	REQUIRE(capture.Acquire(CaptureOwner::Camera).IsOk());
	const Vec3 before = state.target;
	CHECK_FALSE(pan.Update(state, domain, extent, {20, 20}, capture));
	CHECK(state.target.x == before.x); CHECK(state.target.z == before.z);
	pan.End(capture);
	CHECK(capture.IsHeld()); // The newer owner's capture must not be released.
	capture.FocusLost();
	REQUIRE(pan.Begin(state, domain, extent, {300, 300}, {PointerConsumer::World, 0}, true, capture));
	CHECK_FALSE(pan.Update(state, domain, {600, 600, 1200, 1200}, {310, 310}, capture));
	CHECK_FALSE(capture.IsHeld());
}
