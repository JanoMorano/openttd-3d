/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */

/**
 * @file win32_world3d.cpp The Windows video driver that shows the voxel world behind the original GUI.
 *
 * It follows the frame sequence of the Cocoa driver in cocoa/cocoa_v.mm step by
 * step; only the window, the input and the surface are native to Windows.
 */

#include "../stdafx.h"
#include "win32_world3d.h"
#include "cocoa/world3d_cocoa_surface.h"
#include "cocoa/world3d_cocoa_view_adapter.h"
#include "cocoa/world3d_gui_matte_observer.h"
#include "cocoa/world3d_gui_runtime_overlay_integration.h"
#include "cocoa/world3d_platform.h"
#include "../world3d/world3d.h"
#include "../world3d/backend/coordinates.h"
#include "../world3d/frontend/generation_readiness.h"
#include "../world3d/frontend/original_placement.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/picking/inspection_input.h"
#include "../world3d/picking/object_inspection.h"
#include "../world3d/picking/selection_focus.h"
#include "../world3d/picking/vehicle_inspection.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../blitter/factory.hpp"
#include "../core/geometry_func.hpp"
#include "../debug.h"
#include "../framerate_type.h"
#include "../genworld.h"
#include "../gfx_func.h"
#include "../gui.h"
#include "../map_type.h"
#include "../network/network.h"
#include "../openttd.h"
#include "../os/windows/win32.h"
#include "../palette_func.h"
#include "../progress.h"
#include "../station_base.h"
#include "../station_map.h"
#include "../tile_map.h"
#include "../tilehighlight_func.h"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../window_gui.h"
#include <windows.h>
#include <windowsx.h>

#include "../safeguards.h"

static FVideoDriver_Win32World3D iFVideoDriver_Win32World3D;

using World3D::Frontend::ClassicWork;
using World3D::Frontend::ProcessRenderGuard;

/* The renderer's questions about its host, see world3d_platform.h. */

std::string World3DExecutablePath()
{
	std::wstring path(32768, L'\0');
	path.resize(GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size())));
	return FS2OTTD(path);
}

bool World3DAltPressed()
{
	return GetAsyncKeyState(VK_MENU) < 0;
}

void World3DHostExtent(void *host, unsigned &width, unsigned &height)
{
	RECT area{};
	width = height = 0;
	if (host == nullptr || !GetClientRect(static_cast<HWND>(host), &area)) return;
	width = area.right - area.left;
	height = area.bottom - area.top;
}

World3DCocoaViewMetrics World3DReadCocoaViewMetrics(void *view)
{
	World3DCocoaViewMetrics metrics;
	metrics.on_main_thread = World3DIsMainThread();
	if (!metrics.on_main_thread) return metrics;
	unsigned width, height;
	World3DHostExtent(view, width, height);
	/* The process is DPI aware, so window coordinates are drawable pixels. */
	metrics.logical_width = metrics.drawable_width = width;
	metrics.logical_height = metrics.drawable_height = height;
	metrics.has_window = view != nullptr && IsWindow(static_cast<HWND>(view));
	return metrics;
}

/* A Windows GUI program has no standard error, so the log is a file. */
void OpenWorld3DLog()
{
	std::wstring path = OTTD2FS(World3DExecutablePath());
	path.resize(path.find_last_of(L'\\') + 1);
	path += L"OpenTTD-3D-log.txt";
	if (_wfreopen(path.c_str(), L"w", stderr) == nullptr) {
		std::wstring temp(MAX_PATH + 1, L'\0');
		temp.resize(GetTempPathW(static_cast<DWORD>(temp.size()), temp.data()));
		_wfreopen((temp + L"OpenTTD-3D-log.txt").c_str(), L"w", stderr);
	}
	setvbuf(stderr, nullptr, _IONBF, 0);
}

static LRESULT CALLBACK HostWindowProc(HWND window, UINT msg, WPARAM wparam, LPARAM lparam)
{
	switch (msg) {
		case WM_NCHITTEST: return HTTRANSPARENT; // The game window handles every pointer event.
		case WM_ERASEBKGND: return 1;
		case WM_PAINT: ValidateRect(window, nullptr); return 0;
		default: return DefWindowProcW(window, msg, wparam, lparam);
	}
}

static VideoDriver_Win32World3D *GetVoxelDriver()
{
	auto *driver = VideoDriver::GetInstance();
	return driver != nullptr && driver->GetName() == "win32-voxel" ? static_cast<VideoDriver_Win32World3D *>(driver) : nullptr;
}

bool BeginWorld3DGuiRuntimeOverlayCollection()
{
	auto *driver = GetVoxelDriver();
	return driver != nullptr && driver->BeginOverlayCollection();
}

bool IsWorld3DGuiRuntimeOverlayCollecting()
{
	const auto *driver = GetVoxelDriver();
	return driver != nullptr && driver->IsOverlayCollecting();
}

void EndWorld3DGuiRuntimeOverlayCollection()
{
	if (auto *driver = GetVoxelDriver(); driver != nullptr) driver->EndOverlayCollection();
}

