/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d.cpp World3D mode, camera, and immutable scene controller. */

#include "../stdafx.h"
#include "world3d.h"
#include "frontend/render_guard.h"
#include "frontend/launch_profile.h"
#if defined(WITH_WORLD3D_ENGINE)
#include "../video/cocoa/world3d_cocoa_view_adapter.h"
#include "../video/cocoa/world3d_cocoa_surface.h"
#if defined(__APPLE__)
#include "../video/cocoa/world3d_lifecycle_focus_probe.h"
#include "../video/cocoa/world3d_desktop_interaction_probe.h"
#endif
#endif

#include "adapter.h"
#include "camera.h"
#include "coordinate.h"
#include "chunk_cache.h"
#include "snapshot/tile_dirty_events.h"
#include "snapshot/openttd_snapshot_runtime.h"
#include "input_capture.h"
#include "viewport_eligibility.h"
#include "render_data.h"
#include "math/camera_navigation.h"
#include "picking/vehicle_inspection.h"
#include "picking/selection_focus.h"
#include "math/camera_bookmarks.h"
#include "math/camera_modes.h"
#include "math/camera_animator.h"
#include "math/camera_limits.h"
#include "backend/camera_pan.h"
#include "backend/camera_rotate.h"
#include "backend/camera_zoom.h"
#include "backend/camera_keyboard.h"

#include "../gfx_type.h"
#include "../settings_internal.h"
#include "../timer/timer_game_tick.h"
#include "../town.h"
#include "../station_base.h"
#include "../vehicle_base.h"
#include "../landscape.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../viewport_type.h"
#include "../viewport_func.h"
#include "../progress.h"
#include "../openttd.h"
#include "../video/video_driver.hpp"
#include "../command_func.h"
#include "../misc_cmd.h"
#include "../error.h"
#include "../strings_func.h"
#include "../table/strings.h"

#include "../safeguards.h"

namespace World3D {

static std::mutex _world_mutex;
static OpenTTDMapAdapter _map_adapter;
static ChunkCache _chunk_cache;
static Snapshot::TileDirtyEvents _tile_dirty_events;
static Camera _camera;
static std::optional<CameraState> _strategy_camera;
static std::optional<CameraState> _presented_camera;
static std::optional<StrategyViewport> _strategy_viewport;
static Backend::PointerCaptureController _strategy_capture;
static uint64_t _strategy_input_lifecycle=0;
static Backend::CameraPanController _strategy_pan;
static Backend::CameraRotateController _strategy_rotate;
static Backend::CameraKeyboardController _strategy_keyboard;
static CameraAnimator _strategy_animator;
static StrategyPointerAction _strategy_gesture = StrategyPointerAction::End;
static bool _strategy_shift_held = false;
static std::optional<RenderObjectKey> _strategy_follow;
static uint64_t _strategy_follow_epoch=0;
bool FollowVehicle(uint32_t id) {
	std::lock_guard lock(_world_mutex);
	if(id==UINT32_MAX) {_strategy_follow.reset();return true;}
	if(!IsActive())return false;
	const auto *vehicle=Vehicle::GetIfValid(VehicleID{id});
	if(!vehicle || vehicle->type>=VehicleType::CompanyEnd || !vehicle->First()->IsPrimaryVehicle())return false;
	const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Vehicle,vehicle->First()->index.base());
	const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;
	if(!key.IsValid() || !epoch)return false;
	_strategy_follow=key;_strategy_follow_epoch=epoch;return true;
}
std::optional<RenderObjectKey> FollowedVehicle() {std::lock_guard lock(_world_mutex);return _strategy_follow;}
static CameraModeController _camera_modes;
static std::shared_ptr<const SceneSnapshot> _scene;
static std::atomic<bool> _active = false;
static std::atomic<bool> _renderer_available = false;
static InputCaptureState _input_capture;
static std::string _last_renderer_failure;
static bool _camera_initialized = false;
static uint64_t _revision = 0;
static TimerGameTick::TickCounter _motion_tick = std::numeric_limits<TimerGameTick::TickCounter>::max();
static std::vector<MovingObjectSample> _previous_moving;
static std::vector<MovingObjectSample> _current_moving;
static std::chrono::steady_clock::time_point _motion_tick_time;
#ifndef NDEBUG
static uint8_t _hash_verification_counter = 0;
#endif

bool IsCompiled()
{
	return true;
}

bool IsActive() { return _active.load(); }
bool IsDebugFreeFly()
{
#ifndef NDEBUG
	return _active.load() && _settings_client.gui.world3d_debug_freefly;
#else
	return false;
#endif
}
bool IsRendererAvailable() { return _renderer_available.load(); }
bool IsMouseCaptured() { return _input_capture.IsCaptured() || _strategy_capture.IsHeld(); }
Backend::PointerCaptureController GetStrategyCapture(uint64_t &lifecycle_revision) {std::lock_guard lock(_world_mutex);lifecycle_revision=_strategy_input_lifecycle;return _strategy_capture;}

