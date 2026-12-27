/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_camera_limits.cpp Finite map-apron and sampled-eye clearance fixtures. */

#include "../world3d/math/camera_limits.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"

using namespace World3D;

TEST_CASE("W06-013 target-plane apron has independently calculated axis extents")
{
	const CameraDomain map{{{0, 0, 0}, {64, 63.75f, 64}}, 2};
	CameraState state;
	state.target = {100, 0, -100}; state.yaw = 0; state.pitch = 30; state.distance = 10; state.fov = 60;
	float sampled_x = 0, sampled_z = 0;
	const auto domain = LimitStrategyCamera(state, map, [&](float x, float z) -> std::optional<float> { sampled_x = x; sampled_z = z; return 0; });
	REQUIRE(domain.has_value());
	CHECK(domain->bounds.min.x == Approx(-2.886751346).margin(1e-5));
	CHECK(domain->bounds.max.x == Approx(66.886751346).margin(1e-5));
	CHECK(domain->bounds.min.z == Approx(-11.54700538).margin(1e-5));
	CHECK(domain->bounds.max.z == Approx(75.54700538).margin(1e-5));
	CHECK(state.target.x == domain->bounds.max.x);
	CHECK(state.target.z == domain->bounds.min.z);
	CHECK(state.target.y == 0);
	CHECK(state.yaw == 0);
	CHECK(state.pitch == 30);
	CHECK(sampled_x == Approx(58.226497308).margin(1e-5));
	CHECK(sampled_z == Approx(-11.54700538).margin(1e-5));
	const auto matrices = BuildCameraMatrices(state, *domain);
	REQUIRE(matrices.has_value());
	CHECK(matrices->position.x == sampled_x);
	CHECK(matrices->position.z == sampled_z);
	CHECK(matrices->position.y == 5);
	CHECK(ValidateCameraState(state, *domain));
	CHECK(state.target.x == domain->bounds.max.x);
	state.yaw = 90;
	const auto rotated = LimitStrategyCamera(state, map, [](float, float) -> std::optional<float> { return 0; });
	REQUIRE(rotated.has_value());
	CHECK(rotated->bounds.min.x == Approx(-11.54700538).margin(1e-5));
	CHECK(rotated->bounds.min.z == Approx(-2.886751346).margin(1e-5));
}

TEST_CASE("W06-013 edge and high-ground stress stays finite and recovers to map center")
{
	for (float size : {64.0f, 4096.0f}) {
		for (float aspect : {0.25f, 1.0f, 4.0f}) {
			const CameraDomain map{{{0, 0, 0}, {size, 63.75f, size}}, aspect};
			for (float yaw : {0.0f, 45.0f, 90.0f, 270.0f}) {
				for (float pitch : {20.0f, 55.0f, 85.0f}) {
					for (float fov : {25.0f, 45.0f, 80.0f}) {
						for (float distance : {1.0f, 32.0f, 100000.0f}) {
							for (float ground : {0.0f, 0.4f, 63.75f}) {
								CameraState state;
								state.target = {-1000000, 0, 1000000};
								state.yaw = yaw; state.pitch = pitch; state.fov = fov; state.distance = distance;
								const auto sampler = [ground](float, float) -> std::optional<float> { return ground; };
								const auto domain = LimitStrategyCamera(state, map, sampler);
								REQUIRE(domain.has_value());
								const auto matrices = BuildCameraMatrices(state, *domain);
								REQUIRE(matrices.has_value());
								CHECK(IsFinite(matrices->view_projection));
								CHECK(static_cast<double>(matrices->position.y) >= static_cast<double>(ground) + 0.05);
								CHECK(state.target.x >= domain->bounds.min.x);
								CHECK(state.target.x <= domain->bounds.max.x);
								CHECK(state.target.z >= domain->bounds.min.z);
								CHECK(state.target.z <= domain->bounds.max.z);
								CHECK(state.yaw == yaw);
								CHECK(state.pitch == pitch);
								CHECK(state.fov == fov);
								state.target.x = size * 0.5f; state.target.z = size * 0.5f;
								const auto recovered = LimitStrategyCamera(state, map, sampler);
								REQUIRE(recovered.has_value());
								CHECK(state.target.x == size * 0.5f);
								CHECK(state.target.z == size * 0.5f);
							}
						}
					}
				}
			}
		}
	}
}

TEST_CASE("W06-013 invalid samples and state reject atomically")
{
	const CameraDomain map{{{0, 0, 0}, {64, 63.75f, 64}}, 1};
	CameraState state;
	state.target = {10, 0, 10};
	REQUIRE(ValidateCameraState(state, map));
	const auto before = BuildCameraMatrices(state, map)->view_projection.values;
	for (std::optional<float> sample : {std::optional<float>{}, std::optional<float>{NAN}, std::optional<float>{INFINITY}, std::optional<float>{-1}, std::optional<float>{64}}) {
		CHECK_FALSE(LimitStrategyCamera(state, map, [sample](float, float) { return sample; }));
		CHECK(BuildCameraMatrices(state, map)->view_projection.values == before);
	}
	state.target.x = NAN;
	CHECK_FALSE(LimitStrategyCamera(state, map, [](float, float) -> std::optional<float> { return 0; }));
	CHECK(std::isnan(state.target.x));
	state.target.x = 10;
	state.mode = CameraMode::DebugFreeFly;
	CHECK_FALSE(LimitStrategyCamera(state, map, [](float, float) -> std::optional<float> { return 0; }));
	CHECK(state.mode == CameraMode::DebugFreeFly);
}
