/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_camera_matrices.cpp Orbit camera matrix fixtures. */

#include "../world3d/math/camera_matrices.h"
#include "../stdafx.h"
#include "../landscape.h"
#include "../world3d/coordinate.h"
#include "../3rdparty/catch2/catch.hpp"

using namespace World3D;

static std::array<float, 4> TransformFixture(const Mat4 &matrix, std::array<float, 4> point)
{
	std::array<float, 4> result{};
	for (int row = 0; row < 4; ++row) {
		for (int column = 0; column < 4; ++column) result[row] += matrix.values[column * 4 + row] * point[column];
	}
	return result;
}

TEST_CASE("W06-005 orbit axis fixtures and clip profiles")
{
	const CameraDomain domain{{{-64, -64, -64}, {64, 64, 64}}, 1};
	// CPU profiles only: Metal/D3D11 use [0,1], GL3Plus uses [-1,1].
	for (ClipDepth depth : {ClipDepth::ZeroToOne, ClipDepth::ZeroToOne, ClipDepth::MinusOneToOne}) {
		for (float yaw : {0.0f, 90.0f, 180.0f, 270.0f, 45.0f}) {
			CameraState state;
			state.yaw = yaw;
			const auto matrices = BuildCameraMatrices(state, domain, depth);
			REQUIRE(matrices.has_value());
			CHECK(IsFinite(matrices->view));
			CHECK(IsFinite(matrices->projection));
			CHECK(IsFinite(matrices->view_projection));
			const auto origin = TransformFixture(matrices->view_projection, {0, 0, 0, 1});
			CHECK(origin[0] / origin[3] == Approx(0).margin(1e-5));
			CHECK(origin[1] / origin[3] == Approx(0).margin(1e-5));
			CHECK(origin[3] == Approx(state.distance).margin(1e-5));
			const auto up = TransformFixture(matrices->view_projection, {0, 1, 0, 1});
			CHECK(up[1] / up[3] > 0);
			const auto x = TransformFixture(matrices->view_projection, {1, 0, 0, 1});
			const auto z = TransformFixture(matrices->view_projection, {0, 0, 1, 1});
			if (yaw == 0) { CHECK(z[0] < 0); CHECK(x[1] > 0); }
			if (yaw == 90) { CHECK(x[0] > 0); CHECK(z[1] > 0); }
			if (yaw == 180) { CHECK(z[0] > 0); CHECK(x[1] < 0); }
			if (yaw == 270) { CHECK(x[0] < 0); CHECK(z[1] < 0); }
			if (yaw == 45) { CHECK(x[0] > 0); CHECK(z[0] < 0); CHECK(x[1] > 0); CHECK(z[1] > 0); }
			REQUIRE(ValidateCameraState(state, domain));
			const auto near_point = TransformFixture(matrices->projection, {0, 0, -state.near_plane, 1});
			const auto far_point = TransformFixture(matrices->projection, {0, 0, -state.far_plane, 1});
			CHECK(near_point[2] / near_point[3] == Approx(depth == ClipDepth::ZeroToOne ? 0 : -1).margin(1e-5));
			CHECK(far_point[2] / far_point[3] == Approx(1).margin(1e-5));
		}
	}
}

TEST_CASE("The first view shows the map the same way round as the original two-dimensional view")
{
	const CameraDomain domain{{{0, 0, 0}, {64, 16, 64}}, 1.5f};
	const auto state = InitialCameraState(domain);
	REQUIRE(state.has_value());
	const auto matrices = BuildCameraMatrices(*state, domain);
	REQUIRE(matrices.has_value());
	const auto screen = [&](int x, int y) {
		const auto world = Coordinate::WorldPosition(x * TILE_SIZE, y * TILE_SIZE, 0);
		const auto clip = TransformFixture(matrices->view_projection, {world.x, world.y, world.z, 1});
		return std::pair{clip[0] / clip[3], -clip[1] / clip[3]}; // Right and down, like the original view.
	};
	const auto centre = screen(32, 32);
	for (const auto [x, y] : std::array<std::pair<int, int>, 8>{{{1, 0}, {0, 1}, {-1, 0}, {0, -1}, {1, 1}, {-1, -1}, {1, -1}, {-1, 1}}}) {
		const auto original = RemapCoords(x * TILE_SIZE, y * TILE_SIZE, 0);
		const auto shown = screen(32 + x, 32 + y);
		CAPTURE(x, y, original.x, original.y);
		if (original.x == 0) CHECK(shown.first - centre.first == Approx(0).margin(1e-5)); else CHECK((shown.first - centre.first) * original.x > 0);
		if (original.y != 0) CHECK((shown.second - centre.second) * original.y > 0);
	}
}

TEST_CASE("W06-005 aspect translation and invalid matrices")
{
	CameraState state;
	state.target = {128, 8, 256};
	CameraDomain domain{{{0, 0, 0}, {4096, 64, 4096}}, 2};
	const auto matrices = BuildCameraMatrices(state, domain);
	REQUIRE(matrices.has_value());
	const auto target = TransformFixture(matrices->view_projection, {128, 8, 256, 1});
	CHECK(target[0] / target[3] == Approx(0).margin(1e-5));
	CHECK(target[1] / target[3] == Approx(0).margin(1e-5));
	CHECK(matrices->projection.values[5] / matrices->projection.values[0] == Approx(-2).margin(1e-5));
	domain.aspect = 0;
	CHECK_FALSE(BuildCameraMatrices(state, domain).has_value());
	domain.aspect = 1;
	state.yaw = NAN;
	CHECK_FALSE(BuildCameraMatrices(state, domain).has_value());
	state.yaw = 45;
	CHECK_FALSE(BuildCameraMatrices(state, domain, static_cast<ClipDepth>(99)).has_value());
}