/** Makes the child window exist and cover the client area. @return Whether it has the size of the GUI canvas. */
bool VideoDriver_Win32World3D::PrepareHost()
{
	RECT area{};
	if (this->main_wnd == nullptr || IsIconic(this->main_wnd) || !GetClientRect(this->main_wnd, &area)) return false;
	const int w = area.right, h = area.bottom;
	if (w <= 0 || h <= 0 || w != _screen.width || h != _screen.height) return false;

	if (this->host == nullptr) {
		static bool registered = false;
		if (!registered) {
			WNDCLASSW wnd{};
			wnd.lpfnWndProc = HostWindowProc;
			wnd.hInstance = GetModuleHandle(nullptr);
			wnd.lpszClassName = L"OTTDWorld3D";
			registered = RegisterClassW(&wnd) != 0;
		}
		this->host = CreateWindowExW(WS_EX_NOPARENTNOTIFY, L"OTTDWorld3D", L"", WS_CHILD | WS_DISABLED, 0, 0, w, h, this->main_wnd, nullptr, GetModuleHandle(nullptr), nullptr);
		if (this->host == nullptr || !GetWorld3DCocoaViewAdapter().Bind(this->host)) {
			this->Fail("World3D host window could not be created");
			return false;
		}
	} else {
		SetWindowPos(this->host, HWND_TOP, 0, 0, w, h, SWP_NOACTIVATE);
	}
	return true;
}

World3D::Backend::SurfaceExtent VideoDriver_Win32World3D::Extent() const
{
	unsigned width, height;
	World3DHostExtent(this->host, width, height);
	return {width, height, width, height};
}

/** Creates the renderer once the window has a usable size. */
void VideoDriver_Win32World3D::InitialiseRuntime()
{
	if (!this->runtime_pending || this->runtime_failed || !this->PrepareHost()) return;
	this->runtime_pending = false;

	Blitter *blitter = BlitterFactory::GetCurrentBlitter();
	const bool supported_gui_blitter = blitter != nullptr && (blitter->GetName() == "32bpp-simple" || blitter->GetName() == "32bpp-anim");
	const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
	if (!supported_gui_blitter || !ProcessRenderGuard().OriginalGuiEnabled() || !GetWorld3DCocoaViewAdapter().Probe(handle)) {
		this->Fail("World3D runtime host admission failed");
		return;
	}

	const auto extent = this->Extent();
	std::string error;
	this->owner = std::make_unique<World3DRuntimeOwner>();
	if (!this->owner->Initialise(World3DExecutablePath().c_str(), reinterpret_cast<uintptr_t>(this->host),
			{extent.logical_width, extent.logical_height}, {extent.drawable_width, extent.drawable_height}, handle.generation, error)) {
		this->owner.reset();
		this->Fail(error);
		return;
	}
	Debug(Facility::Driver, Severity::Critical, "World3D renderer initialised: generation={} size={}x{}", handle.generation, extent.logical_width, extent.logical_height);
	if (!World3D::RestoreActiveAfterRendererRecreation(true)) {
		this->Fail("original GUI could not activate voxel world");
		return;
	}
	World3D::Snapshot::PublishAfterGameTick();
	this->Synchronise();
	MarkWholeScreenDirty();
}

/** Takes the renderer down before its window changes or goes away. */
void VideoDriver_Win32World3D::ShutdownRuntime()
{
	this->landscape.reset();
	this->CancelOverlay();
	if (this->owner != nullptr) {
		std::string error;
		if (!this->owner->SetActive(false, error) || !this->owner->Shutdown(GetWorld3DCocoaViewAdapter().GetHandle().generation, error)) {
			Debug(Facility::Driver, Severity::Critical, "World3D renderer shutdown failed: {}", error);
			this->runtime_failed = true;
			World3D::ReportRendererFailure(error.empty() ? "World3D runtime shutdown failed" : error);
		}
		this->owner.reset();
	}
	World3D::SetRendererAvailable(false);
	this->runtime_active = false;
}

void VideoDriver_Win32World3D::Synchronise()
{
	if (this->owner == nullptr) return;
	const bool active = World3D::IsActive();
	if (active == this->runtime_active) return;

	if (!active) this->landscape.reset();
	std::string error;
	if (!this->owner->SetActive(active, error)) {
		this->Fail(error.empty() ? "World3D runtime activation failed" : error);
		return;
	}
	if (!active) this->CancelOverlay();
	this->runtime_active = active;
}

/** Stops the voxel view for good and leaves the reason for the player and the log. */
void VideoDriver_Win32World3D::Fail(std::string_view reason)
{
	GeneratedWorldReadiness().InvalidatePresentation(this->generation_ticket);
	Debug(Facility::Driver, Severity::Critical, "World3D native scene failure: {}", reason);
	this->landscape.reset();
	this->CancelOverlay();
	if (this->owner != nullptr) {
		std::string ignored;
		this->owner->SetActive(false, ignored);
		this->owner->Shutdown(GetWorld3DCocoaViewAdapter().GetHandle().generation, ignored);
		this->owner.reset();
	}
	World3D::SetRendererAvailable(false);
	this->runtime_active = false;
	this->runtime_failed = true;
	this->runtime_pending = false;
	World3D::ReportRendererFailure(reason);
}