static void CancelStrategyNavigationLocked()
{
	++_strategy_input_lifecycle;
	_strategy_follow.reset();
	_strategy_pan.End(_strategy_capture);
	_strategy_rotate.End(_strategy_capture);
	_strategy_capture.FocusLost();
	_strategy_keyboard.Cancel();
	_strategy_animator.Reset();
	_strategy_gesture = StrategyPointerAction::End;
	_strategy_shift_held = false;
	_strategy_viewport.reset();
}

void CancelStrategyNavigation()
{
	std::lock_guard lock(_world_mutex);
	CancelStrategyNavigationLocked();
}

void SetRendererAvailable(bool available)
{
	_renderer_available.store(available);
	if (!available) {
		CancelStrategyNavigation();
		_active.store(false);
		_input_capture.Release(InputCaptureEvent::RendererFailure);
	}
}

bool RestoreActiveAfterRendererRecreation(bool requested_active)
{
	if (!requested_active) return true;
	if (!_renderer_available.load() || _map_adapter.Width() == 0 || _map_adapter.Height() == 0) return false;
	_active.store(true);
	Update();
	return true;
}

void ReportRendererFailure(std::string_view resource)
{
	std::lock_guard lock(_world_mutex);
	const TimerGameTick::TickCounter tick_before = TimerGameTick::counter;
	CancelStrategyNavigationLocked();
	_active.store(false);
	_input_capture.Release(InputCaptureEvent::RendererFailure);
	if (Frontend::ProcessRenderGuard().OriginalGuiEnabled()) {
		_last_renderer_failure.assign(resource);
		Frontend::RecordLaunchFailure(resource);
		if(_game_mode==GameMode::Normal || _game_mode==GameMode::Editor) {
			/* Paint can report failure outside the simulation lock. Retain the
			 * valid game and use original GUI/command ownership for recovery. */
			if(auto *driver=VideoDriver::GetInstance())driver->QueueOnMainThread([] {
				Command<Commands::Pause>::Post(PauseMode::Normal,true);
				ShowErrorMessage(GetEncodedString(STR_WORLD3D_ERROR_CAPTION),GetEncodedString(STR_WORLD3D_ERROR_VOXEL_STOPPED),WarningLevel::Critical);
			});
		} else _exit_game=true;
		return;
	}
	_settings_game.game_creation.world_presentation = WorldPresentation::Classic;
	_settings_newgame.game_creation.world_presentation = WorldPresentation::Classic;
	_last_renderer_failure.assign(resource);
	assert(tick_before == TimerGameTick::counter);
}

std::string GetLastRendererFailure()
{
	std::lock_guard lock(_world_mutex);
	return _last_renderer_failure;
}

/** The world behind the main menu is a picture; only its own script moves the camera. */
static bool MenuLocksCamera()
{
	return _game_mode == GameMode::Menu && Frontend::ProcessRenderGuard().OriginalGuiEnabled();
}

bool HandleKeypress(uint16_t keycode)
{
	const uint16_t key = keycode & ~WKC_SPECIAL_KEYS;
	if (key == WKC_F3 && (keycode & WKC_CTRL) != 0) {
		if (Frontend::ProcessRenderGuard().OriginalGuiEnabled()) return true;
		if (_active.load()) {
			CancelStrategyNavigation();
			_active.store(false);
			_input_capture.Release(InputCaptureEvent::ModeExit);
			return true;
		}
		if (!_renderer_available.load() || _map_adapter.Width() == 0 || _map_adapter.Height() == 0) return false;
		_active.store(true);
		Update();
		return true;
	}

	if (!_active.load()) return false;
	if (key == WKC_ESC) {
		CancelStrategyNavigation();
		if (!Frontend::ProcessRenderGuard().OriginalGuiEnabled()) _active.store(false);
		_input_capture.Release(InputCaptureEvent::Escape);
		return true;
	}

	if (key >= '0' && key <= '9' && (keycode & WKC_SPECIAL_KEYS & ~WKC_SHIFT) == (WKC_CTRL | WKC_ALT)) {
		const auto *main = GetMainWindow();
		if (main == nullptr || !main->viewport || main->viewport->height <= 0) return false;
		return HandleBookmarkKeypress(keycode, static_cast<float>(main->viewport->width) / main->viewport->height, EditBoxInGlobalFocus() || HasModalProgress());
	}
	std::lock_guard lock(_world_mutex);
	return IsDebugFreeFly() && _camera.Move(keycode);
}

bool ArmViewportDrag(bool dispatcher_consumed)
{
	return _input_capture.ArmViewportDrag(_active.load(), dispatcher_consumed);
}

