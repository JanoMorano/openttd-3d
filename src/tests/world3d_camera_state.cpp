/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_camera_state.cpp Strategy camera state boundary tests. */

/* First include verifies that no stdafx/backend prerequisite is needed. */
#include "../world3d/math/camera_state.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include <limits>

using namespace World3D;

TEST_CASE("W06-004 defaults and analytic full-map fit")
{
	CameraDomain domain{{{-1, -1, -1}, {1, 1, 1}}, 1};
	auto initial = InitialCameraState(domain);
	REQUIRE(initial.has_value());
	CHECK(initial->target.x == 0);
	CHECK(initial->target.y == 0);
	CHECK(initial->target.z == 0);
	CHECK(initial->yaw == 225);
	CHECK(initial->pitch == 55);
	CHECK(initial->fov == 45);
	CHECK(initial->near_plane == 0.05f);
	CHECK(initial->mode == CameraMode::Strategy);
	CameraState state = *initial;
	state.fov = 60;
	state.distance = 100;
	REQUIRE(ValidateCameraState(state, domain));
	CHECK(state.distance == Approx(2 * std::sqrt(3.0)).margin(1e-5));
	CHECK(state.far_plane == Approx(4 * std::sqrt(3.0) + 0.05).margin(1e-5));
	domain.bounds = {{0, 0, 0}, {4096, 64, 4096}};
	initial = InitialCameraState(domain);
	REQUIRE(initial.has_value());
	CHECK(initial->distance == 32);
	CHECK(initial->target.x == 2048);
	CHECK(initial->target.y == 32);
	CHECK(initial->target.z == 2048);
	CHECK(IsFinite(initial->target));
}

TEST_CASE("W06-004 exact clamps and finite property states")
{
	const CameraDomain domain{{{0, -2, 0}, {16, 4, 32}}, 0.5f};
	CameraState state;
	state.target = {-1, 10, 40};
	state.yaw = -725;
	state.pitch = 100;
	state.distance = -3;
	state.fov = 100;
	state.near_plane = -2;
	state.far_plane = -1;
	REQUIRE(ValidateCameraState(state, domain));
	CHECK(state.target.x == 0);
	CHECK(state.target.y == 4);
	CHECK(state.target.z == 32);
	CHECK(state.yaw == 355);
	CHECK(state.pitch == 85);
	CHECK(state.distance == 1);
	CHECK(state.fov == 80);
	CHECK(state.near_plane == 0.05f);
	CHECK(state.far_plane > state.distance);
	state.pitch = -1;
	state.fov = 0;
	state.yaw = 720;
	REQUIRE(ValidateCameraState(state, domain));
	CHECK(state.pitch == 20);
	CHECK(state.fov == 25);
	CHECK(state.yaw == 0);
	uint32_t seed = 0x6004;
	for (int i = 0; i < 256; ++i) {
		seed = seed * 1664525U + 1013904223U;
		const float value = static_cast<float>(static_cast<int32_t>(seed % 20001) - 10000);
		state = CameraState{};
		state.target = {value, -value, value};
		state.yaw = value;
		state.pitch = value;
		state.fov = value;
		state.distance = value;
		REQUIRE(ValidateCameraState(state, domain));
		CHECK(state.target.x >= 0);
		CHECK(state.target.x <= 16);
		CHECK(state.target.y >= -2);
		CHECK(state.target.y <= 4);
		CHECK(state.target.z >= 0);
		CHECK(state.target.z <= 32);
		CHECK(state.yaw >= 0);
		CHECK(state.yaw < 360);
		CHECK(state.pitch >= 20);
		CHECK(state.pitch <= 85);
		CHECK(state.fov >= 25);
		CHECK(state.fov <= 80);
		CHECK(state.distance >= 1);
		CHECK(state.distance <= 165); // Narrowest FOV fit of this 16 x 6 x 32 domain is < 165.
		CHECK(std::isfinite(state.far_plane));
		CHECK(state.far_plane > state.distance);
	}
}

TEST_CASE("W06-004 invalid state and domain leave input unchanged")
{
	const CameraDomain domain{{{0, 0, 0}, {16, 16, 16}}, 1};
	for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
		for (int index = 0; index < 9; ++index) {
			CameraState state;
			state.target = {-4, -5, -6};
			state.yaw = -725;
			state.pitch = 100;
			state.distance = -3;
			state.fov = 100;
			state.near_plane = -2;
			state.far_plane = -1;
			float *fields[] = {&state.target.x, &state.target.y, &state.target.z, &state.yaw, &state.pitch, &state.distance, &state.fov, &state.near_plane, &state.far_plane};
			*fields[index] = bad;
			std::array<float, 9> before{};
			for (int i = 0; i < 9; ++i) before[i] = *fields[i];
			REQUIRE_FALSE(ValidateCameraState(state, domain));
			for (int i = 0; i < 9; ++i) CHECK((std::isnan(before[i]) ? std::isnan(*fields[i]) : *fields[i] == before[i]));
		}
		CameraDomain invalid = domain;
		invalid.aspect = bad;
		CHECK_FALSE(InitialCameraState(invalid).has_value());
		invalid = domain;
		invalid.bounds.min.x = bad;
		CHECK_FALSE(InitialCameraState(invalid).has_value());
	}
	CameraState state;
	state.mode = static_cast<CameraMode>(99);
	CHECK_FALSE(ValidateCameraState(state, domain));
	CHECK(static_cast<int>(state.mode) == 99);
	CameraDomain invalid = domain;
	invalid.aspect = 0;
	CHECK_FALSE(ValidateCameraState(state, invalid));
	invalid = domain;
	invalid.bounds.min.z = 17;
	CHECK_FALSE(InitialCameraState(invalid).has_value());
	CHECK(InitialCameraState({{{0, 0, 0}, {0, 0, 0}}, 1}).has_value());
	invalid = domain;
	invalid.bounds = {{-std::numeric_limits<float>::max(), 0, 0}, {std::numeric_limits<float>::max(), 0, 0}};
	CHECK_FALSE(InitialCameraState(invalid).has_value());
}
