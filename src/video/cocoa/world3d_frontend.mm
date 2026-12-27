/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "world3d_frontend.h"
#include "../../world3d/frontend/recovery.h"
#include "../../world3d/frontend/render_guard.h"
#include "../../world3d/ui/camera.h"
#include "../../world3d/world3d.h"
#include "../video_driver.hpp"
#include "world3d_cocoa_surface.h"
#import <Cocoa/Cocoa.h>

using namespace World3D::Frontend;
namespace {
bool Report(const World3D::Backend::Status &status, std::string &error)
{
	if (!status) error = status.GetError().Message();
	return bool(status);
}

World3D::Backend::Result<World3D::Backend::SurfaceExtent> ReadSurface(void *host)
{
	const auto metrics = World3DReadCocoaViewMetrics(host);
	if (metrics.on_main_thread && metrics.has_window && (metrics.logical_width <= 0 || metrics.logical_height <= 0 || metrics.drawable_width <= 0 || metrics.drawable_height <= 0))
		return World3D::Backend::SurfaceExtent{};
	const auto surface = World3DDescribeCocoaSurface(host, metrics);
	if (!surface) return surface.GetError();
	return surface.Value().extent;
}

bool ReleaseCapture(std::string &error)
{
	World3D::ReleaseInputCapture();
	auto *video = VideoDriver::GetInstance();
	if (video != nullptr && !video->SetMouseLocked(false)) { error = "OS pointer release was not acknowledged"; return false; }
	return true;
}

bool SameCamera(const World3DRuntimeCamera &a, const World3DRuntimeCamera &b)
{
	return std::equal(std::begin(a.position), std::end(a.position), std::begin(b.position)) &&
		std::equal(std::begin(a.target), std::end(a.target), std::begin(b.target)) &&
		a.vertical_fov_degrees == b.vertical_fov_degrees && a.near_plane == b.near_plane && a.far_plane == b.far_plane;
}
}

World3DFrontend::~World3DFrontend() { std::string ignored; this->Stop(ignored); }

bool World3DFrontend::Start(const char *executable, void *borrowed_host, uint64_t generation, std::string &error)
{
	error.clear();
	auto &guard = World3D::Frontend::ProcessRenderGuard();
	if (![NSThread isMainThread] || this->started || executable == nullptr || borrowed_host == nullptr || !guard.VoxelEnabled() || !guard.CheckNoClassicWork()) {
		error = "voxel frontend requires a fresh main-thread host and zero Classic work";
		return false;
	}
	const auto extent = ReadSurface(borrowed_host);
	if (!extent) { error = extent.GetError().Message(); return false; }
	if (!Report(this->lifecycle.Attach(generation, extent.Value()), error)) return false;
	this->host = borrowed_host; this->executable = executable;
	this->camera = {generation, {0, 8, 8}, {0, 0, 0}, 45, 0.1f, 4096, {}, {}};
	this->started = true;
	if (this->OpenSurface(error)) return true;
	this->DeviceLost(error); return false;
}

bool World3DFrontend::Present(std::string &error)
{
	if (![NSThread isMainThread]) { error = "voxel present requires the render owner"; return false; }
	if (this->menu && this->menu_visible && !this->menu->Prepare(error)) return false;
	return this->Present(this->lifecycle.Stamp(), error);
}

bool World3DFrontend::Present(SceneStamp frame, std::string &error)
{
	error.clear();
	if (![NSThread isMainThread] || !this->started) {
		error = "voxel present requires a started main-thread frontend";
		return false;
	}
	if (!Report(this->lifecycle.Admit(frame), error)) return false;
	if (!Report(ProcessRenderGuard().CheckNoClassicWork(), error) || !this->owner.PresentVoxel(this->camera, error)) {
		this->DeviceLost(error); return false;
	}
	World3D::Frontend::ProcessRenderGuard().RecordNativePresent();
	if (this->pending_ui) {
		const bool cancel = this->input.Present(std::move(this->pending_ui));
		this->input.Route({this->lifecycle.CaptureAllowed() ? World3D::UI::UiEventKind::FocusGained : World3D::UI::UiEventKind::FocusLost}, frame);
		if (cancel && !ReleaseCapture(error)) return false;
	}
	if (this->menu && this->menu_visible) {
		this->menu->SynchronizeInput();
		if (!this->menu->Presented(frame, error)) return false;
	}
	return true;
}

