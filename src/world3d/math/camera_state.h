/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file camera_state.h Renderer-neutral strategy camera state and domain validation. */

#ifndef WORLD3D_MATH_CAMERA_STATE_H
#define WORLD3D_MATH_CAMERA_STATE_H

#include "types.h"
#include <algorithm>
#include <limits>
#include <optional>

namespace World3D {

enum class CameraMode { Strategy, DebugFreeFly };

inline constexpr float CAMERA_MIN_PITCH = 20;
inline constexpr float CAMERA_MAX_PITCH = 85;
inline constexpr float CAMERA_MIN_FOV = 25;
inline constexpr float CAMERA_MAX_FOV = 80;

struct CameraDomain {
	Bounds3 bounds;
	float aspect = 1;
};

struct CameraState {
	Vec3 target;
	float yaw = 225; ///< From the south, like the original map.
	float pitch = 55;
	float distance = 32;
	float fov = 45;
	float near_plane = 0.05f;
	float far_plane = 1;
	CameraMode mode = CameraMode::Strategy;
};

/** Reject invalid inputs without mutation; finite out-of-range state is clamped. Angles are degrees. */
inline bool ValidateCameraState(CameraState &state, const CameraDomain &domain)
{
	if (!IsFinite(state.target) || !IsFinite(domain.bounds) || !std::isfinite(domain.aspect) || domain.aspect <= 0) return false;
	for (float value : {state.yaw, state.pitch, state.distance, state.fov, state.near_plane, state.far_plane}) {
		if (!std::isfinite(value)) return false;
	}
	if (state.mode != CameraMode::Strategy && state.mode != CameraMode::DebugFreeFly) return false;
	const auto &bounds = domain.bounds;
	if (bounds.min.x > bounds.max.x || bounds.min.y > bounds.max.y || bounds.min.z > bounds.max.z) return false;

	CameraState candidate = state;
	candidate.target = {std::clamp(state.target.x, bounds.min.x, bounds.max.x), std::clamp(state.target.y, bounds.min.y, bounds.max.y), std::clamp(state.target.z, bounds.min.z, bounds.max.z)};
	double yaw = std::fmod(static_cast<double>(state.yaw), 360.0);
	if (yaw < 0) yaw += 360;
	candidate.yaw = static_cast<float>(yaw);
	if (candidate.yaw >= 360) candidate.yaw = 0;
	candidate.pitch = std::clamp(state.pitch, CAMERA_MIN_PITCH, CAMERA_MAX_PITCH);
	candidate.fov = std::clamp(state.fov, CAMERA_MIN_FOV, CAMERA_MAX_FOV);
	const double diagonal = std::hypot(static_cast<double>(bounds.max.x) - bounds.min.x, static_cast<double>(bounds.max.y) - bounds.min.y, static_cast<double>(bounds.max.z) - bounds.min.z);
	const double vertical_half_fov = candidate.fov * (3.14159265358979323846 / 360.0);
	const double half_fov = std::min(vertical_half_fov, std::atan(std::tan(vertical_half_fov) * domain.aspect));
	const double max_distance = std::max(1.0, diagonal * 0.5 / std::sin(half_fov));
	if (!std::isfinite(max_distance) || max_distance > std::numeric_limits<float>::max()) return false;
	candidate.distance = std::clamp(state.distance, 1.0f, static_cast<float>(max_distance));
	candidate.near_plane = 0.05f;
	const double far_plane = candidate.distance + diagonal + candidate.near_plane;
	if (!std::isfinite(far_plane) || far_plane > std::numeric_limits<float>::max()) return false;
	candidate.far_plane = static_cast<float>(far_plane);
	if (candidate.far_plane <= candidate.distance) return false;
	state = candidate;
	return true;
}

/** Approved defaults, centred in the supplied map domain. */
inline std::optional<CameraState> InitialCameraState(const CameraDomain &domain)
{
	CameraState state;
	state.target = {
		static_cast<float>((static_cast<double>(domain.bounds.min.x) + domain.bounds.max.x) * 0.5),
		static_cast<float>((static_cast<double>(domain.bounds.min.y) + domain.bounds.max.y) * 0.5),
		static_cast<float>((static_cast<double>(domain.bounds.min.z) + domain.bounds.max.z) * 0.5),
	};
	if (!ValidateCameraState(state, domain)) return std::nullopt;
	return state;
}

} // namespace World3D

#endif /* WORLD3D_MATH_CAMERA_STATE_H */
