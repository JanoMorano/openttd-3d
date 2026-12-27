/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file camera_zoom.h Cursor-anchored strategy wheel zoom. */

#ifndef WORLD3D_BACKEND_CAMERA_ZOOM_H
#define WORLD3D_BACKEND_CAMERA_ZOOM_H

#include "screen_ray.h"

namespace World3D::Backend {

/** Positive notches zoom in. Caller must first route the wheel to the world. */
inline bool ZoomCamera(CameraState &state, const CameraDomain &domain, const SurfaceExtent &extent, LogicalPoint point, int notches)
{
	if (!extent.IsValid() || !std::isfinite(point.x) || !std::isfinite(point.y) || state.mode != CameraMode::Strategy) return false;
	CameraState candidate = state;
	if (!ValidateCameraState(candidate, domain)) return false;
	const auto ground_hit = [&](const CameraState &camera) -> std::optional<Vec3> {
		const auto matrices = BuildCameraMatrices(camera, domain);
		if (!matrices.has_value()) return std::nullopt;
		const auto ray = ScreenPointToRay(*matrices, point, extent);
		if (!ray.has_value() || ray->direction.y >= 0) return std::nullopt;
		const double t = -static_cast<double>(ray->origin.y) / ray->direction.y;
		if (!std::isfinite(t) || t < 0) return std::nullopt;
		const Vec3 hit{static_cast<float>(ray->origin.x + t * ray->direction.x), 0, static_cast<float>(ray->origin.z + t * ray->direction.z)};
		return IsFinite(hit) ? std::optional<Vec3>{hit} : std::nullopt;
	};
	const auto anchor = ground_hit(candidate);
	const double distance = candidate.distance * std::pow(0.9, notches);
	candidate.distance = static_cast<float>(std::clamp(distance, 1.0, static_cast<double>(std::numeric_limits<float>::max())));
	if (!ValidateCameraState(candidate, domain)) return false;
	if (anchor.has_value()) {
		if (const auto hit = ground_hit(candidate); hit.has_value()) {
			candidate.target.x += anchor->x - hit->x;
			candidate.target.z += anchor->z - hit->z;
			if (!ValidateCameraState(candidate, domain)) return false;
		}
	}
	state = candidate;
	return true;
}

} // namespace World3D::Backend

#endif /* WORLD3D_BACKEND_CAMERA_ZOOM_H */
