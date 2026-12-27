/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_camera_zoom.cpp Cursor-anchored wheel zoom fixtures. */

#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/backend/camera_zoom.h"

using namespace World3D;
using namespace World3D::Backend;

TEST_CASE("W06-008 ten notches preserve cursor anchor and round trip")
{
	const CameraDomain domain{{{0, 0, 0}, {4096, 64, 4096}}, 1};
	for (uint32_t size : {600U, 900U, 1200U}) {
		const SurfaceExtent extent{600, 600, size, size};
		const LogicalPoint point{330, 320};
		CameraState state; state.target = {128, 0, 128};
		const auto before = BuildCameraMatrices(state, domain);
		REQUIRE(before.has_value());
		const auto ray = ScreenPointToRay(*before, point, extent);
		REQUIRE(ray.has_value());
		const double t = -static_cast<double>(ray->origin.y) / ray->direction.y;
		const Vec3 anchor{static_cast<float>(ray->origin.x + t * ray->direction.x), 0, static_cast<float>(ray->origin.z + t * ray->direction.z)};
		for (int notch : {1, -1}) {
			for (int i = 0; i < 10; ++i) {
				const float distance = state.distance;
				REQUIRE(ZoomCamera(state, domain, extent, point, notch));
				CHECK(state.distance == Approx(distance * (notch > 0 ? 0.9 : 1 / 0.9)).epsilon(0).margin(1e-5));
				const auto after = BuildCameraMatrices(state, domain);
				REQUIRE(after.has_value());
				const auto &m = after->view_projection.values;
				const double w = m[3] * anchor.x + m[11] * anchor.z + m[15];
				const double sx = (m[0] * anchor.x + m[8] * anchor.z + m[12]) / w;
				const double sy = (m[1] * anchor.x + m[9] * anchor.z + m[13]) / w;
				const auto pixel = ToDrawable(point, extent);
				CHECK(std::abs((sx + 1) * size / 2 - (pixel.x + 0.5)) <= 1);
				CHECK(std::abs((1 - sy) * size / 2 - (pixel.y + 0.5)) <= 1);
			}
		}
		CHECK(state.distance == Approx(32).epsilon(0).margin(1e-4));
		CHECK(state.target.x == Approx(128).epsilon(0).margin(1e-3));
		CHECK(state.target.z == Approx(128).epsilon(0).margin(1e-3));
	}
}

TEST_CASE("W06-008 zoom clamps distance and rejects invalid input unchanged")
{
	const CameraDomain domain{{{0, 0, 0}, {32, 8, 32}}, 1};
	const SurfaceExtent extent{600, 600, 600, 600};
	CameraState state; state.target = {16, 0, 16};
	REQUIRE(ZoomCamera(state, domain, extent, {300, 300}, 10000));
	CHECK(state.distance == 1);
	REQUIRE(ZoomCamera(state, domain, extent, {300, 300}, -10000));
	CHECK(state.distance == Approx(std::sqrt(2112.0) / (2 * std::sin(3.14159265358979323846 / 8))).margin(1e-5));
	CHECK(IsFinite(state.target));
	const CameraState before = state;
	CHECK_FALSE(ZoomCamera(state, domain, extent, {NAN, 0}, 1));
	CHECK(state.distance == before.distance); CHECK(state.target.x == before.target.x); CHECK(state.target.z == before.target.z);
	CHECK_FALSE(ZoomCamera(state, domain, {}, {0, 0}, 1));
	CHECK(state.distance == before.distance);
	state.pitch = 20;
	const Vec3 target = state.target;
	REQUIRE(ZoomCamera(state, domain, extent, {300, 0}, 1)); // Above the horizon: distance-only fallback.
	CHECK(state.target.x == target.x); CHECK(state.target.z == target.z);
}