void VideoDriver_Win32World3D::CancelOverlay()
{
	GeneratedWorldReadiness().InvalidatePresentation(this->generation_ticket);
	this->generation_ticket = this->generation_frame = 0;
	this->frame_discarded = false;
	this->landscape_source.reset();
	this->landscape_camera.reset();
	this->camera.reset();
	this->navigation_time = {};
	ReleaseWorld3DMouseCapture();
	if (this->overlay != nullptr) this->overlay->Reset(World3DIsMainThread());
	if (this->host != nullptr) ShowWindow(this->host, SW_HIDE);
	this->classic_redraw_pending = true;
}

/** Keeps the last presented frame because this one is not coherent. */
bool VideoDriver_Win32World3D::DiscardFrame()
{
	if (this->overlay != nullptr) this->overlay->Cancel(true);
	GeneratedWorldReadiness().InvalidatePresentation(this->generation_ticket);
	this->frame_discarded = true;
	return false;
}

bool VideoDriver_Win32World3D::IsOverlayCollecting() const
{
	return this->runtime_active && !this->runtime_failed && this->overlay != nullptr && this->overlay->IsCollecting();
}

bool VideoDriver_Win32World3D::BeginOverlayCollection()
{
	if (!World3DIsMainThread() || this->runtime_failed || !this->runtime_active || this->owner == nullptr) return false;
	Blitter *blitter = BlitterFactory::GetCurrentBlitter();
	const bool animated_gui = blitter->GetName() == "32bpp-anim";
	const auto palette_source = World3D::Snapshot::CurrentIndexedSourceStamp();
	if (animated_gui && (!palette_source.graphics_ready || palette_source.graphics_epoch == 0)) return this->DiscardFrame();

	const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
	const auto extent = this->Extent();
	const auto canvas = World3D::Backend::GuiCanvasCoordinates(extent, _screen.width, _screen.height);
	if (IsWorld3DGuiMatteObserverActive() || !this->buffer_locked || _screen.dst_ptr == nullptr || !canvas || !GetWorld3DCocoaViewAdapter().Probe(handle)) {
		this->Fail("World3D overlay collection admission failed");
		return false;
	}
	if (this->overlay == nullptr) this->overlay = std::make_unique<World3DGuiRuntimeOverlayCollector>();
	if (this->overlay->IsCollecting()) {
		this->Fail("World3D overlay collector was already active");
		return false;
	}

	/* CPU workers can prepare while the original GUI is being drawn. */
	if ((!HasModalProgress() || IsPreparingGeneratedWorld()) && !World3D::IsDebugFreeFly()) {
		const auto viewport = World3D::GetNativeStrategyViewport();
		const auto frame = viewport ? World3D::GetStrategyFrameCamera(*viewport) : std::nullopt;
		const auto source = World3D::Snapshot::LatestTickSnapshot();
		if (!source) return this->DiscardFrame();
		if (!frame || frame->viewport.generation != handle.generation) {
			this->Fail("landscape preparation input missing or stale");
			return false;
		}
		try {
			if (this->landscape && !this->landscape->MatchesSource(*source)) this->landscape.reset();
			if (!this->landscape) this->landscape = std::make_unique<World3DLandscapeRuntime>(*this->owner, extent, source);
			const auto focus = World3D::GetStrategyKeyboardFocus();
			const Window *window = FindWindowFromPt(_cursor.pos.x, _cursor.pos.y);
			const bool world = window != nullptr && window->window_class == WindowClass::MainWindow && IsPtInWindowViewport(window, _cursor.pos.x, _cursor.pos.y) != nullptr;
			const uint64_t now = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
			World3D::Picking::InspectionInputFrame input;
			input.sample.pointer = World3D::Backend::ToLogical({_cursor.pos.x, _cursor.pos.y}, *canvas);
			input.sample.route.consumer = world ? World3D::Backend::PointerConsumer::World : World3D::Backend::PointerConsumer::Window;
			input.focused = this->has_focus && _cursor.in_window;
			bool gui_capture = false;
			for (const Window *w : Window::Iterate()) gui_capture |= w->mouse_capture_widget != INVALID_WIDGET || w->flags.Test(WindowFlag::Dragging) || w->flags.Test(WindowFlag::SizingLeft) || w->flags.Test(WindowFlag::SizingRight);
			input.blocked = HasModalProgress() || focus.modal_open || focus.edit_box_focused || gui_capture || (_thd.place_mode & HT_DRAG_MASK) != HT_NONE;
			input.dragging = World3D::IsMouseCaptured() || _left_button_down || _right_button_down;
			input.under = World3DAltPressed();
			const auto capture = World3D::GetStrategyCapture(input.lifecycle_revision);
			this->landscape->UpdateInput(now, input, capture, viewport->extent, _screen.width, _screen.height, viewport->generation, source);
			const auto prepared = this->landscape->Prepare(source, frame->matrices, false);
			if (!prepared) {
				this->Fail(prepared.GetError().DebugMessage());
				return false;
			}
		} catch (const std::exception &failure) {
			this->Fail(failure.what());
			return false;
		}
	}

	const auto status = this->overlay->Begin({blitter, static_cast<uint8_t *>(_screen.dst_ptr), static_cast<uint32_t>(_screen.width), static_cast<uint32_t>(_screen.height), static_cast<uint32_t>(_screen.pitch),
		extent.logical_width, extent.logical_height, extent.drawable_width, extent.drawable_height, handle.generation, {0, 0, _screen.width, _screen.height}, true, animated_gui ? palette_source.graphics_epoch : 0});
	if (status.error != World3DGuiRuntimeOverlayError::None) {
		this->Fail("World3D overlay collector begin failed");
		return false;
	}
	this->frame_discarded = false;
	return true;
}

