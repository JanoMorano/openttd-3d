/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d.h Public entry points for the optional voxel-world presentation. */

#ifndef WORLD3D_H
#define WORLD3D_H

#include <string>
#include <string_view>
#include "math/camera_state.h"
#include "math/camera_matrices.h"
#include "backend/coordinates.h"
#include "backend/pointer_router.h"
#include "backend/keyboard_router.h"
#include "backend/capture_controller.h"
#include "../town_type.h"
#include "../station_type.h"
#include "../vehicle_type.h"

struct IniLoadFile;
struct IniFile;

namespace World3D {

/**
 * Report whether the World3D skeleton was included in this build.
 * @return True for builds that compile the World3D module.
 */
bool IsCompiled();
bool IsActive();
bool IsDebugFreeFly();
bool SetDebugFreeFly(bool enabled);
bool IsRendererAvailable();
bool IsMouseCaptured();
void SetRendererAvailable(bool available);
/** Restore a previously requested active state after the renderer was recreated. */
bool RestoreActiveAfterRendererRecreation(bool requested_active);
/** Atomically leave World3D for Classic after a renderer resource failure. */
void ReportRendererFailure(std::string_view resource);
std::string GetLastRendererFailure();
bool HandleKeypress(uint16_t keycode);
bool HandleBookmarkKeypress(uint16_t keycode, float aspect, bool gui_consumed);
void LoadCameraBookmarks(const IniLoadFile &ini);
void SaveCameraBookmarks(IniFile &ini);
bool ArmViewportDrag(bool dispatcher_consumed);
bool BeginViewportDrag(bool has_drag_motion);
bool EndViewportDrag();
void ReleaseInputCapture();
bool HandleMouseMovement(int delta_x, int delta_y);
/** The camera's position, for diagnostics and the desktop smoke (W05-020). */
void CameraPosition(float &x, float &y, float &z);
/** The camera's orientation, for the same reasons. */
void CameraOrientation(float &yaw, float &pitch);
/** Current strategy state (or map-centred defaults); aspect is the actual viewport ratio. */
std::optional<CameraState> GetStrategyCameraState(float aspect);
enum class StrategyPointerAction { PanBegin, RotateBegin, Drag, End, Wheel };
struct StrategyViewport {
	Backend::SurfaceExtent extent;
	Backend::OverlayRect logical;
	uint64_t generation = 0;
};
struct StrategyFrameCamera {
	CameraState camera;
	Vec3 position;
	StrategyViewport viewport;
	CameraMatrices matrices;
};
std::optional<StrategyFrameCamera> GetStrategyFrameCamera(const StrategyViewport &viewport);
uint8_t GetStrategyHeldKeys();
std::optional<StrategyViewport> GetNativeStrategyViewport();
Backend::KeyboardFocus GetStrategyKeyboardFocus();
/** Read-only observation of the one existing capture owner. */
Backend::PointerCaptureController GetStrategyCapture(uint64_t &lifecycle_revision);
bool HandleNativeStrategyPointer(StrategyPointerAction action, Backend::DrawablePoint point, int notches = 0);
/** One step of the zoom buttons and hotkeys, about the middle of the view. @return Whether the camera moved. */
bool ZoomStrategyStep(bool in);
bool HandleStrategyPointer(StrategyPointerAction action, Backend::LogicalPoint window_point, const StrategyViewport &viewport, Backend::PointerRoute route, int notches = 0);
bool HandleStrategyKeyDown(Backend::KeyPress key, bool shift, bool repeat, const Backend::KeyboardFocus &focus, const StrategyViewport &viewport);
void HandleStrategyKeyUp(char32_t character);
void CancelStrategyNavigation();
double AdvanceStrategyNavigation(double elapsed, bool shift, const Backend::KeyboardFocus &focus, const StrategyViewport &viewport);
std::optional<CameraState> GetStrategyPresentationCamera(float aspect);
bool CenterOnOpenTTDPosition(int x, int y, int z, float aspect);
bool CenterOnTown(TownID id, float aspect);
bool CenterOnStation(StationID id, float aspect);
bool CenterOnVehicle(VehicleID id, float aspect);
void Update();
void Invalidate();
void MarkTileDirty(uint32_t x, uint32_t y);

} // namespace World3D

#endif /* WORLD3D_H */