bool BeginViewportDrag(bool has_drag_motion)
{
	return _input_capture.BeginViewportDrag(_active.load(), has_drag_motion);
}

bool EndViewportDrag()
{
	return _input_capture.Release(InputCaptureEvent::DragEnd);
}

void ReleaseInputCapture()
{
	CancelStrategyNavigation();
	_input_capture.Release(InputCaptureEvent::FocusLost);
}

bool HandleMouseMovement(int delta_x, int delta_y)
{
	if (!IsDebugFreeFly() || !_input_capture.IsCaptured()) return false;
	std::lock_guard lock(_world_mutex);
	_camera.Look(delta_x, delta_y);
	return true;
}

void CameraPosition(float &x, float &y, float &z)
{
	const Vec3 &position = _camera.Position();
	x = position.x;
	y = position.y;
	z = position.z;
}

void CameraOrientation(float &yaw, float &pitch)
{
	yaw = _camera.Yaw();
	pitch = _camera.Pitch();
}

static CameraDomain StrategyDomain(float aspect)
{
	return {{{0, 0, 0}, {static_cast<float>(_map_adapter.Width()), MAX_TILE_HEIGHT * Coordinate::HEIGHT_SCALE, static_cast<float>(_map_adapter.Height())}}, aspect};
}

static std::optional<CameraState> InitialStrategyCamera(const CameraDomain &domain)
{
	auto state=InitialCameraState(domain);
	if(state && _map_adapter.Width() && _map_adapter.Height()) {
		const int px=int(std::clamp(state->target.x,0.f,float(_map_adapter.Width()-1))*TILE_SIZE);
		const int py=int(std::clamp(state->target.z,0.f,float(_map_adapter.Height()-1))*TILE_SIZE);
		state->target.y=GetSlopePixelZ(px,py)*Coordinate::HEIGHT_SCALE/TILE_HEIGHT;
	}
	return state;
}

static std::optional<CameraDomain> StrategyLimitedDomain(CameraState &state, float aspect)
{
	return LimitStrategyCamera(state, StrategyDomain(aspect), [](float x, float z) -> std::optional<float> {
		if (_map_adapter.Width() == 0 || _map_adapter.Height() == 0) return std::nullopt;
		const int px = int(std::clamp(x, 0.0f, float(_map_adapter.Width() - 1)) * TILE_SIZE);
		const int py = int(std::clamp(z, 0.0f, float(_map_adapter.Height() - 1)) * TILE_SIZE);
		return GetSlopePixelZ(px, py) * Coordinate::HEIGHT_SCALE / TILE_HEIGHT;
	});
}

bool SetDebugFreeFly(bool enabled)
{
#ifdef NDEBUG
	return !enabled;
#else
	std::lock_guard lock(_world_mutex);
	if (_active.load() || _strategy_camera) {
		const auto *main = FindWindowById(WindowClass::MainWindow, 0);
		const float aspect = main != nullptr && main->viewport && main->viewport->height > 0 ? static_cast<float>(main->viewport->width) / main->viewport->height : 1;
		auto desired = _strategy_camera ? _strategy_camera : InitialStrategyCamera(StrategyDomain(aspect));
		if (!desired || !_camera_modes.SetFreeFly(*desired, enabled)) return false;
		_strategy_camera = desired;
	}
	_settings_client.gui.world3d_debug_freefly = enabled;
	CancelStrategyNavigationLocked();
	_input_capture.Release(InputCaptureEvent::ModeExit);
	return true;
#endif
}

bool HandleBookmarkKeypress(uint16_t keycode, float aspect, bool gui_consumed)
{
	const uint16_t key = keycode & ~WKC_SPECIAL_KEYS;
	const uint16_t modifiers = keycode & WKC_SPECIAL_KEYS;
	if (!_active.load() || MenuLocksCamera() || gui_consumed || key < '0' || key > '9' ||
		(modifiers != (WKC_CTRL | WKC_ALT) && modifiers != (WKC_CTRL | WKC_ALT | WKC_SHIFT))) return false;
	std::lock_guard lock(_world_mutex);
	const auto domain = StrategyDomain(aspect);
	auto state = _strategy_camera ? _strategy_camera : InitialStrategyCamera(domain);
	if (!state || !StrategyLimitedDomain(*state, aspect)) return false;
	auto &slot = _settings_client.gui.world3d_camera_bookmarks[key - '0'];
	if ((modifiers & WKC_SHIFT) != 0) {
		const auto encoded = EncodeCameraBookmark({state->target, state->yaw, state->pitch, state->distance});
		if (!encoded) return false;
		slot = *encoded;
	} else {
		const auto bookmark = DecodeCameraBookmark(slot);
		if (!bookmark) return false;
		state->target = bookmark->target;
		state->yaw = bookmark->yaw;
		state->pitch = bookmark->pitch;
		state->distance = bookmark->distance;
		if (!StrategyLimitedDomain(*state, aspect)) return false;
		_strategy_camera = state;
		_strategy_follow.reset();
	}
	return true;
}

