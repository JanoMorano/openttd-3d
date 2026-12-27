/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file camera_navigation.h Fit object bounds without changing strategy orbit angles. */

#ifndef WORLD3D_MATH_CAMERA_NAVIGATION_H
#define WORLD3D_MATH_CAMERA_NAVIGATION_H

#include "camera_matrices.h"

namespace World3D {

/** Fit all corners into the central 1/1.1 of the viewport; reject without mutation. */
inline bool CenterCameraOnBounds(CameraState &state, const CameraDomain &domain, std::optional<Bounds3> bounds)
{
	if (!bounds || !IsFinite(*bounds) || state.mode != CameraMode::Strategy) return false;
	if (bounds->min.x > bounds->max.x || bounds->min.y > bounds->max.y || bounds->min.z > bounds->max.z) return false;
	CameraState desired = state;
	if (!ValidateCameraState(desired, domain)) return false;
	desired.target = {
		static_cast<float>((static_cast<double>(bounds->min.x) + bounds->max.x) * 0.5),
		static_cast<float>((static_cast<double>(bounds->min.y) + bounds->max.y) * 0.5),
		static_cast<float>((static_cast<double>(bounds->min.z) + bounds->max.z) * 0.5),
	};
	if (!ValidateCameraState(desired, domain)) return false;
	const auto matrices = BuildCameraMatrices(desired, domain);
	if (!matrices) return false;
	const double vertical = std::tan(desired.fov * (3.14159265358979323846 / 360.0));
	const double horizontal = vertical * domain.aspect;
	double distance = 1;
	for (float x : {bounds->min.x, bounds->max.x}) {
		for (float y : {bounds->min.y, bounds->max.y}) {
			for (float z : {bounds->min.z, bounds->max.z}) {
				const std::array<double, 3> offset{x - static_cast<double>(desired.target.x), y - static_cast<double>(desired.target.y), z - static_cast<double>(desired.target.z)};
				std::array<double, 3> local{};
				for (int row = 0; row < 3; ++row) {
					for (int col = 0; col < 3; ++col) local[row] += matrices->view.values[col * 4 + row] * offset[col];
				}
				// View Z is backwards; forward depth of each corner is distance - local.z.
				distance = std::max({distance, 1.1 * std::abs(local[0]) / horizontal + local[2], 1.1 * std::abs(local[1]) / vertical + local[2], desired.near_plane + local[2]});
			}
		}
	}
	if (!std::isfinite(distance) || distance > std::numeric_limits<float>::max()) return false;
	desired.distance = static_cast<float>(distance);
	const float required = desired.distance;
	if (!ValidateCameraState(desired, domain) || desired.distance < required) return false;
	state = desired;
	return true;
}

} // namespace World3D

#endif /* WORLD3D_MATH_CAMERA_NAVIGATION_H */
