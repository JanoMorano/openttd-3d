/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_CAMERA_CONTROLLER_H
#define WORLD3D_FRONTEND_CAMERA_CONTROLLER_H
#include "contracts.h"
#include "../ui/input.h"
#include "../backend/camera_keyboard.h"
#include "../backend/camera_pan.h"
#include "../backend/camera_zoom.h"
namespace World3D::Frontend {
enum class CameraIntent { None, ReturnMenu };
/** Owns strategy navigation only; accepts events already routed through voxel UI. */
class CameraController {
public:
	bool Start(CameraState, CameraDomain, Backend::SurfaceExtent);
	bool Resize(Backend::SurfaceExtent);
	CameraIntent Input(const UI::UiInputResult &);
	bool Advance(double seconds, bool shift, bool focused);
	void Cancel();
	std::optional<CameraFrame> Frame(uint64_t generation) const;
	const CameraState &State() const { return this->state; }
	bool Captured() const { return this->capture.IsHeld(); }
private:
	CameraState state;
	CameraDomain domain;
	Backend::SurfaceExtent extent;
	Backend::PointerCaptureController capture;
	Backend::CameraPanController pan;
	Backend::CameraRotateController rotate;
	Backend::CameraKeyboardController keyboard;
	UI::UiButton drag = UI::UiButton::None;
	double wheel_remainder = 0;
	bool ready = false;
};
}
#endif