std::optional<CameraState> GetStrategyCameraState(float aspect)
{
	std::lock_guard lock(_world_mutex);
	if (_map_adapter.Width() == 0 || _map_adapter.Height() == 0) return std::nullopt;
	const auto domain = StrategyDomain(aspect);
	auto state = _strategy_camera ? _strategy_camera : InitialStrategyCamera(domain);
	if (!state || !StrategyLimitedDomain(*state, aspect)) return std::nullopt;
	return state;
}

static bool ValidStrategyViewport(const StrategyViewport &viewport)
{
	const auto &rect = viewport.logical;
	return viewport.generation != 0 && viewport.extent.IsValid() && !rect.IsEmpty() && rect.left >= 0 && rect.top >= 0 &&
		int64_t(rect.left) + rect.width <= viewport.extent.logical_width && int64_t(rect.top) + rect.height <= viewport.extent.logical_height;
}

static bool PrepareStrategyViewport(const StrategyViewport &viewport)
{
	const auto &rect = viewport.logical;
	if (!_active.load() || IsDebugFreeFly() || !ValidStrategyViewport(viewport)) {
		CancelStrategyNavigationLocked();
		return false;
	}
	if (_strategy_viewport && (_strategy_viewport->generation != viewport.generation || _strategy_viewport->extent != viewport.extent ||
		_strategy_viewport->logical.left != rect.left || _strategy_viewport->logical.top != rect.top ||
		_strategy_viewport->logical.width != rect.width || _strategy_viewport->logical.height != rect.height)) CancelStrategyNavigationLocked();
	_strategy_viewport = viewport;
	const auto drawable = Backend::ToDrawableRect(rect, viewport.extent);
	const auto domain = StrategyDomain(float(drawable.width) / drawable.height);
	if (!_strategy_camera) _strategy_camera = InitialStrategyCamera(domain);
	if (!_strategy_camera) return false;
	if (!_presented_camera) _presented_camera = _strategy_camera;
	return true;
}

static Backend::SurfaceExtent StrategyLocalExtent(const StrategyViewport &viewport)
{
	const auto drawable = Backend::ToDrawableRect(viewport.logical, viewport.extent);
	return {uint32_t(viewport.logical.width), uint32_t(viewport.logical.height), uint32_t(drawable.width), uint32_t(drawable.height)};
}

bool HandleStrategyPointer(StrategyPointerAction action, Backend::LogicalPoint point, const StrategyViewport &viewport, Backend::PointerRoute route, int notches)
{
	std::lock_guard lock(_world_mutex);
	if (action == StrategyPointerAction::End) {
		const bool held = _strategy_capture.IsHeld();
		_strategy_pan.End(_strategy_capture);
		_strategy_rotate.End(_strategy_capture);
		_strategy_gesture = StrategyPointerAction::End;
		return held;
	}
	if (!PrepareStrategyViewport(viewport) || !std::isfinite(point.x) || !std::isfinite(point.y)) return false;
	point.x -= viewport.logical.left;
	point.y -= viewport.logical.top;
	const auto extent = StrategyLocalExtent(viewport);
	const float aspect = float(extent.drawable_width) / extent.drawable_height;
	auto candidate = *_strategy_camera;
	const auto domain = StrategyLimitedDomain(candidate, aspect);
	if (!domain) return false;
	if (action != StrategyPointerAction::Drag && (route.consumer != Backend::PointerConsumer::World ||
		point.x < 0 || point.y < 0 || point.x >= extent.logical_width || point.y >= extent.logical_height)) return false;
	bool accepted = false;
	switch (action) {
		case StrategyPointerAction::PanBegin: accepted = _strategy_pan.Begin(candidate, *domain, extent, point, route, true, _strategy_capture); break;
		case StrategyPointerAction::RotateBegin: accepted = _strategy_rotate.Begin(candidate, *domain, extent, point, route, true, _strategy_capture); break;
		case StrategyPointerAction::Drag:
			if (_strategy_gesture == StrategyPointerAction::PanBegin) accepted = _strategy_pan.Update(candidate, *domain, extent, point, _strategy_capture);
			if (_strategy_gesture == StrategyPointerAction::RotateBegin) accepted = _strategy_rotate.Update(candidate, *domain, extent, point, _strategy_capture);
			break;
		case StrategyPointerAction::Wheel: accepted = !_strategy_capture.IsHeld() && Backend::ZoomCamera(candidate, *domain, extent, point, notches); break;
		case StrategyPointerAction::End: break;
	}
	if (!accepted || !StrategyLimitedDomain(candidate, aspect)) return false;
	_strategy_camera = candidate;
	_strategy_follow.reset();
	if (action == StrategyPointerAction::PanBegin || action == StrategyPointerAction::RotateBegin) _strategy_gesture = action;
	return true;
}

