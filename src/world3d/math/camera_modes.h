/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file camera_modes.h Debug-only free-fly with an exact strategy snapshot. */

#ifndef WORLD3D_MATH_CAMERA_MODES_H
#define WORLD3D_MATH_CAMERA_MODES_H

#include "camera_state.h"

namespace World3D {

class CameraModeController {
public:
	bool SetFreeFly(CameraState &state, bool enabled)
	{
#ifdef NDEBUG
		if (enabled) return false;
#else
		if (enabled) {
			if (this->saved_strategy) return true;
			if (state.mode != CameraMode::Strategy) return false;
			this->saved_strategy = state;
			state.mode = CameraMode::DebugFreeFly;
			return true;
		}
#endif
		if (this->saved_strategy) state = *this->saved_strategy;
		this->saved_strategy.reset();
		return true;
	}

private:
	std::optional<CameraState> saved_strategy;
};

} // namespace World3D

#endif /* WORLD3D_MATH_CAMERA_MODES_H */
