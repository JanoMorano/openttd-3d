/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file camera_rotate.h Strategy rotation through GUI-first routing and exclusive capture. */

#ifndef WORLD3D_BACKEND_CAMERA_ROTATE_H
#define WORLD3D_BACKEND_CAMERA_ROTATE_H

#include "capture_controller.h"
#include "coordinates.h"
#include "pointer_router.h"
#include "../math/camera_state.h"

namespace World3D::Backend {

/** Angles are degrees; reject invalid inputs without mutating the caller. */
inline bool RotateCameraDegrees(CameraState &state, const CameraDomain &domain, double yaw, double pitch)
{
	if (!std::isfinite(yaw) || !std::isfinite(pitch) || state.mode != CameraMode::Strategy) return false;
	CameraState candidate = state;
	if (!ValidateCameraState(candidate, domain)) return false;
	candidate.yaw = static_cast<float>(std::fmod(candidate.yaw + yaw, 360.0));
	candidate.pitch = static_cast<float>(std::clamp(candidate.pitch + pitch, 20.0, 85.0));
	if (!ValidateCameraState(candidate, domain)) return false;
	state = candidate;
	return true;
}

inline bool RotateCameraSteps(CameraState &state, const CameraDomain &domain, int yaw_steps, int pitch_steps)
{
	return RotateCameraDegrees(state, domain, 5.0 * yaw_steps, 5.0 * pitch_steps);
}

class CameraRotateController {
public:
	/** rotate_binding is the caller's right-button or configured binding match. */
	bool Begin(CameraState state, const CameraDomain &domain, const SurfaceExtent &extent, LogicalPoint point, PointerRoute route, bool rotate_binding, PointerCaptureController &capture)
	{
		if (!this->OwnsCapture(capture)) this->active = false;
		if (this->active || !rotate_binding || route.consumer != PointerConsumer::World || !capture.CanAcquire(CaptureOwner::Camera)) return false;
		if (!extent.IsValid() || !std::isfinite(point.x) || !std::isfinite(point.y)) return false;
		if (state.mode != CameraMode::Strategy || !ValidateCameraState(state, domain)) return false;
		if (!capture.Acquire(CaptureOwner::Camera).IsOk()) return false;
		this->start = state;
		this->anchor = point;
		this->extent = extent;
		this->capture_generation = capture.Acquired();
		this->active = true;
		return true;
	}

	/** Absolute logical position avoids accumulated frame errors and HiDPI sensitivity changes. */
	bool Update(CameraState &state, const CameraDomain &domain, const SurfaceExtent &extent, LogicalPoint point, PointerCaptureController &capture)
	{
		if (!this->OwnsCapture(capture)) { this->active = false; return false; }
		if (extent != this->extent) { this->End(capture); return false; }
		CameraState candidate = this->start;
		if (!RotateCameraDegrees(candidate, domain, (this->anchor.x - point.x) * 0.25, (this->anchor.y - point.y) * 0.25)) return false;
		state = candidate;
		return true;
	}

	void End(PointerCaptureController &capture)
	{
		if (this->OwnsCapture(capture)) capture.Release(CaptureOwner::Camera, CaptureRelease::Finished);
		this->active = false;
	}

private:
	bool OwnsCapture(const PointerCaptureController &capture) const
	{
		return this->active && capture.Owner() == CaptureOwner::Camera && capture.Acquired() == this->capture_generation;
	}

	CameraState start;
	LogicalPoint anchor;
	SurfaceExtent extent;
	uint64_t capture_generation = 0;
	bool active = false;
};

} // namespace World3D::Backend

#endif /* WORLD3D_BACKEND_CAMERA_ROTATE_H */