bool ZoomStrategyStep(bool in)
{
	std::lock_guard lock(_world_mutex);
	if (!_strategy_viewport || !PrepareStrategyViewport(StrategyViewport{*_strategy_viewport}) || _strategy_capture.IsHeld()) return false;
	const auto extent = StrategyLocalExtent(*_strategy_viewport);
	const float aspect = float(extent.drawable_width) / extent.drawable_height;
	/* Seven wheel notches double or halve the distance, like one step of the original zoom. */
	auto candidate = *_strategy_camera;
	for (int notch = 0; notch < 7; ++notch) {
		auto next = candidate;
		const auto domain = StrategyLimitedDomain(next, aspect);
		if (!domain || !Backend::ZoomCamera(next, *domain, extent, {extent.logical_width / 2.0f, extent.logical_height / 2.0f}, in ? 1 : -1) || !StrategyLimitedDomain(next, aspect)) break;
		candidate = next;
	}
	if (candidate.distance == _strategy_camera->distance) return false;
	_strategy_camera = candidate;
	return true;
}

bool HandleStrategyKeyDown(Backend::KeyPress key, bool shift, bool repeat, const Backend::KeyboardFocus &focus, const StrategyViewport &viewport)
{
	std::lock_guard lock(_world_mutex);
	if (MenuLocksCamera() || !PrepareStrategyViewport(viewport)) return false;
	_strategy_shift_held = shift;
	const auto extent = StrategyLocalExtent(viewport);
	auto candidate = *_strategy_camera;
	const float aspect = float(extent.drawable_width) / extent.drawable_height;
	const auto domain = StrategyLimitedDomain(candidate, aspect);
	if (!domain || !_strategy_keyboard.KeyDown(candidate, *domain, key, shift, repeat, focus) || !StrategyLimitedDomain(candidate, aspect)) return false;
	_strategy_camera = candidate;
	_strategy_follow.reset();
	return true;
}

void HandleStrategyKeyUp(char32_t character)
{
	std::lock_guard lock(_world_mutex);
	_strategy_keyboard.KeyUp(character);
}

double AdvanceStrategyNavigation(double elapsed, bool shift, const Backend::KeyboardFocus &focus, const StrategyViewport &viewport)
{
	if (!std::isfinite(elapsed) || elapsed < 0) return 0;
	std::lock_guard lock(_world_mutex);
	if (!PrepareStrategyViewport(viewport)) return 0;
	if ((_strategy_shift_held && !shift) || focus.edit_box_focused || focus.modal_open || !focus.viewport_active) CancelStrategyNavigationLocked();
	_strategy_shift_held = shift;
	const double dt = std::min(elapsed, 0.05);
	const auto extent = StrategyLocalExtent(viewport);
	const float aspect = float(extent.drawable_width) / extent.drawable_height;
	auto desired = *_strategy_camera;
	auto presented = *_presented_camera;
	if(_strategy_follow) {
		const auto root=Snapshot::LatestTickSnapshot();
		if(!root || root->world_epoch!=_strategy_follow_epoch || !root->vehicles ||
			Snapshot::CurrentSourceKey(RenderObjectCategory::Vehicle,_strategy_follow->authoritative_id)!=*_strategy_follow) _strategy_follow.reset();
		else {
			const auto vehicle=std::find_if(root->vehicles->begin(),root->vehicles->end(),[](const auto &item){return item.key==*_strategy_follow;});
			if(vehicle==root->vehicles->end())_strategy_follow.reset();
			else desired.target=WorldTransform::FromOpenTTD({float(vehicle->position.x),float(vehicle->position.y),float(vehicle->position.z)});
		}
	}
	const auto domain = StrategyLimitedDomain(desired, aspect);
	if (!domain) return 0;
	_strategy_keyboard.Advance(desired, *domain, dt, shift, focus);
	if (!StrategyLimitedDomain(desired, aspect) || !_strategy_animator.Advance(presented, desired, *domain, dt, _settings_client.gui.world3d_camera_smoothing) || !StrategyLimitedDomain(presented, aspect)) return 0;
	_strategy_camera = desired;
	_presented_camera = presented;
	return dt;
}

std::optional<CameraState> GetStrategyPresentationCamera(float aspect)
{
	std::lock_guard lock(_world_mutex);
	if (!_active.load() || IsDebugFreeFly() || _map_adapter.Width() == 0 || _map_adapter.Height() == 0) return std::nullopt;
	auto state = _presented_camera ? _presented_camera : (_strategy_camera ? _strategy_camera : InitialStrategyCamera(StrategyDomain(aspect)));
	if (!state || !StrategyLimitedDomain(*state, aspect)) return std::nullopt;
	return state;
}

