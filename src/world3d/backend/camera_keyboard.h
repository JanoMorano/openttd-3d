/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file camera_keyboard.h GUI-first strategy bindings with delta-time movement. */

#ifndef WORLD3D_BACKEND_CAMERA_KEYBOARD_H
#define WORLD3D_BACKEND_CAMERA_KEYBOARD_H

#include "camera_rotate.h"
#include "keyboard_router.h"
#include <array>

namespace World3D::Backend {

class CameraKeyboardController {
public:
	bool KeyDown(CameraState &state, const CameraDomain &domain, KeyPress key, bool shift, bool repeat, const KeyboardFocus &focus)
	{
		if (!Eligible(focus) || !shift || key.ctrl || key.cmd || key.alt) { this->Cancel(); return false; }
		const int index = Index(key.character);
		if (index < 0) return false;
		key.camera_control = true;
		if (this->router.Route(key, focus) != KeyConsumer::CameraShortcut) { this->held[index] = false; return false; }
		if (state.mode != CameraMode::Strategy) { this->Cancel(); return false; }
		CameraState candidate = state;
		if (!ValidateCameraState(candidate, domain) || (repeat && !this->held[index])) return false;
		if (index >= 4 && !repeat && !this->held[index]) {
			if (!RotateCameraSteps(candidate, domain, index == 4 ? 1 : -1, 0)) return false;
			state = candidate;
		}
		this->held[index] = true;
		return true;
	}

	void KeyUp(char32_t character)
	{
		const int index = Index(character);
		if (index >= 0) this->held[index] = false;
	}

	void Cancel() { this->held.fill(false); }
	uint8_t HeldMask() const
	{
		uint8_t mask = 0;
		for (size_t i = 0; i < this->held.size(); ++i) if (this->held[i]) mask |= uint8_t(1u << i);
		return mask;
	}

	/** Caller supplies current focus/Shift, so a lost key-up cannot leave navigation active. */
	bool Advance(CameraState &state, const CameraDomain &domain, double dt, bool shift, const KeyboardFocus &focus)
	{
		if (!Eligible(focus) || !shift || state.mode != CameraMode::Strategy) { this->Cancel(); return false; }
		if (!std::isfinite(dt) || dt <= 0) return false;
		const int forward = static_cast<int>(this->held[0]) - this->held[2];
		const int right = static_cast<int>(this->held[3]) - this->held[1];
		const int rotation = static_cast<int>(this->held[4]) - this->held[5];
		if (forward == 0 && right == 0 && rotation == 0) return false;
		CameraState candidate = state;
		if (!ValidateCameraState(candidate, domain)) return false;
		const double yaw = candidate.yaw * (3.14159265358979323846 / 180.0);
		const double length = std::hypot(forward, right);
		if (length > 0) {
			const double movement = 0.5 * candidate.distance * dt / length;
			candidate.target.x = static_cast<float>(candidate.target.x + (forward * std::cos(yaw) + right * std::sin(yaw)) * movement);
			candidate.target.z = static_cast<float>(candidate.target.z + (forward * std::sin(yaw) - right * std::cos(yaw)) * movement);
		}
		if (!RotateCameraDegrees(candidate, domain, rotation * 30.0 * dt, 0)) return false;
		state = candidate;
		return true;
	}

private:
	static bool Eligible(const KeyboardFocus &focus) { return focus.viewport_active && !focus.edit_box_focused && !focus.modal_open; }
	static int Index(char32_t character)
	{
		if (character >= U'a' && character <= U'z') character -= U'a' - U'A';
		constexpr std::array<char32_t, 6> keys{U'W', U'A', U'S', U'D', U'Q', U'E'};
		for (int i = 0; i < 6; ++i) if (keys[i] == character) return i;
		return -1;
	}

	KeyboardRouter router;
	std::array<bool, 6> held{};
};

} // namespace World3D::Backend

#endif /* WORLD3D_BACKEND_CAMERA_KEYBOARD_H */