void VideoDriver_Win32World3D::EndOverlayCollection()
{
	if (this->overlay == nullptr || !this->overlay->IsCollecting()) return;
	const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
	const auto extent = this->Extent();
	const bool animated_gui = BlitterFactory::GetCurrentBlitter()->GetName() == "32bpp-anim";
	const auto palette_source = World3D::Snapshot::CurrentIndexedSourceStamp();
	const auto status = this->overlay->End({extent.logical_width, extent.logical_height, extent.drawable_width, extent.drawable_height, handle.generation, World3DIsMainThread(), animated_gui ? palette_source.graphics_epoch : 0});
	if (animated_gui && status.error == World3DGuiRuntimeOverlayError::InvalidInput) {
		this->DiscardFrame();
		return;
	}
	if (status.error != World3DGuiRuntimeOverlayError::None) {
		this->Fail("World3D overlay collector end failed: " + DescribeWorld3DGuiRuntimeOverlayStatus(status));
		return;
	}

	/* UpdateWindows calls this while game state is protected. Present reads
	 * only these immutable values after that lock has been released. */
	if (HasModalProgress() && !IsPreparingGeneratedWorld()) return;
	this->camera.reset();
	this->landscape_source.reset();
	this->landscape_camera.reset();
	if (World3D::IsDebugFreeFly()) return;

	const auto viewport = World3D::GetNativeStrategyViewport();
	const auto frame = viewport ? World3D::GetStrategyFrameCamera(*viewport) : std::nullopt;
	if (!frame || frame->viewport.generation != handle.generation) {
		this->Fail("strategy camera snapshot was missing or stale");
		return;
	}
	this->landscape_source = World3D::Snapshot::LatestTickSnapshot();
	this->landscape_camera = frame->matrices;
	this->generation_ticket = this->landscape_source ? GeneratedWorldReadiness().PendingWorld(this->landscape_source->world_epoch) : 0;
	this->generation_frame = GeneratedWorldReadiness().Arm(this->generation_ticket, this->landscape_source, handle.generation, frame->matrices);
	const auto &view = frame->camera;
	const auto &rect = frame->viewport.logical;
	const auto device = World3D::Backend::ToDrawableRect(rect, frame->viewport.extent);
	this->camera = World3DRuntimeCamera{handle.generation,
		{frame->position.x, frame->position.y, frame->position.z}, {view.target.x, view.target.y, view.target.z},
		view.fov, view.near_plane, view.far_plane,
		{uint32_t(rect.left), uint32_t(rect.top), uint32_t(rect.left + rect.width), uint32_t(rect.top + rect.height)},
		{uint32_t(device.left), uint32_t(device.top), uint32_t(device.left + device.width), uint32_t(device.top + device.height)}};
}

bool VideoDriver_Win32World3D::FinalizeOverlay()
{
	if (this->overlay == nullptr || !this->overlay->IsPending()) return !this->frame_discarded;
	const auto source = World3D::Snapshot::CurrentIndexedSourceStamp();
	const auto palette = this->gui_palette;
	const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
	const auto extent = this->Extent();
	if (!source.graphics_ready || source.graphics_epoch == 0 || !palette || palette->graphics_epoch != source.graphics_epoch ||
			!GetWorld3DCocoaViewAdapter().Probe(handle) || extent.logical_width == 0 || extent.logical_height == 0) return this->DiscardFrame();
	const auto status = this->overlay->FinalizeAnimated(BlitterFactory::GetCurrentBlitter(), *palette,
		{extent.logical_width, extent.logical_height, extent.drawable_width, extent.drawable_height, handle.generation, true, source.graphics_epoch});
	if (status.error != World3DGuiRuntimeOverlayError::None) return this->DiscardFrame();
	this->frame_discarded = false;
	return true;
}