std::optional<StrategyFrameCamera> GetStrategyFrameCamera(const StrategyViewport &viewport)
{
	std::lock_guard lock(_world_mutex);
	if (!_active.load() || IsDebugFreeFly() || !ValidStrategyViewport(viewport) || _map_adapter.Width() == 0 || _map_adapter.Height() == 0) return std::nullopt;
	const auto extent = StrategyLocalExtent(viewport);
	const float aspect = float(extent.drawable_width) / extent.drawable_height;
	auto state = _presented_camera ? _presented_camera : (_strategy_camera ? _strategy_camera : InitialStrategyCamera(StrategyDomain(aspect)));
	if (!state) return std::nullopt;
	const auto domain = StrategyLimitedDomain(*state, aspect);
	if (!domain) return std::nullopt;
	const auto matrices = BuildCameraMatrices(*state, *domain);
	if (!matrices) return std::nullopt;
	return StrategyFrameCamera{*state, matrices->position, viewport, *matrices};
}

uint8_t GetStrategyHeldKeys()
{
	std::lock_guard lock(_world_mutex);
	return _strategy_keyboard.HeldMask();
}

std::optional<StrategyViewport> GetNativeStrategyViewport()
{
#if defined(WITH_WORLD3D_ENGINE)
	const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
	const auto metrics = World3DReadCocoaViewMetrics(handle.view);
	const auto *main = GetMainWindow();
	if (!metrics.on_main_thread || !metrics.has_window || metrics.logical_width <= 0 || metrics.logical_height <= 0 ||
		metrics.drawable_width <= 0 || metrics.drawable_height <= 0 || !GetWorld3DCocoaViewAdapter().Probe(handle) ||
		main == nullptr || main->viewport == nullptr || !IsWorld3DViewport({ViewportKind::MainWorld, true, IsActive(),
			_game_mode == GameMode::Normal || Frontend::ProcessRenderGuard().OriginalGuiEnabled(), main->IsShaded(), main->viewport->width <= 0 || main->viewport->height <= 0})) return std::nullopt;
	const auto &vp = *main->viewport;
	const Backend::SurfaceExtent native{uint32_t(metrics.logical_width), uint32_t(metrics.logical_height), uint32_t(metrics.drawable_width), uint32_t(metrics.drawable_height)};
	const auto canvas = Backend::GuiCanvasCoordinates(native, _screen.width, _screen.height);
	if (!canvas) return std::nullopt;
	StrategyViewport viewport{native, Backend::ToLogicalRect({vp.left, vp.top, vp.width, vp.height}, *canvas), handle.generation};
	if (ValidStrategyViewport(viewport)) return viewport;
#endif
	return std::nullopt;
}

Backend::KeyboardFocus GetStrategyKeyboardFocus()
{
	bool modal = HasModalProgress();
	for (const Window *window : Window::Iterate()) modal |= window->window_desc.flags.Test(WindowDefaultFlag::Modal);
	return {EditBoxInGlobalFocus(), modal, IsActive() && !IsDebugFreeFly()};
}

bool HandleNativeStrategyPointer(StrategyPointerAction action, Backend::DrawablePoint point, int notches)
{
	if (MenuLocksCamera() && action != StrategyPointerAction::End) return false;
	const auto viewport = GetNativeStrategyViewport();
	if (!viewport || IsDebugFreeFly()) return false;
	const auto canvas = Backend::GuiCanvasCoordinates(viewport->extent, _screen.width, _screen.height);
	if (!canvas) return false;
	const auto focus = GetStrategyKeyboardFocus();
	if (focus.modal_open || focus.edit_box_focused) { CancelStrategyNavigation(); return false; }
	const Window *window = FindWindowFromPt(point.x, point.y);
	const Viewport *vp = window == nullptr ? nullptr : IsPtInWindowViewport(window, point.x, point.y);
	const Backend::PointerRoute route{window != nullptr && window->window_class == WindowClass::MainWindow && vp != nullptr ?
		Backend::PointerConsumer::World : Backend::PointerConsumer::Window};
	const bool accepted = HandleStrategyPointer(action, Backend::ToLogical(point, *canvas), *viewport, route, notches);
#if defined(WITH_WORLD3D_ENGINE) && defined(__APPLE__)
	ObserveWorld3DStrategyNativeEvent(action == StrategyPointerAction::Wheel ? "route.wheel" : "route.pointer", accepted,
		point.x, point.y, action == StrategyPointerAction::Wheel ? notches : int(action));
#endif
	return accepted;
}

