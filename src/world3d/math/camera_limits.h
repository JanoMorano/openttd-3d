/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file camera_limits.h Finite target-plane apron and strategy eye/ground clearance. */

#ifndef WORLD3D_MATH_CAMERA_LIMITS_H
#define WORLD3D_MATH_CAMERA_LIMITS_H

#include "camera_matrices.h"

namespace World3D {

/**
 * SampleGround(x,z) returns optional world height within map height bounds.
 * Return the apron domain for subsequent validation/projection; never feed it
 * back as the base map. Invalid inputs/samples leave the state unchanged.
 */
template <typename SampleGround>
std::optional<CameraDomain> LimitStrategyCamera(CameraState &state, const CameraDomain &map, SampleGround sample_ground)
{
	if (state.mode != CameraMode::Strategy) return std::nullopt;
	CameraState candidate = state;
	if (!ValidateCameraState(candidate, map)) return std::nullopt;
	auto camera = BuildCameraMatrices(candidate, map);
	if (!camera) return std::nullopt;
	const double half_height = candidate.distance * std::tan(candidate.fov * (3.14159265358979323846 / 360.0));
	const double half_width = half_height * map.aspect;
	const double apron_x = std::abs(camera->view.values[0]) * half_width + std::abs(camera->view.values[1]) * half_height;
	const double apron_z = std::abs(camera->view.values[8]) * half_width + std::abs(camera->view.values[9]) * half_height;
	CameraDomain domain = map;
	domain.bounds.min.x = static_cast<float>(map.bounds.min.x - apron_x);
	domain.bounds.max.x = static_cast<float>(map.bounds.max.x + apron_x);
	domain.bounds.min.z = static_cast<float>(map.bounds.min.z - apron_z);
	domain.bounds.max.z = static_cast<float>(map.bounds.max.z + apron_z);
	// Initial map validation normalizes parameters, but must not discard the requested apron position.
	candidate.target.x = state.target.x;
	candidate.target.z = state.target.z;
	if (!ValidateCameraState(candidate, domain)) return std::nullopt;
	camera = BuildCameraMatrices(candidate, domain);
	if (!camera) return std::nullopt;
	const auto ground = sample_ground(camera->position.x, camera->position.z);
	if (!ground || !std::isfinite(*ground) || *ground < map.bounds.min.y || *ground > map.bounds.max.y) return std::nullopt;
	const double clearance = static_cast<double>(*ground) + 0.05;
	if (camera->position.y < clearance) {
		// Round the desired eye and pivot upwards; a float round-down must not violate clearance.
		const float eye_y = std::nextafter(static_cast<float>(clearance), std::numeric_limits<float>::infinity());
		const double target_y = eye_y - static_cast<double>(camera->view.values[6]) * candidate.distance;
		float rounded = static_cast<float>(target_y);
		if (rounded < target_y) rounded = std::nextafter(rounded, std::numeric_limits<float>::infinity());
		candidate.target.y = std::max(candidate.target.y, rounded);
		if (!ValidateCameraState(candidate, domain)) return std::nullopt;
		camera = BuildCameraMatrices(candidate, domain);
		if (!camera || camera->position.y < clearance) return std::nullopt;
	}
	state = candidate;
	return domain;
}

} // namespace World3D

#endif /* WORLD3D_MATH_CAMERA_LIMITS_H */