bool World3DFrontend::OpenSurface(std::string &error)
{
	const auto extent = this->lifecycle.Extent();
	this->camera.generation = this->lifecycle.Stamp().surface_generation;
	this->camera.logical_viewport = {0, 0, extent.logical_width, extent.logical_height};
	this->camera.drawable_viewport = {0, 0, extent.drawable_width, extent.drawable_height};
	if (!this->owner.InitialiseVoxel(this->executable.c_str(), reinterpret_cast<uintptr_t>(this->host),
		{extent.logical_width, extent.logical_height}, {extent.drawable_width, extent.drawable_height}, this->camera.generation, error)) return false;
	static_cast<NSView *>(this->host).hidden = NO;
	return this->owner.SetActive(true, error);
}

bool World3DFrontend::RetireSurface(std::string &error)
{
	this->input.Reset(); this->pending_ui.reset();
	const bool ui_closed = !this->menu || this->menu->ReleaseResources(error);
	std::string release_error, close_error;
	const bool released = ReleaseCapture(release_error);
	const bool closed = this->owner.Shutdown(this->camera.generation, close_error);
	this->camera.generation = 0;
	if (error.empty()) error = !released ? release_error : close_error;
	return ui_closed && released && closed;
}

bool World3DFrontend::SurfaceChanged(std::string &error)
{
	error.clear();
	if (![NSThread isMainThread] || !this->started || (this->lifecycle.State() != SurfaceState::Ready && this->lifecycle.State() != SurfaceState::Suspended)) {
		error = "resize requires a live main-thread frontend"; return false;
	}
	const auto extent = ReadSurface(this->host);
	if (!extent) { error = extent.GetError().Message(); this->DeviceLost(error); return false; }
	if (extent.Value() == this->lifecycle.Extent()) return true;
	if (!this->RetireSurface(error)) { this->lifecycle.Fail(); return false; }
	if (!Report(this->lifecycle.SurfaceChanged(extent.Value()), error)) return false;
	if (this->lifecycle.State() == SurfaceState::Suspended) return true;
	if (this->OpenSurface(error)) return true;
	this->DeviceLost(error); return false;
}

bool World3DFrontend::SetSuspended(bool suspended, std::string &error)
{
	if (!suspended) return this->SurfaceChanged(error);
	error.clear();
	if (![NSThread isMainThread] || !this->started || (this->lifecycle.State() != SurfaceState::Ready && this->lifecycle.State() != SurfaceState::Suspended)) {
		error = "suspend requires a live main-thread frontend"; return false;
	}
	if (!this->RetireSurface(error)) { this->lifecycle.Fail(); return false; }
	return Report(this->lifecycle.SurfaceChanged({}), error);
}

bool World3DFrontend::FocusChanged(bool focused, std::string &error)
{
	error.clear();
	if (![NSThread isMainThread]) { error = "focus requires the main thread"; return false; }
	const bool previous = this->lifecycle.CaptureAllowed();
	this->lifecycle.SetFocused(focused);
	if (!focused && this->menu) this->menu->CancelNavigation();
	this->input.Route({focused ? World3D::UI::UiEventKind::FocusGained : World3D::UI::UiEventKind::FocusLost}, this->lifecycle.Stamp());
	if (this->menu && previous != this->lifecycle.CaptureAllowed()) this->menu->SynchronizeInput();
	return this->lifecycle.CaptureAllowed() || ReleaseCapture(error);
}

bool World3DFrontend::DeviceLost(std::string &error)
{
	if (![NSThread isMainThread]) { error = "device loss requires the main thread"; return false; }
	const std::string reason = error;
	if (this->menu) this->menu->RendererFailed(this->lifecycle);
	else World3D::Frontend::QuiesceAfterRendererFailure(nullptr, this->lifecycle);
	const bool retired = this->RetireSurface(error);
	if (!reason.empty()) error = reason;
	return retired;
}