static bool CenterOnBounds(Bounds3 bounds, float aspect)
{
	if (!_active.load()) return false;
	std::lock_guard lock(_world_mutex);
	const auto domain = StrategyDomain(aspect);
	auto desired = _strategy_camera ? _strategy_camera : InitialStrategyCamera(domain);
	if (!desired || !CenterCameraOnBounds(*desired, domain, bounds)) return false;
	_strategy_follow.reset();
	_strategy_camera = desired;
	return true;
}

bool CenterOnSelectionBounds(Bounds3 bounds,float aspect) {return CenterOnBounds(bounds,aspect);}

static Bounds3 TileBounds(TileIndex tile)
{
	return {{static_cast<float>(TileX(tile)), GetTileZ(tile) * Coordinate::HEIGHT_SCALE, static_cast<float>(TileY(tile))},
		{static_cast<float>(TileX(tile) + 1), GetTileMaxZ(tile) * Coordinate::HEIGHT_SCALE, static_cast<float>(TileY(tile) + 1)}};
}

static void IncludeBounds(Bounds3 &bounds, const Bounds3 &other)
{
	bounds.min = {std::min(bounds.min.x, other.min.x), std::min(bounds.min.y, other.min.y), std::min(bounds.min.z, other.min.z)};
	bounds.max = {std::max(bounds.max.x, other.max.x), std::max(bounds.max.y, other.max.y), std::max(bounds.max.z, other.max.z)};
}

bool CenterOnOpenTTDPosition(int x, int y, int z, float aspect)
{
	if (!_active.load() || x < 0 || y < 0 || x >= static_cast<int>(Map::SizeX() * TILE_SIZE) || y >= static_cast<int>(Map::SizeY() * TILE_SIZE)) return false;
	if (z == -1) z = GetSlopePixelZ(x, y);
	const Vec3 point = WorldTransform::FromOpenTTD({static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)});
	std::lock_guard lock(_world_mutex);
	const auto domain = StrategyDomain(aspect);
	auto desired = _strategy_camera ? _strategy_camera : InitialStrategyCamera(domain);
	if (!desired || desired->mode != CameraMode::Strategy) return false;
	desired->target = point;
	if (!StrategyLimitedDomain(*desired, aspect)) return false;
	_strategy_follow.reset();
	_strategy_camera = desired;
	return true;
}

bool CenterOnTown(TownID id, float aspect)
{
	if (!_active.load() || !Town::IsValidID(id)) return false;
	const Town *town = Town::Get(id);
	if (!IsValidTile(town->xy)) return false;
	Bounds3 bounds = TileBounds(town->xy);
	for (auto tile : Map::Iterate()) {
		if (IsTileType(tile, TileType::House) && GetTownIndex(tile) == id) IncludeBounds(bounds, TileBounds(tile));
	}
	return CenterOnBounds(bounds, aspect);
}

bool CenterOnStation(StationID id, float aspect)
{
	if (!_active.load() || !Station::IsValidID(id)) return false;
	const Station *station = Station::Get(id);
	if (!IsValidTile(station->xy)) return false;
	Bounds3 bounds = TileBounds(station->xy);
	if (!station->spread.IsEmpty()) {
		const int left = TileX(station->spread.tile), top = TileY(station->spread.tile);
		for (int y = top; y < top + station->spread.h; ++y) {
			for (int x = left; x < left + station->spread.w; ++x) {
				if (x < 0 || y < 0 || x >= static_cast<int>(Map::SizeX()) || y >= static_cast<int>(Map::SizeY())) return false;
				IncludeBounds(bounds, TileBounds(TileXY(x, y)));
			}
		}
	}
	return CenterOnBounds(bounds, aspect);
}

bool CenterOnVehicle(VehicleID id, float aspect)
{
	if (!_active.load() || !Vehicle::IsValidID(id)) return false;
	std::optional<Bounds3> bounds;
	for (const Vehicle *vehicle = Vehicle::Get(id)->First(); vehicle != nullptr; vehicle = vehicle->Next()) {
		const auto &box = vehicle->bounds;
		const OpenTTDPosition origin{static_cast<float>(vehicle->x_pos + box.origin.x), static_cast<float>(vehicle->y_pos + box.origin.y), static_cast<float>(vehicle->z_pos + box.origin.z)};
		const Bounds3 part{WorldTransform::FromOpenTTD(origin), WorldTransform::FromOpenTTD({origin.x + box.extent.x, origin.y + box.extent.y, origin.z + box.extent.z})};
		if (bounds) { IncludeBounds(*bounds, part); } else { bounds = part; }
	}
	return bounds && CenterOnBounds(*bounds, aspect);
}

