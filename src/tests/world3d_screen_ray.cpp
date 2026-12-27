/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_screen_ray.cpp Pixel-centre ray and HiDPI fixtures. */

#include "../world3d/math/screen_ray.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/backend/screen_ray.h"

using namespace World3D;

TEST_CASE("W06-006 centre ray faces target from near plane")
{
	CameraState state;
	state.yaw = 0; state.pitch = 45; state.distance = 8;
	const CameraDomain domain{{{-16, -16, -16}, {16, 16, 16}}, 1};
	for (ClipDepth depth : {ClipDepth::ZeroToOne, ClipDepth::MinusOneToOne}) {
		const auto matrices = BuildCameraMatrices(state, domain, depth);
		REQUIRE(matrices.has_value());
		const auto ray = ScreenPointToRay(*matrices, 501, 501, 250, 250, depth);
		REQUIRE(ray.has_value());
		CHECK(ray->direction.x == Approx(0.7071067812).margin(1e-5));
		CHECK(ray->direction.y == Approx(-0.7071067812).margin(1e-5));
		CHECK(ray->direction.z == Approx(0).margin(1e-5));
		CHECK(ray->origin.x == Approx(-5.621498911).margin(1e-5));
		CHECK(ray->origin.y == Approx(5.621498911).margin(1e-5));
		CHECK(ray->origin.z == Approx(0).margin(1e-5));
	}
}

TEST_CASE("W06-006 rays hit independently derived flat corners at three scales")
{
	CameraState state;
	state.yaw = 0; state.pitch = 45; state.distance = 8;
	for (float fov : {25.0f, 45.0f, 60.0f, 80.0f}) {
		state.fov = fov;
		const auto matrices = BuildCameraMatrices(state, {{{-16, -16, -16}, {16, 16, 16}}, 1});
		REQUIRE(matrices.has_value());
		for (uint32_t drawable : {100U, 150U, 200U}) {
			const Backend::SurfaceExtent extent{100, 100, drawable, drawable};
			for (double logical : {0.0, 25.0, 75.0, 99.0}) {
				const auto ray = ScreenPointToRay(*matrices, Backend::LogicalPoint{logical, logical}, extent);
				REQUIRE(ray.has_value());
				const double pixel = std::min(std::floor(logical * drawable / 100 + 0.5), static_cast<double>(drawable - 1));
				const double nx = 2 * (pixel + 0.5) / drawable - 1;
				const double ny = -nx;
				// Independently solve the two scalar projection equations on ground Y=0.
				// Use the supplied float matrix, not an ideal double FOV near the horizon.
				const auto &v = matrices->view.values;
				const auto &p = matrices->projection.values;
				const double expected_x = (-ny * v[14] - static_cast<double>(p[5]) * v[13]) / (static_cast<double>(p[5]) * v[1] + ny * v[2]);
				const double expected_z = nx * (-v[2] * expected_x - v[14]) / p[0];
				const double t = -static_cast<double>(ray->origin.y) / ray->direction.y;
				CHECK(ray->origin.x + t * ray->direction.x == Approx(expected_x).epsilon(0).margin(1e-5));
				CHECK(ray->origin.z + t * ray->direction.z == Approx(expected_z).epsilon(0).margin(1e-5));
				CHECK(std::hypot(ray->direction.x, ray->direction.y, ray->direction.z) == Approx(1).margin(1e-5));
			}
		}
	}
}

TEST_CASE("W06-006 rejects invalid viewport point and singular matrices")
{
	const auto matrices = BuildCameraMatrices(CameraState{}, {{{-16, -16, -16}, {16, 16, 16}}, 1});
	REQUIRE(matrices.has_value());
	CHECK_FALSE(ScreenPointToRay(*matrices, 0, 100, 0, 0).has_value());
	CHECK_FALSE(ScreenPointToRay(*matrices, 100, 0, 0, 0).has_value());
	CHECK_FALSE(ScreenPointToRay(*matrices, 100, 100, -1, 0).has_value());
	CHECK_FALSE(ScreenPointToRay(*matrices, 100, 100, 100, 0).has_value());
	CHECK_FALSE(ScreenPointToRay(*matrices, 100, 100, 0, 0, static_cast<ClipDepth>(99)).has_value());
	CHECK_FALSE(ScreenPointToRay(CameraMatrices{}, 100, 100, 0, 0).has_value());
	CameraMatrices invalid = *matrices;
	invalid.view.values[0] = NAN;
	CHECK_FALSE(ScreenPointToRay(invalid, 100, 100, 0, 0).has_value());
	CHECK_FALSE(ScreenPointToRay(*matrices, Backend::LogicalPoint{NAN, 0}, Backend::SurfaceExtent{100, 100, 200, 200}).has_value());
	CHECK_FALSE(ScreenPointToRay(*matrices, Backend::LogicalPoint{}, Backend::SurfaceExtent{0, 100, 200, 200}).has_value());
}