bool VideoDriver_Win32World3D::PresentOverlay()
{
	if (this->frame_discarded || this->overlay == nullptr || !this->runtime_active || this->owner == nullptr) return false;
	World3DGuiRuntimeOverlayError consume_error;
	auto publication = this->overlay->Consume(World3DIsMainThread(), consume_error);
	if (consume_error != World3DGuiRuntimeOverlayError::None || !publication) {
		this->Fail("World3D overlay publication was missing");
		return false;
	}
	if (publication->graphics_epoch != 0) {
		const auto source = World3D::Snapshot::CurrentIndexedSourceStamp();
		if (!source.graphics_ready || source.graphics_epoch != publication->graphics_epoch) return this->DiscardFrame();
	}
	const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
	const auto extent = this->Extent();
	const auto &picture = publication->overlay;
	if (!GetWorld3DCocoaViewAdapter().Probe(handle) || !ValidateWorld3DGuiAlphaOverlay(picture) || picture.generation != handle.generation ||
			picture.width != extent.drawable_width || picture.height != extent.drawable_height) {
		this->Fail("World3D overlay publication was stale or invalid");
		return false;
	}

	std::string error;
	bool presented;
	try {
		if (this->landscape_source && this->landscape_camera) {
			if (!this->landscape || !this->landscape->MatchesSource(*this->landscape_source)) {
				this->Fail("landscape was not prepared for this world");
				return false;
			}
			if (!this->landscape->ReadyForPresent()) return this->DiscardFrame();
			const auto updated = this->landscape->Commit();
			if (!updated) {
				this->Fail(updated.GetError().DebugMessage());
				return false;
			}
		}
		if (!IsWindowVisible(this->host)) ShowWindow(this->host, SW_SHOWNA);
		const World3DRuntimeOverlay runtime_overlay{picture.premultiplied_rgba.data(), picture.pitch, picture.height,
			{uint32_t(picture.dirty.left), uint32_t(picture.dirty.top), uint32_t(picture.dirty.right), uint32_t(picture.dirty.bottom)}, picture.generation};
		presented = this->camera ? this->owner->Present(runtime_overlay, *this->camera, error) : this->owner->Present(runtime_overlay, error);
		if (presented) {
			ProcessRenderGuard().RecordNativePresent();
			if (this->landscape && this->landscape_source && this->landscape_camera && this->camera) {
				const auto &viewport = this->camera->logical_viewport;
				this->landscape->CaptureInspection({this->landscape_source, {}, *this->landscape_camera, extent,
					{int32_t(viewport.left), int32_t(viewport.top), int32_t(viewport.right - viewport.left), int32_t(viewport.bottom - viewport.top)}, this->camera->generation});
			}
		}
	} catch (const std::exception &failure) {
		error = failure.what();
		presented = false;
	}
	if (!presented) {
		this->Fail(error.empty() ? "World3D overlay presentation failed" : error);
		return false;
	}
	if (!this->overlay->Recycle(std::move(*publication), true)) {
		this->Fail("World3D presented matte storage return failed");
		return false;
	}
	if (this->generation_frame != 0 && this->landscape && this->landscape_source) {
		const auto stats = this->landscape->Statistics();
		if (stats.render_batches != 0 && stats.ready_batches == stats.render_batches && stats.proxy_batches == 0 && stats.pending_jobs == 0 && stats.source_revision == this->landscape_source->revision) {
			GeneratedWorldReadiness().Presented(this->generation_ticket, this->generation_frame);
		}
	}
	static bool first_frame = true;
	if (first_frame) Debug(Facility::Driver, Severity::Critical, "World3D first frame presented");
	first_frame = false;
	return true;
}

/** Redraws the plain GUI after the overlay was given up. */
void VideoDriver_Win32World3D::RestoreClassic()
{
	if (!this->classic_redraw_pending) return;
	this->classic_redraw_pending = false;
	MarkWholeScreenDirty();
	::UpdateWindows();
}

/** Writes the frame rate to the log now and then, as this build is tried on machines we cannot see. */
void VideoDriver_Win32World3D::LogFrame(std::chrono::steady_clock::time_point start)
{
	const auto now = std::chrono::steady_clock::now();
	const auto milliseconds = [](auto duration) { return std::chrono::duration_cast<std::chrono::milliseconds>(duration).count(); };
	if (this->log_frames++ == 0) this->log_start = start;
	this->log_slowest = std::max(this->log_slowest, now - start);
	if (now - this->log_start < std::chrono::seconds(10)) return;
	Debug(Facility::Driver, Severity::Critical, "World3D {} frames in {} ms, slowest present {} ms", this->log_frames, milliseconds(now - this->log_start), milliseconds(this->log_slowest));
	this->log_frames = 0;
	this->log_slowest = {};
}

void VideoDriver_Win32World3D::Paint()
{
	if (this->runtime_active && this->frame_discarded) return;
	/* Tick deliberately skips GUI collection while an original mode switch is
	 * pending. Keep the last frame until the next coherent GUI and world. */
	if (_switch_mode != SwitchMode::None && !HasModalProgress()) return;
	if (!ProcessRenderGuard().RecordClassicWork(ClassicWork::GuiUpload)) return;
	if (IsIconic(this->main_wnd)) {
		this->CancelOverlay();
		return;
	}

	this->RestoreClassic();
	if (IsEmptyRect(this->dirty_rect)) return;
	{
		PerformanceMeasurer framerate(PerformanceElement::Video);
		const auto start = std::chrono::steady_clock::now();
		if (this->PresentOverlay()) {
			this->dirty_rect = {};
			this->LogFrame(start);
			return;
		}
	}
	if (this->runtime_active && this->frame_discarded) return;
	this->RestoreClassic();
	this->VideoDriver_Win32GDI::Paint();
}

