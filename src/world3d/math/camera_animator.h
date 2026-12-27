/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file camera_animator.h Analytic critical damping of strategy target and distance. */

#ifndef WORLD3D_MATH_CAMERA_ANIMATOR_H
#define WORLD3D_MATH_CAMERA_ANIMATOR_H

#include "camera_state.h"

namespace World3D {

class CameraAnimator {
public:
	void Reset() { this->velocity.fill(0); }

	/** 95% unit-step response in 0.25 s; stalls consume at most 0.05 s. Angles are immediate. */
	bool Advance(CameraState &state, CameraState desired, const CameraDomain &domain, double elapsed, bool enabled = true)
	{
		if (!std::isfinite(elapsed) || elapsed < 0 || state.mode != CameraMode::Strategy || desired.mode != CameraMode::Strategy) return false;
		CameraState current = state;
		if (!ValidateCameraState(current, domain) || !ValidateCameraState(desired, domain)) return false;
		if (!enabled) { state = desired; this->Reset(); return true; }
		constexpr double omega = 4.743864518390578 / 0.25;
		const double dt = std::min(elapsed, 0.05);
		const double decay = std::exp(-omega * dt);
		const std::array<double, 4> from{current.target.x, current.target.y, current.target.z, current.distance};
		const std::array<double, 4> to{desired.target.x, desired.target.y, desired.target.z, desired.distance};
		auto next_velocity = this->velocity;
		std::array<float, 4> position{};
		for (size_t i = 0; i < 4; ++i) {
			const double offset = from[i] - to[i];
			const double change = (next_velocity[i] + omega * offset) * dt;
			const double next = to[i] + (offset + change) * decay;
			next_velocity[i] = (next_velocity[i] - omega * change) * decay;
			// Reversing a target must not let residual velocity overshoot either endpoint.
			const double bounded = std::clamp(next, std::min(from[i], to[i]), std::max(from[i], to[i]));
			if (bounded != next) next_velocity[i] = 0;
			position[i] = static_cast<float>(bounded);
		}
		desired.target = {position[0], position[1], position[2]};
		desired.distance = position[3];
		if (!ValidateCameraState(desired, domain)) return false;
		state = desired;
		this->velocity = next_velocity;
		return true;
	}

private:
	std::array<double, 4> velocity{};
};

} // namespace World3D

#endif /* WORLD3D_MATH_CAMERA_ANIMATOR_H */