bool World3DFrontend::PublishScene(uint64_t revision, uint64_t world_epoch, std::string &error)
{
	error.clear();
	if (![NSThread isMainThread]) { error = "scene publication requires the render owner"; return false; }
	return Report(this->lifecycle.PublishScene(revision, world_epoch), error);
}

bool World3DFrontend::SetCamera(const World3DRuntimeCamera &camera, std::string &error)
{
	error.clear();
	const auto extent = this->lifecycle.Extent();
	if (![NSThread isMainThread] || !this->started || this->lifecycle.State() != SurfaceState::Ready ||
		!World3DValidateRuntimeCamera(camera, {extent.logical_width, extent.logical_height},
			{extent.drawable_width, extent.drawable_height}, this->lifecycle.Stamp().surface_generation)) {
		error = "camera requires a Ready owner and current validated surface/viewport"; return false;
	}
	if (!SameCamera(this->camera, camera) && this->lifecycle.Stamp().world_epoch == 0) {
		if (!ReleaseCapture(error)) return false;
		this->input.Reset(); this->pending_ui.reset();
	}
	this->camera = camera; return true;
}

bool World3DFrontend::Stop(std::string &error)
{
	error.clear();
	if (![NSThread isMainThread]) { error = "voxel stop requires the main thread"; return false; }
	this->lifecycle.Stop();
	if (!this->started) return true;
	const bool stopped = this->RetireSurface(error);
	this->started = false;
	this->host = nullptr;
	return stopped;
}

bool World3DFrontend::QueueUiScene(std::shared_ptr<const World3D::UI::UiScene> scene, std::string &error)
{
	error.clear();
	if (![NSThread isMainThread] || !this->started || !scene) { error = "UI scene requires a started render owner"; return false; }
	if (!Report(this->lifecycle.Admit(scene->stamp), error)) return false;
	const auto &v = scene->view;
	const World3DRuntimeCamera expected{scene->stamp.surface_generation,
		{v.position.x, v.position.y, v.position.z}, {v.target.x, v.target.y, v.target.z}, v.vertical_fov, v.near_plane, v.far_plane, {}, {}};
	const bool camera_matches = scene->world_hud ? scene->stamp.world_epoch != 0 &&
		World3D::UI::AdmitFixedUiCamera(scene->camera, this->lifecycle.Extent(), scene->stamp.surface_generation) : SameCamera(this->camera, expected);
	if (scene->camera.extent != this->lifecycle.Extent() || scene->camera.surface_generation != scene->stamp.surface_generation || !camera_matches) {
		error = "UI scene must match the current native camera and surface"; return false;
	}
	this->pending_ui = std::move(scene); return true;
}

bool World3DFrontend::RouteUiInput(const World3D::UI::UiInputEvent &event, SceneStamp stamp,
	World3D::UI::UiInputResult &result, std::string &error)
{
	result = {}; error.clear();
	if (![NSThread isMainThread] || !this->started) { error = "UI input requires a started render owner"; return false; }
	if (!Report(this->lifecycle.Admit(stamp), error)) return false;
	if (!this->lifecycle.CaptureAllowed()) return true;
	result = this->input.Route(event, stamp);
	return !result.cancel_world || ReleaseCapture(error);
}

bool World3DFrontend::StartMenu(const char *executable, std::string &error)
{
	if (![NSThread isMainThread] || !this->started || this->menu) { error = "menu requires a fresh main-thread frontend"; return false; }
	auto menu = std::make_unique<World3DMenu>(*this);
	if (!menu->Start(executable, error)) return false;
	this->menu = std::move(menu); this->menu_visible = true; return true;
}

bool World3DFrontend::SetMenuVisible(bool visible, std::string &error)
{
	if (![NSThread isMainThread]) { error = "menu visibility requires the render owner"; return false; }
	if (this->menu_visible == visible) return true;
	if (!visible && this->menu && !this->menu->ReleaseResources(error)) return false;
	this->input.Reset(); this->pending_ui.reset(); this->menu_visible = visible;
	return ReleaseCapture(error);
}