void VideoDriver_Win32World3D::CheckPaletteAnim()
{
	const auto source = World3D::Snapshot::CurrentIndexedSourceStamp();
	if (!source.graphics_ready || (this->gui_palette && this->gui_palette->graphics_epoch != source.graphics_epoch)) this->gui_palette.reset();
	const bool force = (source.graphics_ready && source.graphics_epoch != 0 && !this->gui_palette) ||
		(source.source_epoch != 0 && source.source_epoch != this->palette_source_epoch);
	Palette palette;
	if (CopyPalette(palette, force)) {
		Blitter *blitter = BlitterFactory::GetCurrentBlitter();
		if (blitter->UsePaletteAnimation() == Blitter::PaletteAnimation::Blitter) blitter->PaletteAnimate(palette);

		std::array<uint8_t, 1024> rgba;
		for (size_t i = 0; i < 256; ++i) {
			const auto &colour = palette.palette[i];
			rgba[4 * i] = colour.r;
			rgba[4 * i + 1] = colour.g;
			rgba[4 * i + 2] = colour.b;
			rgba[4 * i + 3] = colour.a;
		}
		if (source.source_epoch != 0 && World3D::Snapshot::PublishIndexedPalette(source, rgba)) this->palette_source_epoch = source.source_epoch;
		const auto current = World3D::Snapshot::CurrentIndexedSourceStamp();
		if (source.graphics_ready && current.graphics_ready && source.graphics_epoch != 0 && source.graphics_epoch == current.graphics_epoch) {
			this->gui_palette = World3DGuiPaletteSample{rgba, source.graphics_epoch, ++this->gui_palette_revision};
		}
		this->MakeDirty(0, 0, _screen.width, _screen.height);
	}
	this->FinalizeOverlay();
}

void VideoDriver_Win32World3D::InputLoop()
{
	this->VideoDriver_Win32GDI::InputLoop();

	const bool was_active = this->runtime_active;
	this->Synchronise();
	if (was_active && !this->runtime_active) MarkWholeScreenDirty();

	const auto now = std::chrono::steady_clock::now();
	const auto viewport = World3D::GetNativeStrategyViewport();
	auto focus = World3D::GetStrategyKeyboardFocus();
	focus.viewport_active &= this->has_focus && !IsIconic(this->main_wnd);
	if (viewport && focus.viewport_active) {
		const double elapsed = this->navigation_time == std::chrono::steady_clock::time_point{} ? 0 : std::chrono::duration<double>(now - this->navigation_time).count();
		World3D::AdvanceStrategyNavigation(elapsed, _shift_pressed, focus, *viewport);
		this->navigation_time = now;
	} else {
		World3D::CancelStrategyNavigation();
		this->navigation_time = {};
	}
}

bool VideoDriver_Win32World3D::AllocateBackingStore(int w, int h, bool force)
{
	if (!this->VideoDriver_Win32GDI::AllocateBackingStore(w, h, force)) return false;
	/* Dragging a window border reports every step from inside a modal loop. Only
	 * the renderer's end is handled here; the main loop builds the next one. */
	if (this->owner != nullptr) this->ShutdownRuntime();
	else this->CancelOverlay();
	if (!this->runtime_failed) this->runtime_pending = true;
	return true;
}

void VideoDriver_Win32World3D::MainLoop()
{
	for (;;) {
		if (_exit_game) break;

		this->InitialiseRuntime();
		this->Tick();
		this->SleepTillNextTick();
	}
}

void VideoDriver_Win32World3D::Stop()
{
	this->ShutdownRuntime();
	this->VideoDriver_Win32GDI::Stop();
}

/**
 * Sees every message of the game window before the ordinary handler.
 * @return True if the message must not be handled any further.
 */
