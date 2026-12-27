/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file input_capture.h Renderer-neutral World3D pointer-capture state. */

#ifndef WORLD3D_INPUT_CAPTURE_H
#define WORLD3D_INPUT_CAPTURE_H

#include <cstdint>

namespace World3D {

enum class InputCaptureEvent : uint8_t {
	DragEnd,
	FocusLost,
	Escape,
	ModeExit,
	RendererFailure,
	Shutdown,
};

class InputCaptureState {
public:
	bool ArmViewportDrag(bool mode_active, bool dispatcher_consumed)
	{
		if (!mode_active || dispatcher_consumed || this->armed) return false;
		this->armed = true;
		return true;
	}

	bool BeginViewportDrag(bool mode_active, bool has_drag_motion)
	{
		if (!mode_active || !has_drag_motion || !this->armed || this->captured) return false;
		this->captured = true;
		return true;
	}

	/** Returns true only when a drag arm/capture state is released. */
	bool Release([[maybe_unused]] InputCaptureEvent event)
	{
		if (!this->armed) return false;
		this->armed = false;
		this->captured = false;
		return true;
	}

	bool IsCaptured() const { return this->captured; }

private:
	bool armed = false;
	bool captured = false;
};

} // namespace World3D

#endif /* WORLD3D_INPUT_CAPTURE_H */