void Update()
{
	if (!_active.load()) return;
	std::lock_guard lock(_world_mutex);
	if (!_camera_initialized) {
		_camera.Reset(_map_adapter.Width(), _map_adapter.Height());
		_camera_initialized = true;
	}
#ifndef NDEBUG
	if (_settings_client.gui.world3d_debug_freefly) {
		if (!_strategy_camera) _strategy_camera = InitialStrategyCamera(StrategyDomain(1));
		if (_strategy_camera) _camera_modes.SetFreeFly(*_strategy_camera, true);
	}
#endif

	bool changed = _chunk_cache.Update(_map_adapter, _camera.Chunk());
#ifndef NDEBUG
	if (++_hash_verification_counter == 0) changed |= _chunk_cache.Verify(_map_adapter);
#endif
	bool motion_changed = false;
	if (_motion_tick != TimerGameTick::counter) {
		_previous_moving = _current_moving;
		_current_moving = _map_adapter.ReadMovingObjects();
		if (_previous_moving.empty()) _previous_moving = _current_moving;
		_motion_tick = TimerGameTick::counter;
		_motion_tick_time = std::chrono::steady_clock::now();
		motion_changed = true;
	}
	if (!changed && !motion_changed && _scene != nullptr) return;
	auto scene = std::make_shared<SceneSnapshot>();
	if (changed || _scene == nullptr) ++_revision;
	scene->revision = _revision;
	scene->chunks = _chunk_cache.Chunks();
	scene->previous_moving = _previous_moving;
	scene->current_moving = _current_moving;
	scene->motion_tick_time = _motion_tick_time;
	_scene = std::move(scene);
}

void MarkTileDirty(uint32_t x, uint32_t y)
{
	std::lock_guard lock(_world_mutex);
	_chunk_cache.MarkTileDirty(x, y);
	_tile_dirty_events.Mark({x, y, 1, 1}, _map_adapter.Width(), _map_adapter.Height());
}

std::vector<Snapshot::WorldDirtyEvent> DrainTileDirtyEvents()
{
	std::lock_guard lock(_world_mutex);
	/* A resized map invalidates pending work even if no new tile was marked. */
	_tile_dirty_events.Mark({}, _map_adapter.Width(), _map_adapter.Height());
	return _tile_dirty_events.Drain();
}

void Invalidate()
{
	_input_capture.Release(InputCaptureEvent::Shutdown);
	std::lock_guard lock(_world_mutex);
	CancelStrategyNavigationLocked();
	_chunk_cache.Clear();
	_tile_dirty_events.Clear();
	_scene.reset();
	_camera_initialized = false;
	_strategy_camera.reset();
	_presented_camera.reset();
	_camera_modes = {};
	_motion_tick = std::numeric_limits<TimerGameTick::TickCounter>::max();
	_previous_moving.clear();
	_current_moving.clear();
#ifndef NDEBUG
	_hash_verification_counter = 0;
#endif
}

RenderFrame GetRenderFrame(float aspect)
{
	std::lock_guard lock(_world_mutex);
	RenderFrame frame{_scene, _camera.ViewProjection(aspect), {}};
	if (_strategy_camera && !IsDebugFreeFly()) {
		const auto matrices = BuildCameraMatrices(*_strategy_camera, StrategyDomain(aspect));
		if (matrices) frame.view_projection = matrices->view_projection.values;
	}
	if (_scene == nullptr) return frame;
	const auto elapsed = std::chrono::steady_clock::now() - _scene->motion_tick_time;
	const float alpha = std::clamp(static_cast<float>(std::chrono::duration_cast<std::chrono::microseconds>(elapsed).count()) / (MILLISECONDS_PER_TICK * 1000.0f), 0.0f, 1.0f);
	for (const MovingObjectSample &object : InterpolateMovingObjects(_scene->previous_moving, _scene->current_moving, alpha)) {
		frame.moving_instances.push_back({object.position, {0.28f, 0.18f, 0.18f}, {0.92f, 0.72f, 0.12f}});
	}
	return frame;
}

std::vector<MovingObjectSample> InterpolateMovingObjects(std::span<const MovingObjectSample> previous, std::span<const MovingObjectSample> current, float alpha)
{
	std::vector<MovingObjectSample> result;
	result.reserve(current.size());
	alpha = std::clamp(alpha, 0.0f, 1.0f);
	for (const MovingObjectSample &object : current) {
		MovingObjectSample interpolated = object;
		auto old = std::ranges::find(previous, object.id, &MovingObjectSample::id);
		if (old != previous.end()) {
			interpolated.position.x = old->position.x + (object.position.x - old->position.x) * alpha;
			interpolated.position.y = old->position.y + (object.position.y - old->position.y) * alpha;
			interpolated.position.z = old->position.z + (object.position.z - old->position.z) * alpha;
		}
		result.push_back(interpolated);
	}
	return result;
}

} // namespace World3D