bool VideoDriver_Win32World3D::FilterMessage(UINT msg, WPARAM wparam, LPARAM lparam)
{
	const auto move_cursor = [&] {
		if (!_cursor.fix_at) _cursor.UpdateCursorPosition(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
	};
	const auto pointer = [&](World3D::StrategyPointerAction action) {
		return World3D::HandleNativeStrategyPointer(action, {_cursor.pos.x, _cursor.pos.y});
	};

	switch (msg) {
		case WM_LBUTTONDOWN:
		case WM_LBUTTONUP:
			move_cursor();
			return false;

		case WM_RBUTTONDOWN:
			move_cursor();
			if (!pointer(World3D::StrategyPointerAction::RotateBegin)) return false;
			SetCapture(this->main_wnd);
			return true;

		case WM_RBUTTONUP:
			pointer(World3D::StrategyPointerAction::End);
			return false;

		case WM_MBUTTONDOWN:
			move_cursor();
			if (pointer(World3D::StrategyPointerAction::PanBegin)) SetCapture(this->main_wnd);
			return true;

		case WM_MBUTTONUP:
			pointer(World3D::StrategyPointerAction::End);
			ReleaseCapture();
			return true;

		case WM_KEYUP:
		case WM_SYSKEYUP:
			World3D::HandleStrategyKeyUp(LOWORD(MapVirtualKey(static_cast<UINT>(wparam), MAPVK_VK_TO_CHAR)));
			return false;

		case WM_KILLFOCUS:
			ResetObjectToPlace();
			ReleaseWorld3DMouseCapture();
			return false;

		case WM_DESTROY:
			/* The child window is destroyed right after this message. */
			this->ShutdownRuntime();
			if (!this->runtime_failed) this->runtime_pending = true;
			if (this->host != nullptr) GetWorld3DCocoaViewAdapter().Invalidate();
			this->host = nullptr;
			return false;

		default:
			return false;
	}
}

void VideoDriver_Win32World3D::PointerMoved()
{
	if (World3D::IsMouseCaptured() && !World3D::IsDebugFreeFly()) {
		World3D::HandleNativeStrategyPointer(World3D::StrategyPointerAction::Drag, {_cursor.pos.x, _cursor.pos.y});
	}
}

bool VideoDriver_Win32World3D::CaptureComposedViewport(std::vector<Colour> &pixels, Dimension &size)
{
	const auto refuse = [](std::string_view stage) {
		Debug(Facility::Driver, Severity::Critical, "World3D composed screenshot failed: {}", stage);
		return false;
	};
	if (!World3DIsMainThread() || !this->runtime_active || this->owner == nullptr) return refuse("inactive");
	/* Rebuild exactly this requested frame without DrawMouseCursor. Reading
	 * the previous publication would retain its cursor and stale GUI pixels. */
	if (!this->BeginOverlayCollection()) return refuse("GUI collection");
	RedrawScreenRect(0, 0, _screen.width, _screen.height);
	DrawDirtyBlocks();
	NetworkDrawChatMessage();
	this->EndOverlayCollection();
	if (!this->FinalizeOverlay() || !this->PresentOverlay()) return refuse("presentation");
	std::vector<uint8_t> rgba;
	World3DRuntimeExtent extent{};
	std::string error;
	if (!this->owner->ReadbackRGBA8(rgba, extent, error)) return refuse(error);
	pixels.resize(size_t(extent.width) * extent.height);
	for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = Colour(rgba[4 * i], rgba[4 * i + 1], rgba[4 * i + 2]);
	size = {extent.width, extent.height};
	return true;
}

bool VideoDriver_Win32World3D::FocusWorld3DSelection()
{
	if (!World3DIsMainThread() || !this->runtime_active || this->runtime_failed || !this->landscape ||
			!World3D::IsActive() || World3D::IsDebugFreeFly() || World3D::IsMouseCaptured()) return false;
	const auto focus=World3D::GetStrategyKeyboardFocus();const auto viewport=World3D::GetNativeStrategyViewport();
	const auto current=World3D::Snapshot::LatestTickSnapshot();
	if(!viewport || !current || focus.modal_open || focus.edit_box_focused || current->world_epoch!=this->landscape->Epoch())return false;
	const auto bounds=this->landscape->SelectionBounds();if(!bounds)return false;
	const auto device=World3D::Backend::ToDrawableRect(viewport->logical,viewport->extent);
	return device.height>0 && World3D::CenterOnSelectionBounds(*bounds,float(device.width)/device.height);
}

Point VideoDriver_Win32World3D::World3DPlacementPoint(int x, int y)
{
	if(!World3DIsMainThread() || !this->has_focus || !this->runtime_active || this->runtime_failed ||
		!this->landscape || !World3D::IsActive() || World3D::IsMouseCaptured() || World3D::IsDebugFreeFly() || FindWindowFromPt(x,y)!=GetMainWindow())return {-1,-1};
	const auto focus=World3D::GetStrategyKeyboardFocus();const auto viewport=World3D::GetNativeStrategyViewport();const auto current=World3D::Snapshot::LatestTickSnapshot();
	if(!viewport || !current || focus.modal_open || focus.edit_box_focused || HasModalProgress())return {-1,-1};
	const auto hit=this->landscape->PickScene({x,y},viewport->extent,_screen.width,_screen.height,viewport->generation,current,World3DAltPressed());
	if(!hit || World3D::Snapshot::CurrentSourceKey(hit->key.category,hit->key.authoritative_id)!=hit->key)return {-1,-1};
	const auto point=World3D::WorldTransform::ToOpenTTD(World3D::Frontend::OriginalPlacementPosition(*hit,Map::SizeX()));
	if(!std::isfinite(point.x) || !std::isfinite(point.y) || point.x<0 || point.y<0 || point.x>=Map::SizeX()*TILE_SIZE || point.y>=Map::SizeY()*TILE_SIZE)return {-1,-1};
	return {int(point.x),int(point.y)};
}

bool VideoDriver_Win32World3D::InspectWorld3DTerrain(int x, int y)
{
	if (!World3DIsMainThread() || !this->runtime_active || this->runtime_failed || !this->landscape ||
			!World3D::IsActive() || World3D::IsDebugFreeFly() || World3D::IsMouseCaptured()) return false;
	const auto focus=World3D::GetStrategyKeyboardFocus();
	const auto viewport=World3D::GetNativeStrategyViewport();
	const auto current=World3D::Snapshot::LatestTickSnapshot();
	if (!viewport || !current || focus.modal_open || focus.edit_box_focused || current->width!=Map::SizeX() || current->height!=Map::SizeY()) return false;
	const auto hit=this->landscape->PickScene({x,y},viewport->extent,_screen.width,_screen.height,viewport->generation,current,World3DAltPressed());
	if(hit && hit->layer!=World3D::Picking::PickLayer::Terrain) {
		if(hit->route_surface && hit->key.authoritative_id<Map::Size()) {
			ShowLandInfo(TileIndex{hit->key.authoritative_id});this->landscape->SelectScene(*hit,true);return true;
		}
		/* An airport has one logical station root, but its native hangar tile
		 * opens the depot. Resolve the visible sub-part, not a second station. */
		if(hit->key.category==World3D::RenderObjectCategory::Station && World3D::Picking::ResolveObjectInspection(*hit,current->world_epoch)) {
			const auto point=World3D::WorldTransform::ToOpenTTD(hit->point);
			if(point.x>=0 && point.y>=0 && point.x<Map::SizeX()*TILE_SIZE && point.y<Map::SizeY()*TILE_SIZE) {
				const auto tile=TileVirtXY(int(point.x),int(point.y));
				if(IsHangarTile(tile) && Station::GetByTile(tile)->index.base()==hit->key.authoritative_id) {
					const bool opened=World3D::Picking::OpenObjectInspectionKey(World3D::Snapshot::CurrentSourceKey(World3D::RenderObjectCategory::Tile,tile.base()),current->world_epoch);
					this->landscape->SelectScene(*hit,opened);return opened;
				}
			}
		}
		const bool vehicle=hit->layer==World3D::Picking::PickLayer::Vehicle;
		const bool opened=vehicle?World3D::Picking::OpenVehicleInspection(*hit,current->world_epoch):World3D::Picking::OpenObjectInspection(*hit,current->world_epoch);
		auto selected=*hit;
		if(vehicle && opened)if(const auto id=World3D::Picking::ResolveVehicleInspection(*hit,current->world_epoch))selected.key=World3D::Snapshot::CurrentSourceKey(World3D::RenderObjectCategory::Vehicle,*id);
		this->landscape->SelectScene(selected,opened);
		return opened;
	}
	const auto tile=this->landscape->InspectTerrain({x,y},viewport->extent,_screen.width,_screen.height,viewport->generation,current,World3DAltPressed());
	if (!tile) return false;
	const auto native=TileXY(tile->x,tile->y);
	if (!IsValidTile(native)) return false;
	ShowLandInfo(native);
	return true;
}

bool VideoDriver_Win32World3D::ToggleWorld3DHover() {
	if(!World3DIsMainThread() || !this->has_focus || !World3D::IsActive() || !this->landscape)return false;
	const auto focus=World3D::GetStrategyKeyboardFocus();if(focus.modal_open || focus.edit_box_focused)return false;
	this->landscape->ToggleHover();return true;
}
bool VideoDriver_Win32World3D::NavigateWorld3DSelection(World3D::Picking::SelectionAction action) {
	if(!World3DIsMainThread() || !this->has_focus || !World3D::IsActive() || World3D::IsDebugFreeFly() || World3D::IsMouseCaptured() || _left_button_down || _right_button_down || !this->landscape)return false;
	const auto focus=World3D::GetStrategyKeyboardFocus();if(focus.modal_open || focus.edit_box_focused || (_thd.place_mode&HT_DRAG_MASK)!=HT_NONE)return false;
	const auto current=World3D::Snapshot::LatestTickSnapshot();if(!current || current->world_epoch!=this->landscape->Epoch())return false;
	const auto key=this->landscape->Navigate(action);if(!key)return false;
	if(action==World3D::Picking::SelectionAction::Focus)return this->FocusWorld3DSelection();
	if(action!=World3D::Picking::SelectionAction::Activate)return true;
	if(key->category==World3D::RenderObjectCategory::Vehicle)return World3D::Picking::OpenVehicleInspectionKey(*key,current->world_epoch);
	if(World3D::Picking::OpenObjectInspectionKey(*key,current->world_epoch))return true;
	if(key->category!=World3D::RenderObjectCategory::Tile || key->authoritative_id>=Map::Size() || World3D::Snapshot::CurrentSourceKey(key->category,key->authoritative_id)!=*key)return false;
	const TileIndex tile{key->authoritative_id};if(!IsValidTile(tile))return false;ShowLandInfo(tile);return true;
}
