/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file camera_pan.h Ground-anchored pan with GUI-first route and exclusive capture. */

#ifndef WORLD3D_BACKEND_CAMERA_PAN_H
#define WORLD3D_BACKEND_CAMERA_PAN_H

#include "capture_controller.h"
#include "pointer_router.h"
#include "screen_ray.h"

namespace World3D::Backend {

class CameraPanController {
public:
	/** pan_binding is the caller's middle-button or configured binding match. */
	bool Begin(CameraState state, const CameraDomain &domain, const SurfaceExtent &extent, LogicalPoint point, PointerRoute route, bool pan_binding, PointerCaptureController &capture)
	{
		if (!this->OwnsCapture(capture)) this->active = false;
		if (this->active || !pan_binding || route.consumer != PointerConsumer::World || !capture.CanAcquire(CaptureOwner::Camera)) return false;
		if (state.mode != CameraMode::Strategy || !ValidateCameraState(state, domain)) return false;
		const auto hit = GroundHit(state, domain, extent, point);
		if (!hit.has_value() || !capture.Acquire(CaptureOwner::Camera).IsOk()) return false;
		this->start = state;
		this->anchor = *hit;
		this->extent = extent;
		this->capture_generation = capture.Acquired();
		this->active = true;
		return true;
	}

	/** Absolute drag position; movement derives from the start, not accumulated frame errors. */
	bool Update(CameraState &state, const CameraDomain &domain, const SurfaceExtent &extent, LogicalPoint point, PointerCaptureController &capture)
	{
		if (!this->OwnsCapture(capture)) { this->active = false; return false; }
		if (extent != this->extent) { this->End(capture); return false; }
		const auto hit = GroundHit(this->start, domain, extent, point);
		if (!hit.has_value()) return false;
		CameraState candidate = this->start;
		candidate.target.x += this->anchor.x - hit->x;
		candidate.target.z += this->anchor.z - hit->z;
		if (!ValidateCameraState(candidate, domain)) return false;
		state = candidate;
		return true;
	}

	void End(PointerCaptureController &capture)
	{
		if (this->OwnsCapture(capture)) capture.Release(CaptureOwner::Camera, CaptureRelease::Finished);
		this->active = false;
	}

private:
	static std::optional<Vec3> GroundHit(const CameraState &state, const CameraDomain &domain, const SurfaceExtent &extent, LogicalPoint point)
	{
		if (!extent.IsValid()) return std::nullopt;
		const auto matrices = BuildCameraMatrices(state, domain);
		if (!matrices.has_value()) return std::nullopt;
		const auto ray = ScreenPositionToRay(*matrices, extent.logical_width, extent.logical_height, point.x, point.y);
		if (!ray.has_value() || ray->direction.y >= 0) return std::nullopt;
		const double t = -static_cast<double>(ray->origin.y) / ray->direction.y;
		if (!std::isfinite(t) || t < 0) return std::nullopt;
		const Vec3 hit{static_cast<float>(ray->origin.x + t * ray->direction.x), 0, static_cast<float>(ray->origin.z + t * ray->direction.z)};
		return IsFinite(hit) ? std::optional<Vec3>{hit} : std::nullopt;
	}

	bool OwnsCapture(const PointerCaptureController &capture) const
	{
		return this->active && capture.Owner() == CaptureOwner::Camera && capture.Acquired() == this->capture_generation;
	}

	CameraState start;
	Vec3 anchor;
	SurfaceExtent extent;
	uint64_t capture_generation = 0;
	bool active = false;
};

} // namespace World3D::Backend

#endif /* WORLD3D_BACKEND_CAMERA_PAN_H */
