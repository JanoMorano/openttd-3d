/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/**
 * @file cocoa_v.mm Code related to the cocoa video driver(s).
 *
 * @important Notice regarding all modifications!!!!!!!
 * There are certain limitations because the file is objective C++.
 * gdb has limitations.
 * C++ and objective C code can't be joined in all cases (classes stuff).
 * Read http://developer.apple.com/releasenotes/Cocoa/Objective-C++.html for more information.
 */

#if defined(WITH_COCOA) || defined(DOXYGEN_API)

#include "../../stdafx.h"
#include "../../os/macosx/macos.h"

#include "../../os/macosx/macos_objective_c.h"
#include "../../openttd.h"
#include "../../genworld.h"
#include "../../debug.h"
#include "../../error_func.h"
#include "../../core/geometry_func.hpp"
#include "../../core/math_func.hpp"
#include "cocoa_v.h"
#ifdef WITH_WORLD3D
#include "../../world3d/frontend/render_guard.h"
#include "../../world3d/frontend/launch_profile.h"
#endif
#include "world3d_landscape_journey_probe.h"
#include "cocoa_wnd.h"
#if defined(WITH_WORLD3D_ENGINE)
#include "world3d_cocoa_view_adapter.h"
#include "../../world3d/frontend/generation_readiness.h"
#include "world3d_frontend_probe.h"
#include "world3d_runtime_owner.h"
#include "world3d_surface_adapter_probe.h"
#include "world3d_desktop_interaction_probe.h"
#include "world3d_inspection_smoke.h"
#include "world3d_gui_frame_capture.h"
#include "world3d_gui_cursor_probe.h"
#include "world3d_gui_live_fixture.h"
#include "world3d_gui_matte_fixture.h"
#include "world3d_gui_runtime_overlay_integration.h"
#include "world3d_production_cycle_probe.h"
#include "world3d_lifecycle_focus_probe.h"
#include "../../world3d/world3d.h"
#include "../../world3d/backend/coordinates.h"
#include "../../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../../world3d/landscape/vs1_preview.h"
#include "../../world3d/picking/object_inspection.h"
#include "../../world3d/frontend/original_placement.h"
#include "../../station_map.h"
#include "../../station_base.h"
#include "../../world3d/picking/vehicle_inspection.h"
#include "../../world3d/picking/selection_focus.h"
#include "../../world3d/picking/inspection_input.h"
#include "../../viewport_func.h"
#include "../../tilehighlight_func.h"
#include "../../core/backup_type.hpp"
#include "../../map_type.h"
#include "../../tile_map.h"
#include "../../gui.h"
#include <fcntl.h>
#import <AVFoundation/AVFoundation.h>
#import <CoreVideo/CoreVideo.h>
#include "../../network/network.h"
#endif
#include "../../blitter/factory.hpp"
#include "../../framerate_type.h"
#include "../../gfx_func.h"
#include "../../thread.h"
#include "../../core/random_func.hpp"
#include "../../progress.h"
#include "../../settings_type.h"
#include "../../window_func.h"
#include "../../window_gui.h"
#include <filesystem>
#include <unistd.h>

#import <sys/param.h> /* for MAXPATHLEN */
#import <sys/time.h> /* gettimeofday */
#import <QuartzCore/QuartzCore.h>

#if defined(WITH_WORLD3D_ENGINE)
/* W09-027 observation only: never selects the synthetic W06 scene. */
static bool IsWorld3DLandscapeTraceEnabled()
{
	const char *mode = std::getenv("OPENTTD_W09_027_TRACE");
	return mode != nullptr && std::string_view(mode) == "landscape-v1" && !IsWorld3DStrategyProbeEnabled();
}

/** Passive observer of verified composite frames, never an acceptance script. */
class World3DStrategyMovie {
	AVAssetWriter *writer = nil;
	AVAssetWriterInput *input = nil;
	AVAssetWriterInputPixelBufferAdaptor *adaptor = nil;
	FILE *telemetry = nullptr;
	World3DRuntimeExtent canvas{};
	double started = 0, last_frame = -1;
	uint64_t frames = 0;
	bool finishing = false;
	std::atomic<int> finished{0};

	static double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
	void Write(std::string_view json)
	{
		if (std::fwrite(json.data(), 1, json.size(), this->telemetry) != json.size() || std::fflush(this->telemetry) != 0)
			FatalError("W06 strategy telemetry write failed; no acceptance evidence.");
	}
	void Begin(World3DRuntimeExtent extent)
	{
		const std::filesystem::path directory(std::getenv("OUTPUT"));
		std::error_code error;
		std::filesystem::create_directories(directory, error);
		const auto movie = directory / "navigation.mov";
		if (error || std::filesystem::exists(movie)) FatalError("W06 recording output unavailable or already exists; preserve prior evidence.");
		const int fd = open((directory / "navigation-telemetry.jsonl").c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
		if (fd < 0) FatalError("W06 telemetry output already exists or cannot be created.");
		this->telemetry = fdopen(fd, "w");
		if (this->telemetry == nullptr) { close(fd); FatalError("W06 telemetry stream creation failed."); }
		NSError *writer_error = nil;
		this->writer = [[AVAssetWriter alloc] initWithURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:movie.c_str()]]
			fileType:AVFileTypeQuickTimeMovie error:&writer_error];
		if (this->writer == nil) FatalError("W06 movie writer creation failed.");
		this->canvas = extent;
		this->input = [[AVAssetWriterInput alloc] initWithMediaType:AVMediaTypeVideo outputSettings:@{
			AVVideoCodecKey: AVVideoCodecTypeH264, AVVideoWidthKey: @(extent.width), AVVideoHeightKey: @(extent.height),
			AVVideoCompressionPropertiesKey: @{AVVideoAverageBitRateKey: @8000000}}];
		this->input.expectsMediaDataInRealTime = YES;
		this->adaptor = [[AVAssetWriterInputPixelBufferAdaptor alloc] initWithAssetWriterInput:this->input sourcePixelBufferAttributes:@{
			(NSString *)kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
			(NSString *)kCVPixelBufferWidthKey: @(extent.width), (NSString *)kCVPixelBufferHeightKey: @(extent.height)}];
		if (![this->writer canAddInput:this->input]) FatalError("W06 movie writer rejected video input.");
		[this->writer addInput:this->input];
		if (![this->writer startWriting]) FatalError("W06 movie writer start failed.");
		[this->writer startSessionAtSourceTime:kCMTimeZero];
		this->started = Now();
		this->Write(fmt::format("{{\"type\":\"start\",\"monotonic_seconds\":{},\"width\":{},\"height\":{},\"scene\":\"{}\",\"acceptance\":\"NOT_ASSESSED\"}}\n",
			this->started, extent.width, extent.height, IsWorld3DLandscapeTraceEnabled() ? "VS-1 live landscape" : "SYNTHETIC W06"));
	}
public:
	~World3DStrategyMovie()
	{
		if (this->telemetry != nullptr) std::fclose(this->telemetry);
		[this->adaptor release]; [this->input release]; [this->writer release];
	}
	void Events()
	{
		if (this->writer == nil) return;
		for (const auto &event : TakeWorld3DStrategyNativeEvents()) {
			this->Write(fmt::format("{{\"type\":\"event\",\"monotonic_seconds\":{},\"elapsed\":{},\"action\":\"{}\",\"camera_accepted\":{},\"x\":{},\"y\":{},\"value\":{}}}\n",
				event.monotonic_seconds, event.monotonic_seconds - this->started, event.action,
				event.action.starts_with("route.") ? (event.accepted ? "true" : "false") : "null", event.x, event.y, event.value));
		}
	}
	void Frame(World3DRuntimeOwner &owner, std::string_view snapshot)
	{
		if (this->finishing) return;
		const double now = Now();
		const bool record = this->writer == nil || now - this->started - this->last_frame >= 1.0 / 30;
		std::vector<uint8_t> rgba;
		World3DRuntimeExtent extent{};
		World3DRuntimeFrameWitness witness{};
		std::string error;
		if (!owner.GetLastPresentWitness(witness, error)) FatalError("W06 present witness unavailable: {}", error);
		if (!record) {
			this->Write(fmt::format("{{\"type\":\"present\",\"monotonic_seconds\":{},\"elapsed\":{},\"generation\":{},\"present_sequence\":{},\"state\":{}}}\n",
				now, now - this->started, witness.generation, witness.present_sequence, snapshot));
			return;
		}
		if (!owner.ReadbackRGBA8(rgba, extent, error))
			FatalError("W06 verified composite readback failed: {}", error);
		if (this->writer == nil) this->Begin(extent);
		const auto elapsed = World3DStrategyProbeElapsed(this->started, Now());
		if (!elapsed || !this->input.readyForMoreMediaData) FatalError("W06 recording clock/backpressure failure; no dropped-frame acceptance.");
		CVPixelBufferRef buffer = nullptr;
		if (this->adaptor.pixelBufferPool == nullptr || CVPixelBufferPoolCreatePixelBuffer(kCFAllocatorDefault, this->adaptor.pixelBufferPool, &buffer) != kCVReturnSuccess)
			FatalError("W06 movie pixel buffer allocation failed.");
		if (CVPixelBufferLockBaseAddress(buffer, 0) != kCVReturnSuccess) { CVPixelBufferRelease(buffer); FatalError("W06 pixel buffer lock failed."); }
		const size_t pitch = CVPixelBufferGetBytesPerRow(buffer);
		const bool copied = World3DStrategyCopyBgra(rgba, extent.width, extent.height,
			{static_cast<uint8_t *>(CVPixelBufferGetBaseAddress(buffer)), pitch * this->canvas.height}, this->canvas.width, this->canvas.height, pitch);
		CVPixelBufferUnlockBaseAddress(buffer, 0);
		const CMTime pts = CMTimeMakeWithSeconds(*elapsed, 1000000);
		const bool appended = copied && [this->adaptor appendPixelBuffer:buffer withPresentationTime:pts];
		CVPixelBufferRelease(buffer);
		if (!appended) FatalError("W06 movie frame conversion/append failed; partial artifacts retained.");
		this->last_frame = *elapsed;
		++this->frames;
		this->Events();
		this->Write(fmt::format("{{\"type\":\"frame\",\"monotonic_seconds\":{},\"elapsed\":{},\"generation\":{},\"present_sequence\":{},\"source_width\":{},\"source_height\":{},\"state\":{}}}\n",
			this->started + *elapsed, *elapsed, witness.generation, witness.present_sequence, extent.width, extent.height, snapshot));
		if (*elapsed >= 60) {
			this->finishing = true;
			[this->writer endSessionAtSourceTime:pts];
			[this->input markAsFinished];
			auto *observer = this;
			[this->writer finishWritingWithCompletionHandler:^{ observer->finished.store(observer->writer.status == AVAssetWriterStatusCompleted ? 1 : -1); }];
		}
	}
	bool Done()
	{
		this->Events();
		const int status = this->finished.load();
		if (status < 0) FatalError("W06 movie finalization failed; partial artifacts retained.");
		if (status == 0) return false;
		this->Write(fmt::format("{{\"type\":\"finish\",\"elapsed\":{},\"frames\":{},\"writer_completed\":true,\"acceptance\":\"NOT_ASSESSED\"}}\n", this->last_frame, this->frames));
		return true;
	}
};

static World3DStrategyMovie &GetWorld3DStrategyMovie()
{
	static World3DStrategyMovie movie;
	return movie;
}

static bool IsW02007FrameLimitEnabled()
{
	const char *value = std::getenv("OPENTTD_W02_007_FRAME_LIMIT");
	return value != nullptr && std::strcmp(value, "100") == 0;
}

static bool IsW02011CaptureProbeEnabled()
{
	const char *value = std::getenv("OPENTTD_W02_011_CAPTURE_PROBE");
	return value != nullptr && std::strcmp(value, "capture-v1") == 0;
}

static uint32_t GetW02011HostWindowCount()
{
	uint32_t count = 0;
	for (NSWindow *window in [NSApp windows]) {
		if ([window isKindOfClass:[OTTD_CocoaWindow class]]) ++count;
	}
	return count;
}

static uint64_t GetW02011HostViewIdentity(void *view)
{
	static void *current_view = nullptr;
	static uint64_t identity = 0;
	if (view != current_view) {
		current_view = view;
		++identity;
	}
	return identity;
}

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
static uint64_t W02014TokenDigest(uint64_t generation, uint64_t present_sequence, uint64_t pid, uint64_t window_number)
{
	uint64_t digest = 1469598103934665603ULL;
	for (uint64_t value : {generation, present_sequence, pid, window_number}) {
		digest ^= value;
		digest *= 1099511628211ULL;
	}
	return digest == 0 ? 1 : digest;
}
#endif

static World3DLifecycleFocusFrame GetWorld3DLifecycleFocusFrame(VideoDriver_Cocoa *driver, bool submitted, bool presented, uint64_t overlay_generation)
{
	const NSRect logical = driver->world3d_renderer_host == nil ? NSZeroRect : [driver->world3d_renderer_host bounds];
	const NSRect backing = driver->world3d_renderer_host == nil ? NSZeroRect : [driver->world3d_renderer_host convertRectToBacking:logical];
	World3DLifecycleFocusFrame frame{};
	frame.generation = GetWorld3DCocoaViewAdapter().GetHandle().generation;
	frame.overlay_generation = overlay_generation;
	frame.logical_width = static_cast<uint32_t>(std::max<CGFloat>(logical.size.width, 0));
	frame.logical_height = static_cast<uint32_t>(std::max<CGFloat>(logical.size.height, 0));
	frame.backing_width = static_cast<uint32_t>(std::max<CGFloat>(backing.size.width, 0));
	frame.backing_height = static_cast<uint32_t>(std::max<CGFloat>(backing.size.height, 0));
	frame.owner_live = driver->world3d_runtime_owner != nullptr;
	frame.host_hidden = driver->world3d_renderer_host == nil || driver->world3d_renderer_host.hidden;
	frame.submitted = submitted;
	frame.presented = presented;
	frame.one_product_window = GetW02011HostWindowCount() == 1;
	frame.no_ogre_window = true;
	return frame;
}
#endif

bool _cocoa_video_started = false; ///< Is the Cocoa video driver running.
static Palette _local_palette; ///< Current palette to use for drawing.
extern bool _tab_is_down; ///< Is tab button pressed.

#if defined(WITH_WORLD3D_ENGINE)
/** Visual-only World3D host. Input remains with OTTD_CocoaView. */
@interface World3DRendererHostView : NSView
@end

@implementation World3DRendererHostView
- (NSView *)hitTest:(NSPoint)point
{
	return nil;
}

- (BOOL)acceptsFirstResponder
{
	return NO;
}
@end
#endif


/** List of common display/window sizes. */
static const Dimension _default_resolutions[] = {
	{  640,  480 },
	{  800,  600 },
	{ 1024,  768 },
	{ 1152,  864 },
	{ 1280,  800 },
	{ 1280,  960 },
	{ 1280, 1024 },
	{ 1400, 1050 },
	{ 1600, 1200 },
	{ 1680, 1050 },
	{ 1920, 1200 },
	{ 2560, 1440 }
};


/**
 * Create the video driver.
 * @param uses_hardware_acceleration Whether hardware acceleration is used by this driver.
 * @param supports_animation_buffer Whether this driver supports a hardware accelerated animation buffer.
 */
VideoDriver_Cocoa::VideoDriver_Cocoa(bool uses_hardware_acceleration, bool supports_animation_buffer)
	: VideoDriver(uses_hardware_acceleration, supports_animation_buffer)
{
	this->setup         = false;
	this->buffer_locked = false;

	this->refresh_sys_sprites = true;

	this->window    = nil;
	this->cocoaview = nil;
	this->delegate  = nil;

#if defined(WITH_WORLD3D_ENGINE)
	this->world3d_renderer_host = nil;
	this->world3d_runtime_active = false;
	this->world3d_runtime_failed = false;
	this->world3d_runtime_recreate_pending = false;
	this->world3d_runtime_reactivate_pending = false;
#endif

	this->colour_space = nullptr;

	this->dirty_rect = {};
}

bool VideoDriver_Cocoa::SetMouseLocked(bool locked)
{
	const CGError error = CGAssociateMouseAndMouseCursorPosition(!locked);
#if defined(WITH_WORLD3D_ENGINE)
	GetWorld3DLifecycleFocusProbe().WitnessMouseAssociation(static_cast<uint64_t>(getpid()), static_cast<uint64_t>(this->window.windowNumber), locked, error == kCGErrorSuccess);
#endif
	return error == kCGErrorSuccess;
}

#if defined(WITH_WORLD3D_ENGINE)
void VideoDriver_Cocoa::InitialiseWorld3DRuntime()
{
	if (World3D::Frontend::ProcessRenderGuard().VoxelUiEnabled()) {
		if (this->world3d_frontend != nullptr || this->world3d_runtime_failed) return;
		const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
		std::string error;
		this->world3d_frontend = std::make_unique<World3DFrontend>();
		if (!this->world3d_frontend->Start([NSBundle.mainBundle.executablePath fileSystemRepresentation], this->world3d_renderer_host, handle.generation, error) ||
			!this->world3d_frontend->StartMenu([NSBundle.mainBundle.executablePath fileSystemRepresentation], error)) {
			World3D::Frontend::RecordLaunchFailure(error); this->world3d_runtime_failed = true; _exit_game = true;
		}
		return;
	}
	if (this->world3d_runtime_owner != nullptr || this->world3d_runtime_failed) return;

	const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
	const NSRect logical = [this->world3d_renderer_host bounds];
	const NSRect drawable = [this->world3d_renderer_host convertRectToBacking:logical];
	Blitter *blitter = BlitterFactory::GetCurrentBlitter();
	NSString *executable = [[NSBundle mainBundle] executablePath];
	const bool zero_extent = logical.size.width <= 0 || logical.size.height <= 0 || drawable.size.width <= 0 || drawable.size.height <= 0 || _screen.width <= 0 || _screen.height <= 0;
	if (zero_extent) {
		this->world3d_runtime_recreate_pending = true;
		[ this->world3d_renderer_host setHidden:YES ];
		return;
	}
	const bool supported_gui_blitter = blitter != nullptr && blitter->GetScreenDepth() == 32 &&
		((blitter->GetName() == "32bpp-simple" && blitter->UsePaletteAnimation() == Blitter::PaletteAnimation::None) ||
		(blitter->GetName() == "32bpp-anim" && blitter->UsePaletteAnimation() == Blitter::PaletteAnimation::Blitter));
	if (![NSThread isMainThread] || this->GetName() != "cocoa" || this->world3d_renderer_host == nil || executable == nil || !supported_gui_blitter ||
		!GetWorld3DCocoaViewAdapter().Probe(handle) || handle.view != this->cocoaview ||
		_screen.dst_ptr == nullptr || !World3D::Backend::GuiCanvasCoordinates({uint32_t(logical.size.width), uint32_t(logical.size.height), uint32_t(drawable.size.width), uint32_t(drawable.size.height)}, _screen.width, _screen.height) || _screen.pitch < _screen.width) {
		this->world3d_runtime_failed = true;
		World3D::ReportRendererFailure("Cocoa World3D runtime host admission failed");
		return;
	}

	/* W04-010: the surface-adapter evidence run drives the same borrowed view
	 * through the facade instead of the ordinary runtime; both presenting to
	 * one view at once is what the probe must avoid. */
	if (IsWorld3DSurfaceAdapterProbeEnabled()) {
		RunWorld3DSurfaceAdapterProbe(this->world3d_renderer_host, this->window, [executable fileSystemRepresentation]);
		return;
	}

	this->world3d_runtime_owner = std::make_unique<World3DRuntimeOwner>();
	std::string error;
	if (!this->world3d_runtime_owner->Initialise([executable fileSystemRepresentation], reinterpret_cast<uintptr_t>(this->world3d_renderer_host),
			{static_cast<uint32_t>(logical.size.width), static_cast<uint32_t>(logical.size.height)},
			{static_cast<uint32_t>(drawable.size.width), static_cast<uint32_t>(drawable.size.height)}, handle.generation, error)) {
		Debug(Facility::Driver, Severity::Critical, "W02-015 renderer owner initialisation failed: {}", error);
		this->world3d_runtime_owner.reset();
		this->world3d_runtime_failed = true;
		[ this->world3d_renderer_host setHidden:YES ];
		if(World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled())World3D::ReportRendererFailure(error);
		return;
	}

	Debug(Facility::Driver, Severity::Critical, "W02-015 renderer owner initialised on the Cocoa main thread: generation={} logical={}x{} drawable={}x{}", handle.generation, static_cast<uint32_t>(logical.size.width), static_cast<uint32_t>(logical.size.height), static_cast<uint32_t>(drawable.size.width), static_cast<uint32_t>(drawable.size.height));
	if (World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled()) {
		if (!World3D::RestoreActiveAfterRendererRecreation(true)) {
			this->FailWorld3DGuiRuntimeOverlay("original GUI could not activate voxel world"); return;
		}
		World3D::Snapshot::PublishAfterGameTick();
		this->SynchronizeWorld3DRuntimeActiveState();
	}
}

void VideoDriver_Cocoa::RestoreWorld3DRuntimeAfterBackingStore(bool requested_active)
{
	if (!this->world3d_runtime_recreate_pending || this->world3d_runtime_failed) return;
	if (_screen.width <= 0 || _screen.height <= 0 || _screen.dst_ptr == nullptr) return;
	this->InitialiseWorld3DRuntime();
	if (this->world3d_runtime_owner == nullptr) {
		this->FailWorld3DGuiRuntimeOverlay("Cocoa World3D runtime recreation failed after backing-store replacement");
		return;
	}
	if (!requested_active) {
		this->world3d_runtime_recreate_pending = false;
		this->world3d_runtime_reactivate_pending = false;
		return;
	}
	if (!World3D::RestoreActiveAfterRendererRecreation(true)) {
		this->FailWorld3DGuiRuntimeOverlay("Cocoa World3D runtime recreation could not restore active state");
		return;
	}

	std::string error;
	if (!this->world3d_runtime_owner->SetActive(true, error)) {
		this->FailWorld3DGuiRuntimeOverlay(error.empty() ? "Cocoa World3D runtime reactivation failed after backing-store replacement" : error);
		return;
	}
	this->world3d_runtime_active = true;
	this->world3d_runtime_recreate_pending = false;
	this->world3d_runtime_reactivate_pending = false;
	[ this->world3d_renderer_host setHidden:YES ];
}

void VideoDriver_Cocoa::SynchronizeWorld3DRuntimeActiveState()
{
	if (this->world3d_runtime_owner == nullptr) return;

	const bool active = World3D::IsActive();
	if (active == this->world3d_runtime_active) return;

	if (!active) this->world3d_landscape_runtime.reset();
	std::string error;
	if (!this->world3d_runtime_owner->SetActive(active, error)) {
		Debug(Facility::Driver, Severity::Critical, "W02-015 renderer owner activation failed: {}", error);
		this->FailWorld3DGuiRuntimeOverlay(error.empty() ? "Cocoa World3D runtime activation failed" : error);
		return;
	}

	if (!active) this->CancelWorld3DGuiRuntimeOverlay();
	this->world3d_runtime_active = active;
	/* The host remains hidden until a matching overlay has passed validation. */
	[ this->world3d_renderer_host setHidden:YES ];
}

bool VideoDriver_Cocoa::CaptureComposedViewport(std::vector<Colour> &pixels, Dimension &size)
{
	if (![NSThread isMainThread] || !this->world3d_runtime_active || this->world3d_runtime_owner == nullptr) return false;
	/* Rebuild exactly this requested frame without DrawMouseCursor. Reading
	 * the previous publication would retain its cursor and stale GUI pixels. */
	if (!this->BeginWorld3DGuiRuntimeOverlayCollection()) return false;
	RedrawScreenRect(0, 0, _screen.width, _screen.height);
	DrawDirtyBlocks();
	NetworkDrawChatMessage();
	this->EndWorld3DGuiRuntimeOverlayCollection();
	if (!this->FinalizeWorld3DGuiRuntimeOverlay() || !this->PresentWorld3DGuiRuntimeOverlay()) return false;
	if (!this->world3d_runtime_active || this->world3d_runtime_owner == nullptr) return false;
	std::vector<uint8_t> rgba;
	World3DRuntimeExtent extent{};
	std::string error;
	if (!this->world3d_runtime_owner->ReadbackRGBA8(rgba, extent, error)) {
		Debug(Facility::Driver, Severity::Critical, "World3D composed screenshot failed: {}", error);
		return false;
	}
	pixels.resize(size_t(extent.width) * extent.height);
	for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = Colour(rgba[4 * i], rgba[4 * i + 1], rgba[4 * i + 2]);
	size = {extent.width, extent.height};
	return true;
}

void VideoDriver_Cocoa::ShutdownWorld3DRuntime()
{
	if (this->world3d_frontend != nullptr) {
		std::string error;
		if (!this->world3d_frontend->Stop(error)) World3D::Frontend::RecordLaunchFailure(error);
		this->world3d_frontend.reset();
	}
	this->world3d_landscape_runtime.reset();
	this->CancelWorld3DGuiRuntimeOverlay();
	if (this->world3d_runtime_owner != nullptr) {
		std::string error;
		if (!this->world3d_runtime_owner->SetActive(false, error)) {
			Debug(Facility::Driver, Severity::Critical, "W02-015 renderer owner deactivation failed: {}", error);
			this->world3d_runtime_owner.reset();
			this->world3d_runtime_failed = true;
			this->world3d_runtime_recreate_pending = false;
			this->world3d_runtime_reactivate_pending = false;
			this->world3d_runtime_active = false;
			World3D::ReportRendererFailure(error.empty() ? "Cocoa World3D runtime deactivation failed" : error);
			return;
		}
		const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
		const bool shutdown_succeeded = this->world3d_runtime_owner->Shutdown(handle.generation, error);
		GetWorld3DProductionCycleProbe().WitnessShutdown(this->world3d_runtime_owner.get(), shutdown_succeeded, handle.generation, reinterpret_cast<uintptr_t>(this->window));
		FinishWorld3DLandscapeJourney(this);
		if (!shutdown_succeeded) {
			Debug(Facility::Driver, Severity::Critical, "W02-015 renderer owner shutdown failed: {}", error);
			this->world3d_runtime_failed = true;
			this->world3d_runtime_recreate_pending = false;
			this->world3d_runtime_reactivate_pending = false;
			World3D::ReportRendererFailure(error.empty() ? "Cocoa World3D runtime shutdown failed" : error);
		}
		this->world3d_runtime_owner.reset();
	}
	World3D::SetRendererAvailable(false);
	this->world3d_runtime_active = false;
	if (this->world3d_renderer_host != nil) [ this->world3d_renderer_host setHidden:YES ];
}

void VideoDriver_Cocoa::FailWorld3DGuiRuntimeOverlay(std::string_view reason)
{
	GeneratedWorldReadiness().InvalidatePresentation(this->world3d_generation_ticket);
	Debug(Facility::Driver, Severity::Critical, "W09-027 native scene failure: {}", reason);
	this->world3d_landscape_runtime.reset();
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
	World3DLifecycleFocusW02014NativeFailureWitness native_failure{};
	bool has_native_failure = false;
	if (this->world3d_runtime_owner != nullptr) {
		World3DRuntimeW02014FailureWitness owner_failure{};
		std::string witness_error;
		if (this->world3d_runtime_owner->GetLastW02014FailureWitness(owner_failure, witness_error)) {
			native_failure = {owner_failure.generation, owner_failure.present_sequence, owner_failure.token_digest, owner_failure.device_registry_id_before, owner_failure.device_registry_id_after, owner_failure.render_one_frame_entered, owner_failure.next_drawable_call_delta, owner_failure.next_drawable_returned_nil, owner_failure.device_restored, owner_failure.frame_aborted, owner_failure.complete};
			has_native_failure = IsWorld3DLifecycleFocusW02014NativeFailureWitnessComplete(native_failure);
		}
	}
#endif
	const bool capture_released = this->CancelWorld3DGuiRuntimeOverlay();
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
	if (has_native_failure) {
		GetWorld3DLifecycleFocusProbe().WitnessW02014NativeFailure(native_failure, capture_released);
	} else {
		GetWorld3DLifecycleFocusProbe().WitnessFailure(std::string(reason).c_str(), capture_released);
	}
#else
	GetWorld3DLifecycleFocusProbe().WitnessFailure(std::string(reason).c_str(), capture_released);
#endif
	if (this->world3d_runtime_owner != nullptr) {
		std::string ignored;
		this->world3d_runtime_owner->SetActive(false, ignored);
		const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
		this->world3d_runtime_owner->Shutdown(handle.generation, ignored);
		this->world3d_runtime_owner.reset();
	}
	World3D::SetRendererAvailable(false);
	this->world3d_runtime_active = false;
	this->world3d_runtime_failed = true;
	this->world3d_runtime_recreate_pending = false;
	this->world3d_runtime_reactivate_pending = false;
	if (this->world3d_renderer_host != nil) [ this->world3d_renderer_host setHidden:YES ];
	World3D::ReportRendererFailure(reason);
}

bool VideoDriver_Cocoa::CancelWorld3DGuiRuntimeOverlay()
{
	GeneratedWorldReadiness().InvalidatePresentation(this->world3d_generation_ticket);
	this->world3d_generation_ticket = this->world3d_generation_frame = 0;
	this->world3d_gui_frame_discarded = false;
	this->world3d_landscape_source.reset();
	this->world3d_landscape_camera.reset();
	this->world3d_camera_snapshot.reset();
	this->world3d_navigation_time = {};
	this->world3d_navigation_dt = 0;
	this->world3d_strategy_frame_telemetry.clear();
	const bool capture_released = ReleaseWorld3DMouseCapture();
	if (this->world3d_gui_runtime_overlay != nullptr) this->world3d_gui_runtime_overlay->Reset([NSThread isMainThread]);
	if (this->world3d_renderer_host != nil) [ this->world3d_renderer_host setHidden:YES ];
	this->world3d_classic_redraw_pending = true;
	return capture_released;
}

bool VideoDriver_Cocoa::PrepareWorld3DRendererHostForPresent()
{
	const bool host_attached = this->world3d_renderer_host != nil && this->window != nil && this->world3d_renderer_host.window == this->window;
	if (![NSThread isMainThread] || !host_attached) {
		this->FailWorld3DGuiRuntimeOverlay(![NSThread isMainThread] ? "Cocoa World3D renderer host presentation was not on the main thread" : "Cocoa World3D renderer host was not attached to its window");
		return false;
	}
	if (this->world3d_renderer_host.hidden) {
		[ this->world3d_renderer_host setHidden:NO ];
		/* Commit the extant implicit transaction once for this real transition. */
		[CATransaction flush];
	}
	const bool host_attached_after_transition = this->world3d_renderer_host != nil && this->window != nil && this->world3d_renderer_host.window == this->window;
	if (!IsWorld3DRendererHostPresentationReady([NSThread isMainThread], host_attached_after_transition, this->world3d_renderer_host == nil || this->world3d_renderer_host.hiddenOrHasHiddenAncestor)) {
		this->FailWorld3DGuiRuntimeOverlay("Cocoa World3D renderer host remained hidden after visibility transition");
		return false;
	}
	const NSRect host_frame = [ this->world3d_renderer_host frame ];
	const NSRect view_bounds = [ this->cocoaview bounds ];
	if (!DoesWorld3DRendererHostCoverView(host_frame.origin.x, host_frame.origin.y, host_frame.size.width, host_frame.size.height, view_bounds.size.width, view_bounds.size.height)) {
		this->FailWorld3DGuiRuntimeOverlay("Cocoa World3D renderer host did not cover its wrapper view");
		return false;
	}
	return true;
}

bool VideoDriver_Cocoa::BeginWorld3DGuiRuntimeOverlayCollection()
{
	if (![NSThread isMainThread] || this->world3d_runtime_failed || !this->world3d_runtime_active || this->world3d_runtime_owner == nullptr || IsW02011CaptureProbeEnabled() || IsWorld3DGuiLiveFixtureProbeEnabled() || IsWorld3DGuiCursorProbeEnabled() || IsWorld3DGuiMatteFixtureProbeEnabled() || IsWorld3DGuiMatteFixtureActive()) return false;
	Blitter *blitter = BlitterFactory::GetCurrentBlitter();
	const bool animated_gui = blitter != nullptr && blitter->GetName() == "32bpp-anim";
	const auto palette_source = World3D::Snapshot::CurrentIndexedSourceStamp();
	if (animated_gui && (!palette_source.graphics_ready || palette_source.graphics_epoch == 0)) {
		if (this->world3d_gui_runtime_overlay) this->world3d_gui_runtime_overlay->Cancel(true);
		GeneratedWorldReadiness().InvalidatePresentation(this->world3d_generation_ticket);
		this->world3d_gui_frame_discarded = true;
		return false;
	}
	BeginWorld3DLandscapeJourneyFrame(this);
	if (IsWorld3DGuiMatteObserverActive()) {
		this->FailWorld3DGuiRuntimeOverlay("Cocoa World3D overlay observer was unexpectedly active");
		return false;
	}
	const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
	const NSRect logical = [this->cocoaview bounds];
	const NSRect drawable = [this->cocoaview convertRectToBacking:logical];
	if (!this->buffer_locked || this->cocoaview == nil || _screen.dst_ptr == nullptr || _screen.width <= 0 || _screen.height <= 0 || _screen.pitch < _screen.width || !GetWorld3DCocoaViewAdapter().Probe(handle) || handle.view != this->cocoaview || logical.size.width <= 0 || logical.size.height <= 0 || !World3D::Backend::GuiCanvasCoordinates({uint32_t(logical.size.width), uint32_t(logical.size.height), uint32_t(drawable.size.width), uint32_t(drawable.size.height)}, _screen.width, _screen.height)) {
		this->FailWorld3DGuiRuntimeOverlay("Cocoa World3D overlay collection admission failed");
		return false;
	}
	if (this->world3d_gui_runtime_overlay == nullptr) this->world3d_gui_runtime_overlay = std::make_unique<World3DGuiRuntimeOverlayCollector>();
	if (this->world3d_gui_runtime_overlay->IsCollecting()) {
		this->FailWorld3DGuiRuntimeOverlay("Cocoa World3D overlay collector was already active");
		return false;
	}
	/* CPU workers can prepare while the original GUI is being drawn. */
	if ((!HasModalProgress() || IsPreparingGeneratedWorld()) && !World3D::IsDebugFreeFly() && !IsWorld3DStrategyProbeEnabled()) {
		const auto viewport=World3D::GetNativeStrategyViewport();
		const auto frame=viewport?World3D::GetStrategyFrameCamera(*viewport):std::nullopt;
		const auto source=World3D::Snapshot::LatestTickSnapshot();
		if (!source) {
			this->world3d_gui_runtime_overlay->Cancel(true);
			GeneratedWorldReadiness().InvalidatePresentation(this->world3d_generation_ticket);
			this->world3d_gui_frame_discarded = true;
			return false;
		}
		if(!frame || frame->viewport.generation!=handle.generation) {this->FailWorld3DGuiRuntimeOverlay("Cocoa landscape preparation input missing or stale");return false;}
		try {
			if(this->world3d_landscape_runtime && !this->world3d_landscape_runtime->MatchesSource(*source))this->world3d_landscape_runtime.reset();
			if(!this->world3d_landscape_runtime)this->world3d_landscape_runtime=std::make_unique<World3DLandscapeRuntime>(*this->world3d_runtime_owner,World3D::Backend::SurfaceExtent{uint32_t(logical.size.width),uint32_t(logical.size.height),uint32_t(drawable.size.width),uint32_t(drawable.size.height)},source);
			const char *inspection_mode=std::getenv("OPENTTD_WORLD3D_INSPECTION_FIXTURE");
			const bool inspection=World3D::Picking::InspectionFixtureEnabled(inspection_mode?inspection_mode:"",World3D::Landscape::vs1_preview.Active());
			const auto canvas=World3D::Backend::GuiCanvasCoordinates(viewport->extent,_screen.width,_screen.height);
			const auto focus=World3D::GetStrategyKeyboardFocus();
			const Window *window=FindWindowFromPt(_cursor.pos.x,_cursor.pos.y);
			const bool world=window && window->window_class==WindowClass::MainWindow && IsPtInWindowViewport(window,_cursor.pos.x,_cursor.pos.y);
			const uint64_t now=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
			World3D::Picking::InspectionInputFrame input;
			input.sample.pointer=canvas?World3D::Backend::ToLogical({_cursor.pos.x,_cursor.pos.y},*canvas):World3D::Backend::LogicalPoint{NAN,NAN};
			input.sample.route.consumer=world?World3D::Backend::PointerConsumer::World:World3D::Backend::PointerConsumer::Window;
			input.focused=this->window.isKeyWindow && _cursor.in_window;
			bool gui_capture=false;
			for(const Window *owner:Window::Iterate())gui_capture|=owner->mouse_capture_widget!=INVALID_WIDGET || owner->flags.Test(WindowFlag::Dragging) || owner->flags.Test(WindowFlag::SizingLeft) || owner->flags.Test(WindowFlag::SizingRight);
			input.blocked=HasModalProgress() || focus.modal_open || focus.edit_box_focused || !canvas || gui_capture || (_thd.place_mode&HT_DRAG_MASK)!=HT_NONE;
			input.dragging=World3D::IsMouseCaptured() || _left_button_down || _right_button_down;
			input.under=([NSEvent modifierFlags]&NSEventModifierFlagOption)!=0;
			const auto capture=World3D::GetStrategyCapture(input.lifecycle_revision);
			this->world3d_landscape_runtime->UpdateInput(now,input,capture,viewport->extent,_screen.width,_screen.height,viewport->generation,source);
			const auto prepared=this->world3d_landscape_runtime->Prepare(source,frame->matrices,inspection);
			if(!prepared) {this->FailWorld3DGuiRuntimeOverlay(prepared.GetError().DebugMessage());return false;}
		} catch(const std::exception &failure) {this->FailWorld3DGuiRuntimeOverlay(failure.what());return false;}
	}
	const World3DGuiRuntimeOverlayStatus status = this->world3d_gui_runtime_overlay->Begin({blitter, static_cast<uint8_t *>(_screen.dst_ptr), static_cast<uint32_t>(_screen.width), static_cast<uint32_t>(_screen.height), static_cast<uint32_t>(_screen.pitch), static_cast<uint32_t>(logical.size.width), static_cast<uint32_t>(logical.size.height), static_cast<uint32_t>(drawable.size.width), static_cast<uint32_t>(drawable.size.height), handle.generation, {0, 0, _screen.width, _screen.height}, true, animated_gui ? palette_source.graphics_epoch : 0});
	if (status.error == World3DGuiRuntimeOverlayError::None) {
		this->world3d_gui_frame_discarded = false;
		/* World annotation is below every original GUI window/menu/tooltip. */
		if (!World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled() && !IsWorld3DStrategyProbeEnabled()) {
			DrawPixelInfo dpi = _screen;
			AutoRestoreBackup restore(_cur_dpi, &dpi);
			const auto stats = this->world3d_landscape_runtime ? this->world3d_landscape_runtime->Statistics() : World3D::Landscape::LandscapeSceneStats{};
			const char *inspection_mode=std::getenv("OPENTTD_WORLD3D_INSPECTION_FIXTURE");
			const bool inspection=World3D::Picking::InspectionFixtureEnabled(inspection_mode?inspection_mode:"",World3D::Landscape::vs1_preview.Active());
			DrawString(8, _screen.width - 8, 48, fmt::format("{} | terrain | water / road / tree proxies | ready {}/{} | loading {}", inspection?"INSPECTION FIXTURE":"VS-1", stats.ready_batches, stats.render_batches, stats.pending_jobs), TextColour::White);
		}
		return true;
	}
	this->FailWorld3DGuiRuntimeOverlay("Cocoa World3D overlay collector begin failed");
	return false;
}

void VideoDriver_Cocoa::EndWorld3DGuiRuntimeOverlayCollection()
{
	if (this->world3d_gui_runtime_overlay == nullptr || !this->world3d_gui_runtime_overlay->IsCollecting()) return;
	if (IsWorld3DStrategyProbeEnabled()) {
		if (Map::SizeX() != 512 || Map::SizeY() != 512) FatalError("W06 synthetic observer requires the approved512x512 fixture map.");
		DrawPixelInfo dpi = _screen;
		AutoRestoreBackup restore(_cur_dpi, &dpi);
		DrawString(8, _screen.width - 8, 48, "SYNTHETIC W06", TextColour::White);
	}
	const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
	const NSRect logical = [this->cocoaview bounds];
	const NSRect drawable = [this->cocoaview convertRectToBacking:logical];
	const bool animated_gui = BlitterFactory::GetCurrentBlitter()->GetName() == "32bpp-anim";
	const auto palette_source = World3D::Snapshot::CurrentIndexedSourceStamp();
	const World3DGuiRuntimeOverlayStatus status = this->world3d_gui_runtime_overlay->End({static_cast<uint32_t>(logical.size.width), static_cast<uint32_t>(logical.size.height), static_cast<uint32_t>(drawable.size.width), static_cast<uint32_t>(drawable.size.height), handle.generation, [NSThread isMainThread], animated_gui ? palette_source.graphics_epoch : 0});
	if (animated_gui && status.error == World3DGuiRuntimeOverlayError::InvalidInput) {
		this->world3d_gui_runtime_overlay->Cancel([NSThread isMainThread]);
		GeneratedWorldReadiness().InvalidatePresentation(this->world3d_generation_ticket);
		this->world3d_gui_frame_discarded = true;
		return;
	}
	if (status.error == World3DGuiRuntimeOverlayError::None) {
		/* UpdateWindows calls this while game state is protected. Present reads
		 * only this immutable value after that lock has been released. */
		if (HasModalProgress() && !IsPreparingGeneratedWorld() && World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled()) return;
		this->world3d_camera_snapshot.reset();
		this->world3d_landscape_source.reset();
		this->world3d_landscape_camera.reset();
		if (!World3D::IsDebugFreeFly()) {
			const auto viewport = World3D::GetNativeStrategyViewport();
			const auto frame = viewport ? World3D::GetStrategyFrameCamera(*viewport) : std::nullopt;
			if (!frame || frame->viewport.generation != handle.generation) {
				this->FailWorld3DGuiRuntimeOverlay("Cocoa strategy camera snapshot was missing or stale");
				return;
			}
			const auto &camera = frame->camera;
			if (!IsWorld3DStrategyProbeEnabled()) {
				this->world3d_landscape_source=World3D::Snapshot::LatestTickSnapshot();
				this->world3d_landscape_camera=frame->matrices;
				const auto source = this->world3d_landscape_source;
				this->world3d_generation_ticket = source ? GeneratedWorldReadiness().PendingWorld(source->world_epoch) : 0;
				this->world3d_generation_frame = GeneratedWorldReadiness().Arm(this->world3d_generation_ticket, source, handle.generation, frame->matrices);
			}
			const auto &rect = frame->viewport.logical;
			const auto device = World3D::Backend::ToDrawableRect(rect, frame->viewport.extent);
			if (IsWorld3DStrategyProbeEnabled() || IsWorld3DLandscapeTraceEnabled()) {
				const auto desired = World3D::GetStrategyCameraState(float(device.width) / device.height);
				if (!desired) FatalError("W06 desired camera snapshot missing.");
				const auto json_camera = [](const World3D::CameraState &state) {
					return fmt::format("{{\"target\":[{},{},{}],\"yaw\":{},\"pitch\":{},\"distance\":{},\"fov\":{},\"near\":{},\"far\":{}}}",
						state.target.x, state.target.y, state.target.z, state.yaw, state.pitch, state.distance, state.fov, state.near_plane, state.far_plane);
				};
				const auto focus = World3D::GetStrategyKeyboardFocus();
				this->world3d_strategy_frame_telemetry = fmt::format("{{\"desired\":{},\"presented\":{},\"logical_viewport\":[{},{},{},{}],\"drawable_viewport\":[{},{},{},{}],\"navigation_dt\":{},\"capture\":{},\"held_keys\":{},\"key_window\":{},\"edit_focus\":{},\"modal\":{}}}",
					json_camera(*desired), json_camera(camera), rect.left, rect.top, rect.width, rect.height,
					device.left, device.top, device.width, device.height, this->world3d_navigation_dt, World3D::IsMouseCaptured(),
					World3D::GetStrategyHeldKeys(), bool(this->window.isKeyWindow), focus.edit_box_focused, focus.modal_open);
			}
			this->world3d_camera_snapshot = World3DRuntimeCamera{handle.generation,
				{frame->position.x, frame->position.y, frame->position.z}, {camera.target.x, camera.target.y, camera.target.z},
				camera.fov, camera.near_plane, camera.far_plane,
				{uint32_t(rect.left), uint32_t(rect.top), uint32_t(rect.left + rect.width), uint32_t(rect.top + rect.height)},
				{uint32_t(device.left), uint32_t(device.top), uint32_t(device.left + device.width), uint32_t(device.top + device.height)}};
		}
		return;
	}
	this->FailWorld3DGuiRuntimeOverlay("Cocoa World3D overlay collector end failed: " + DescribeWorld3DGuiRuntimeOverlayStatus(status));
}

bool VideoDriver_Cocoa::FinalizeWorld3DGuiRuntimeOverlay()
{
	if (this->world3d_gui_runtime_overlay == nullptr || !this->world3d_gui_runtime_overlay->IsPending()) return !this->world3d_gui_frame_discarded;
	const bool main_thread = [NSThread isMainThread];
	const auto discard = [&] {
		this->world3d_gui_runtime_overlay->Cancel(main_thread);
		GeneratedWorldReadiness().InvalidatePresentation(this->world3d_generation_ticket);
		this->world3d_gui_frame_discarded = true;
		return false;
	};
	const auto source = World3D::Snapshot::CurrentIndexedSourceStamp();
	const auto palette = this->world3d_gui_palette;
	if (!main_thread || this->cocoaview == nil || !source.graphics_ready || source.graphics_epoch == 0 || !palette || palette->graphics_epoch != source.graphics_epoch) return discard();
	const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
	const NSRect logical = [this->cocoaview bounds];
	const NSRect drawable = [this->cocoaview convertRectToBacking:logical];
	if (!GetWorld3DCocoaViewAdapter().Probe(handle) || handle.view != this->cocoaview || logical.size.width <= 0 || logical.size.height <= 0 || drawable.size.width <= 0 || drawable.size.height <= 0) return discard();
	const auto status = this->world3d_gui_runtime_overlay->FinalizeAnimated(BlitterFactory::GetCurrentBlitter(), *palette,
		{uint32_t(logical.size.width), uint32_t(logical.size.height), uint32_t(drawable.size.width), uint32_t(drawable.size.height), handle.generation, true, source.graphics_epoch});
	const auto current = World3D::Snapshot::CurrentIndexedSourceStamp();
	if (status.error != World3DGuiRuntimeOverlayError::None || !current.graphics_ready || current.graphics_epoch != source.graphics_epoch) return discard();
	this->world3d_gui_frame_discarded = false;
	return true;
}

bool VideoDriver_Cocoa::FocusWorld3DSelection()
{
	if (![NSThread isMainThread] || !this->world3d_runtime_active || this->world3d_runtime_failed || !this->world3d_landscape_runtime ||
			!World3D::IsActive() || World3D::IsDebugFreeFly() || World3D::IsMouseCaptured()) return false;
	const auto focus=World3D::GetStrategyKeyboardFocus();const auto viewport=World3D::GetNativeStrategyViewport();
	const auto current=World3D::Snapshot::LatestTickSnapshot();
	if(!viewport || !current || focus.modal_open || focus.edit_box_focused || current->world_epoch!=this->world3d_landscape_runtime->Epoch())return false;
	const auto bounds=this->world3d_landscape_runtime->SelectionBounds();if(!bounds)return false;
	const auto device=World3D::Backend::ToDrawableRect(viewport->logical,viewport->extent);
	return device.height>0 && World3D::CenterOnSelectionBounds(*bounds,float(device.width)/device.height);
}

Point VideoDriver_Cocoa::World3DPlacementPoint(int x, int y)
{
	if(![NSThread isMainThread] || !this->window.isKeyWindow || !NSApp.isActive || !this->world3d_runtime_active || this->world3d_runtime_failed ||
		!this->world3d_landscape_runtime || !World3D::IsActive() || World3D::IsMouseCaptured() || World3D::IsDebugFreeFly() || FindWindowFromPt(x,y)!=GetMainWindow())return {-1,-1};
	const auto focus=World3D::GetStrategyKeyboardFocus();const auto viewport=World3D::GetNativeStrategyViewport();const auto current=World3D::Snapshot::LatestTickSnapshot();
	if(!viewport || !current || focus.modal_open || focus.edit_box_focused || HasModalProgress())return {-1,-1};
	const auto hit=this->world3d_landscape_runtime->PickScene({x,y},viewport->extent,_screen.width,_screen.height,viewport->generation,current,([NSEvent modifierFlags]&NSEventModifierFlagOption)!=0);
	if(!hit || World3D::Snapshot::CurrentSourceKey(hit->key.category,hit->key.authoritative_id)!=hit->key)return {-1,-1};
	const auto point=World3D::WorldTransform::ToOpenTTD(World3D::Frontend::OriginalPlacementPosition(*hit,Map::SizeX()));
	if(!std::isfinite(point.x) || !std::isfinite(point.y) || point.x<0 || point.y<0 || point.x>=Map::SizeX()*TILE_SIZE || point.y>=Map::SizeY()*TILE_SIZE)return {-1,-1};
	return {int(point.x),int(point.y)};
}

bool VideoDriver_Cocoa::InspectWorld3DTerrain(int x, int y)
{
	if (![NSThread isMainThread] || !this->world3d_runtime_active || this->world3d_runtime_failed || !this->world3d_landscape_runtime ||
			!World3D::IsActive() || World3D::IsDebugFreeFly() || World3D::IsMouseCaptured()) return false;
	const auto focus=World3D::GetStrategyKeyboardFocus();
	const auto viewport=World3D::GetNativeStrategyViewport();
	const auto current=World3D::Snapshot::LatestTickSnapshot();
	if (!viewport || !current || focus.modal_open || focus.edit_box_focused || current->width!=Map::SizeX() || current->height!=Map::SizeY()) return false;
	const auto hit=this->world3d_landscape_runtime->PickScene({x,y},viewport->extent,_screen.width,_screen.height,viewport->generation,current,([NSEvent modifierFlags]&NSEventModifierFlagOption)!=0);
	if(hit && hit->layer!=World3D::Picking::PickLayer::Terrain) {
		if(hit->route_surface && hit->key.authoritative_id<Map::Size()) {
			ShowLandInfo(TileIndex{hit->key.authoritative_id});this->world3d_landscape_runtime->SelectScene(*hit,true);return true;
		}
		/* An airport has one logical station root, but its native hangar tile
		 * opens the depot. Resolve the visible sub-part, not a second station. */
		if(hit->key.category==World3D::RenderObjectCategory::Station && World3D::Picking::ResolveObjectInspection(*hit,current->world_epoch)) {
			const auto point=World3D::WorldTransform::ToOpenTTD(hit->point);
			if(point.x>=0 && point.y>=0 && point.x<Map::SizeX()*TILE_SIZE && point.y<Map::SizeY()*TILE_SIZE) {
				const auto tile=TileVirtXY(int(point.x),int(point.y));
				if(IsHangarTile(tile) && Station::GetByTile(tile)->index.base()==hit->key.authoritative_id) {
					const bool opened=World3D::Picking::OpenObjectInspectionKey(World3D::Snapshot::CurrentSourceKey(World3D::RenderObjectCategory::Tile,tile.base()),current->world_epoch);
					this->world3d_landscape_runtime->SelectScene(*hit,opened);return opened;
				}
			}
		}
		const bool vehicle=hit->layer==World3D::Picking::PickLayer::Vehicle;
		const bool opened=vehicle?World3D::Picking::OpenVehicleInspection(*hit,current->world_epoch):World3D::Picking::OpenObjectInspection(*hit,current->world_epoch);
		auto selected=*hit;
		if(vehicle && opened)if(const auto id=World3D::Picking::ResolveVehicleInspection(*hit,current->world_epoch))selected.key=World3D::Snapshot::CurrentSourceKey(World3D::RenderObjectCategory::Vehicle,*id);
		this->world3d_landscape_runtime->SelectScene(selected,opened);
		return opened;
	}
	const auto tile=this->world3d_landscape_runtime->InspectTerrain({x,y},viewport->extent,_screen.width,_screen.height,viewport->generation,current,([NSEvent modifierFlags]&NSEventModifierFlagOption)!=0);
	if (!tile) return false;
	const auto native=TileXY(tile->x,tile->y);
	if (!IsValidTile(native)) return false;
	ShowLandInfo(native);
	return true;
}

bool VideoDriver_Cocoa::ToggleWorld3DHover() {
	if(![NSThread isMainThread] || !this->window.isKeyWindow || !World3D::IsActive() || !this->world3d_landscape_runtime)return false;
	const auto focus=World3D::GetStrategyKeyboardFocus();if(focus.modal_open || focus.edit_box_focused)return false;
	this->world3d_landscape_runtime->ToggleHover();return true;
}
bool VideoDriver_Cocoa::NavigateWorld3DSelection(World3D::Picking::SelectionAction action) {
	if(![NSThread isMainThread] || !this->window.isKeyWindow || !World3D::IsActive() || World3D::IsDebugFreeFly() || World3D::IsMouseCaptured() || _left_button_down || _right_button_down || !this->world3d_landscape_runtime)return false;
	const auto focus=World3D::GetStrategyKeyboardFocus();if(focus.modal_open || focus.edit_box_focused || (_thd.place_mode&HT_DRAG_MASK)!=HT_NONE)return false;
	const auto current=World3D::Snapshot::LatestTickSnapshot();if(!current || current->world_epoch!=this->world3d_landscape_runtime->Epoch())return false;
	const auto key=this->world3d_landscape_runtime->Navigate(action);if(!key)return false;
	if(action==World3D::Picking::SelectionAction::Focus)return this->FocusWorld3DSelection();
	if(action!=World3D::Picking::SelectionAction::Activate)return true;
	if(key->category==World3D::RenderObjectCategory::Vehicle)return World3D::Picking::OpenVehicleInspectionKey(*key,current->world_epoch);
	if(World3D::Picking::OpenObjectInspectionKey(*key,current->world_epoch))return true;
	if(key->category!=World3D::RenderObjectCategory::Tile || key->authoritative_id>=Map::Size() || World3D::Snapshot::CurrentSourceKey(key->category,key->authoritative_id)!=*key)return false;
	const TileIndex tile{key->authoritative_id};if(!IsValidTile(tile))return false;ShowLandInfo(tile);return true;
}

bool VideoDriver_Cocoa::PresentWorld3DGuiRuntimeOverlay()
{
	if (this->world3d_gui_frame_discarded) return false;
	if (this->world3d_gui_runtime_overlay == nullptr || !this->world3d_runtime_active || this->world3d_runtime_owner == nullptr || this->world3d_renderer_host == nil) return false;
	World3DGuiRuntimeOverlayError consume_error;
	auto publication = this->world3d_gui_runtime_overlay->Consume([NSThread isMainThread], consume_error);
	if (consume_error != World3DGuiRuntimeOverlayError::None) {
		this->FailWorld3DGuiRuntimeOverlay("Cocoa World3D overlay publication consume failed");
		return false;
	}
	if (!publication) {
		this->FailWorld3DGuiRuntimeOverlay("Cocoa World3D overlay publication was missing");
		return false;
	}
	if (publication->graphics_epoch != 0) {
		const auto source = World3D::Snapshot::CurrentIndexedSourceStamp();
		if (!source.graphics_ready || source.graphics_epoch != publication->graphics_epoch) {
			this->world3d_gui_runtime_overlay->Cancel([NSThread isMainThread]);
			GeneratedWorldReadiness().InvalidatePresentation(this->world3d_generation_ticket);
			this->world3d_gui_frame_discarded = true;
			return false;
		}
	}
	const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
	const NSRect drawable = [this->cocoaview convertRectToBacking:[this->cocoaview bounds]];
	const auto &overlay = publication->overlay;
	if (![NSThread isMainThread] || !GetWorld3DCocoaViewAdapter().Probe(handle) || handle.view != this->cocoaview || !ValidateWorld3DGuiAlphaOverlay(overlay) || overlay.generation != handle.generation || overlay.width != static_cast<uint32_t>(drawable.size.width) || overlay.height != static_cast<uint32_t>(drawable.size.height)) {
		this->FailWorld3DGuiRuntimeOverlay("Cocoa World3D overlay publication was stale or invalid");
		return false;
	}
	std::string error;
#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
	if (GetWorld3DLifecycleFocusProbe().TakeW02014NativeFaultArmRequest()) {
		World3DRuntimeFrameWitness current{};
		if (!this->world3d_runtime_owner->GetLastPresentWitness(current, error) || current.generation != overlay.generation || current.present_sequence == UINT64_MAX) {
			this->FailWorld3DGuiRuntimeOverlay(error.empty() ? "W02-014 test fault could not derive the next present sequence" : error);
			return false;
		}
		const uint64_t next_present_sequence = current.present_sequence + 1u;
		const World3DRuntimeW02014FaultArm arm{overlay.generation, next_present_sequence, W02014TokenDigest(overlay.generation, next_present_sequence, static_cast<uint64_t>(getpid()), static_cast<uint64_t>(this->window.windowNumber))};
		if (!this->world3d_runtime_owner->ArmW02014OneShotFault(arm, error)) {
			this->FailWorld3DGuiRuntimeOverlay(error.empty() ? "W02-014 test fault arm failed" : error);
			return false;
		}
	}
#endif
	if (this->world3d_landscape_source && this->world3d_landscape_camera) {
		try {
			if(!this->world3d_landscape_runtime || !this->world3d_landscape_runtime->MatchesSource(*this->world3d_landscape_source)) {this->FailWorld3DGuiRuntimeOverlay("Cocoa landscape was not prepared for this world");return false;}
			if(!this->world3d_landscape_runtime->ReadyForPresent()) {
				this->world3d_gui_runtime_overlay->Cancel(true);
				GeneratedWorldReadiness().InvalidatePresentation(this->world3d_generation_ticket);
				this->world3d_gui_frame_discarded=true;
				return false;
			}
			const auto updated=this->world3d_landscape_runtime->Commit();
			if (!updated) { this->FailWorld3DGuiRuntimeOverlay(updated.GetError().DebugMessage());return false; }
		} catch (const std::exception &failure) { this->FailWorld3DGuiRuntimeOverlay(failure.what());return false; }
	}
	if (!this->PrepareWorld3DRendererHostForPresent()) return false;
	const World3DRuntimeOverlay runtime_overlay{overlay.premultiplied_rgba.data(), overlay.pitch, overlay.height,
		{uint32_t(overlay.dirty.left), uint32_t(overlay.dirty.top), uint32_t(overlay.dirty.right), uint32_t(overlay.dirty.bottom)}, overlay.generation};
	const bool presented = this->world3d_camera_snapshot ? this->world3d_runtime_owner->Present(runtime_overlay, *this->world3d_camera_snapshot, error) :
		this->world3d_runtime_owner->Present(runtime_overlay, error);
	if (!presented) {
		this->FailWorld3DGuiRuntimeOverlay(error.empty() ? "Cocoa World3D overlay presentation failed" : error);
		return false;
	}
	if (World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled()) World3D::Frontend::ProcessRenderGuard().RecordNativePresent();
	if(this->world3d_landscape_runtime && this->world3d_landscape_source && this->world3d_landscape_camera && this->world3d_camera_snapshot) {
		const auto logical=[this->cocoaview bounds];const auto drawable=[this->cocoaview convertRectToBacking:logical];
		const auto &viewport=this->world3d_camera_snapshot->logical_viewport;
		try { this->world3d_landscape_runtime->CaptureInspection({this->world3d_landscape_source,{},*this->world3d_landscape_camera,
			{uint32_t(logical.size.width),uint32_t(logical.size.height),uint32_t(drawable.size.width),uint32_t(drawable.size.height)},
			{int32_t(viewport.left),int32_t(viewport.top),int32_t(viewport.right-viewport.left),int32_t(viewport.bottom-viewport.top)},this->world3d_camera_snapshot->generation}); }
		catch (const std::exception &failure) { this->FailWorld3DGuiRuntimeOverlay(failure.what()); return false; }
	}
	if (IsWorld3DStrategyProbeEnabled() && this->world3d_camera_snapshot) {
		GetWorld3DStrategyMovie().Frame(*this->world3d_runtime_owner, this->world3d_strategy_frame_telemetry);
	}
	PresentWorld3DLandscapeJourneyFrame(this);
	if (!this->world3d_gui_runtime_overlay->Recycle(std::move(*publication), true)) {
		this->FailWorld3DGuiRuntimeOverlay("Cocoa World3D presented matte storage return failed");
		return false;
	}
	if (this->world3d_generation_frame != 0 && this->world3d_landscape_runtime && this->world3d_landscape_source) {
		const auto stats = this->world3d_landscape_runtime->Statistics();
		if (stats.render_batches != 0 && stats.ready_batches == stats.render_batches && stats.proxy_batches == 0 && stats.pending_jobs == 0 && stats.source_revision == this->world3d_landscape_source->revision) {
			GeneratedWorldReadiness().Presented(this->world3d_generation_ticket, this->world3d_generation_frame);
		}
	}
	if (IsWorld3DLandscapeTraceEnabled() && this->world3d_landscape_runtime && this->world3d_camera_snapshot) {
		const auto stats = this->world3d_landscape_runtime->Statistics();
		const double now = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
		Debug(Facility::Driver, Severity::Critical, "W09-027 TRACE {{\"monotonic_seconds\":{},\"ready\":{},\"batches\":{},\"pending\":{},\"trees\":{},\"water_faces\":{},\"road_faces\":{},\"mandatory_chunks\":{},\"resident\":{},\"terrain_builds\":{},\"uploads\":{},\"uploaded_bytes\":{},\"source_revision\":{},\"canvas\":[{},{}],\"cursor\":[{},{}],\"state\":{}}}",
			now, stats.ready_batches, stats.render_batches, stats.pending_jobs, stats.tree_instances, stats.water_faces, stats.road_faces,
			stats.mandatory_chunks, stats.detailed_resident, stats.terrain_builds, stats.uploads, stats.uploaded_bytes, stats.source_revision,
			_screen.width, _screen.height, _cursor.pos.x, _cursor.pos.y, this->world3d_strategy_frame_telemetry);
		if (std::getenv("OUTPUT") != nullptr) GetWorld3DStrategyMovie().Frame(*this->world3d_runtime_owner, this->world3d_strategy_frame_telemetry);
	}
	GetWorld3DLifecycleFocusProbe().PollFocusRequest(static_cast<uint64_t>(getpid()), static_cast<uint64_t>(this->window.windowNumber));
	GetWorld3DLifecycleFocusProbe().WitnessBackingStore(GetWorld3DLifecycleFocusFrame(this, true, true, overlay.generation));
	switch (GetWorld3DLifecycleFocusProbe().NextAction([NSThread isMainThread], GetW02011HostWindowCount(), static_cast<uint64_t>(getpid()))) {
		case World3DLifecycleFocusProbe::Action::Resize: this->ChangeResolution(std::max(1, _screen.width - 1), std::max(1, _screen.height - 1)); break;
		case World3DLifecycleFocusProbe::Action::ToggleFullscreen: this->ToggleFullscreen(!this->IsFullscreen()); break;
		case World3DLifecycleFocusProbe::Action::Miniaturize: [this->window miniaturize:nil]; break;
		case World3DLifecycleFocusProbe::Action::None: break;
	}
	GetWorld3DProductionCycleProbe().WitnessPresentOwner(this->world3d_runtime_owner.get(), reinterpret_cast<uintptr_t>(this->world3d_renderer_host), handle.generation);
	return true;
}

bool BeginWorld3DGuiRuntimeOverlayCollection()
{
	auto *driver = VideoDriver::GetInstance();
	if (driver == nullptr || driver->GetName() != "cocoa") return false;
	return static_cast<VideoDriver_Cocoa *>(driver)->BeginWorld3DGuiRuntimeOverlayCollection();
}

bool IsWorld3DGuiRuntimeOverlayCollecting()
{
	auto *driver = VideoDriver::GetInstance();
	if (driver == nullptr || driver->GetName() != "cocoa") return false;
	const auto *cocoa = static_cast<VideoDriver_Cocoa *>(driver);
	return cocoa->world3d_runtime_active && !cocoa->world3d_runtime_failed &&
		cocoa->world3d_gui_runtime_overlay != nullptr && cocoa->world3d_gui_runtime_overlay->IsCollecting();
}

void EndWorld3DGuiRuntimeOverlayCollection()
{
	auto *driver = VideoDriver::GetInstance();
	if (driver != nullptr && driver->GetName() == "cocoa") static_cast<VideoDriver_Cocoa *>(driver)->EndWorld3DGuiRuntimeOverlayCollection();
}
#endif

/** Stop Cocoa video driver. */
void VideoDriver_Cocoa::Stop()
{
	if (!_cocoa_video_started) return;

	/* Release window mode resources */
#if defined(WITH_WORLD3D_ENGINE)
	this->ShutdownWorld3DRuntime();
	auto &adapter = GetWorld3DCocoaViewAdapter();
	const auto before = adapter.GetHandle();
	if (!adapter.Invalidate()) FatalError("Could not invalidate World3D Cocoa view adapter.");
	const auto after = adapter.GetHandle();
	Debug(Facility::Driver, Severity::Critical, "W02-007 adapter shutdown: generation_before={} generation_after={} stale_rejected={} invalidate_before_host_release=1", before.generation, after.generation, !adapter.Probe(before));
#endif
	CocoaExitApplication();
	if (this->window != nil) [ this->window close ];
#if defined(WITH_WORLD3D_ENGINE)
	[ this->world3d_renderer_host removeFromSuperview ];
	[ this->world3d_renderer_host release ];
	this->world3d_renderer_host = nil;
#endif
	[ this->cocoaview release ];
	[ this->delegate release ];

	CGColorSpaceRelease(this->colour_space);

	_cocoa_video_started = false;
}

/**
 * Common driver initialization.
 * @return Error message if one has occurred, std::nullopt otherwise.
 */
std::optional<std::string_view> VideoDriver_Cocoa::Initialize()
{
	if (_cocoa_video_started) return "Already started";
	_cocoa_video_started = true;

	/* Don't create a window or enter fullscreen if we're just going to show a dialog. */
	if (!CocoaSetupApplication()) return std::nullopt;

	this->UpdateAutoResolution();
	this->orig_res = _cur_resolution;

	return std::nullopt;
}

/**
 * Set dirty a rectangle managed by a cocoa video subdriver.
 * @param left Left x coordinate of the dirty rectangle.
 * @param top Upper y coordinate of the dirty rectangle.
 * @param width Width of the dirty rectangle.
 * @param height Height of the dirty rectangle.
 */
void VideoDriver_Cocoa::MakeDirty(int left, int top, int width, int height)
{
	Rect r = {left, top, left + width, top + height};
	this->dirty_rect = BoundingRect(this->dirty_rect, r);
}

/**
 * Start the main programme loop when using a cocoa video driver.
 */
void VideoDriver_Cocoa::MainLoop()
{
	/* Restart game loop if it was already running (e.g. after bootstrapping),
	 * otherwise this call is a no-op. */
	[ [ NSNotificationCenter defaultCenter ] postNotificationName:OTTDMainLaunchGameEngine object:nil ];

	/* Start the main event loop. */
	[ NSApp run ];
}

/**
 * Change the resolution when using a cocoa video driver.
 * @param w New window width.
 * @param h New window height.
 * @return Whether the video driver was successfully updated.
 */
bool VideoDriver_Cocoa::ChangeResolution(int w, int h)
{
#if defined(WITH_WORLD3D_ENGINE)
	GeneratedWorldReadiness().InvalidatePresentation(this->world3d_generation_ticket);
#endif
	NSSize screen_size = [ [ NSScreen mainScreen ] frame ].size;
	w = std::min(w, (int)screen_size.width);
	h = std::min(h, (int)screen_size.height);

	NSRect contentRect = NSMakeRect(0, 0, w, h);
	[ this->window setContentSize:contentRect.size ];

	/* Ensure frame height - title bar height >= view height */
	float content_height = [ this->window contentRectForFrameRect:[ this->window frame ] ].size.height;
	contentRect.size.height = Clamp(h, 0, (int)content_height);

	if (this->cocoaview != nil) {
		h = (int)contentRect.size.height;
		[ this->cocoaview setFrameSize:contentRect.size ];
	}

	[ (OTTD_CocoaWindow *)this->window center ];
	this->AllocateBackingStore();

	return true;
}

/**
 * Toggle between windowed and full screen mode for cocoa display driver.
 * @param full_screen Whether to switch to full screen or not.
 * @return Whether the mode switch was successful.
 */
bool VideoDriver_Cocoa::ToggleFullscreen(bool full_screen)
{
	if (this->IsFullscreen() == full_screen) return true;

	if ([ this->window respondsToSelector:@selector(toggleFullScreen:) ]) {
		[ this->window performSelector:@selector(toggleFullScreen:) withObject:this->window ];

		/* Hide the menu bar and the dock */
		[ NSMenu setMenuBarVisible:!full_screen ];

		this->UpdateVideoModes();
		InvalidateWindowClassesData(WindowClass::GameOptions, 3);
		return true;
	}

	return false;
}

void VideoDriver_Cocoa::ClearSystemSprites()
{
	this->refresh_sys_sprites = true;
}

void VideoDriver_Cocoa::PopulateSystemSprites()
{
#ifdef WITH_WORLD3D
	if (!World3D::Frontend::ProcessRenderGuard().RecordClassicWork(World3D::Frontend::ClassicWork::SystemSprites)) return;
#endif
	if (this->refresh_sys_sprites && this->window != nil) {
		[ this->window refreshSystemSprites ];
		this->refresh_sys_sprites = false;
	}
}

/**
 * Callback invoked after the blitter was changed.
 * @return True if no error.
 */
bool VideoDriver_Cocoa::AfterBlitterChange()
{
	this->AllocateBackingStore(true);
	return true;
}

/**
 * An edit box lost the input focus. Abort character compositing if necessary.
 */
void VideoDriver_Cocoa::EditBoxLostFocus()
{
#if defined(WITH_WORLD3D_ENGINE)
	this->CancelWorld3DGuiRuntimeOverlay();
#endif
	[ [ this->cocoaview inputContext ] performSelectorOnMainThread:@selector(discardMarkedText) withObject:nil waitUntilDone:[ NSThread isMainThread ] ];
	/* Clear any marked string from the current edit box. */
	HandleTextInput({}, true);
}

/**
 * Get refresh rates of all connected monitors.
 * @return Refresh rates of all connected monitors.
 */
std::vector<int> VideoDriver_Cocoa::GetListOfMonitorRefreshRates()
{
	std::vector<int> rates{};

	std::array<CGDirectDisplayID, 16> displays;

	uint32_t count = 0;
	CGGetActiveDisplayList(displays.size(), displays.data(), &count);

	for (uint32_t i = 0; i < count; i++) {
		CGDisplayModeRef mode = CGDisplayCopyDisplayMode(displays[i]);
		int rate = static_cast<int>(CGDisplayModeGetRefreshRate(mode));
		if (rate > 0) rates.push_back(rate);
		CGDisplayModeRelease(mode);
	}

	return rates;
}

/**
 * Get the resolution of the main screen.
 * @return The resolution of the main screen.
 */
Dimension VideoDriver_Cocoa::GetScreenSize() const
{
	NSRect frame = [ [ NSScreen mainScreen ] frame ];
	return { static_cast<uint>(NSWidth(frame)), static_cast<uint>(NSHeight(frame)) };
}

/**
 * Lock video buffer for drawing if it isn't already mapped.
 * @return True on success and false otherwise.
 */
bool VideoDriver_Cocoa::LockVideoBuffer()
{
	if (this->buffer_locked) return false;
	this->buffer_locked = true;

	_screen.dst_ptr = this->GetVideoPointer();
	assert(_screen.dst_ptr != nullptr);

	return true;
}

/** Unlock video buffer. */
void VideoDriver_Cocoa::UnlockVideoBuffer()
{
	if (_screen.dst_ptr != nullptr) {
		/* Hand video buffer back to the drawing backend. */
		this->ReleaseVideoPointer();
		_screen.dst_ptr = nullptr;
	}

	this->buffer_locked = false;
}

/**
 * Are we in fullscreen mode?
 * @return whether fullscreen mode is currently used
 */
bool VideoDriver_Cocoa::IsFullscreen()
{
	return this->window != nil && ([ this->window styleMask ] & NSWindowStyleMaskFullScreen) != 0;
}

/**
 * Handle a change of the display area.
 */
void VideoDriver_Cocoa::GameSizeChanged()
{
#if defined(WITH_WORLD3D_ENGINE)
	this->CancelWorld3DGuiRuntimeOverlay();
#endif
	/* Store old window size if we entered fullscreen mode. */
	bool fullscreen = this->IsFullscreen();
	if (fullscreen && !_fullscreen) this->orig_res = _cur_resolution;
	_fullscreen = fullscreen;

	BlitterFactory::GetCurrentBlitter()->PostResize();

	::GameSizeChanged();

	/* We need to store the window size as non-Retina size in
	 * the config file to get same windows size on next start. */
	_cur_resolution.width = [ this->cocoaview frame ].size.width;
	_cur_resolution.height = [ this->cocoaview frame ].size.height;
}

/**
 * Update the video mode.
 */
void VideoDriver_Cocoa::UpdateVideoModes()
{
	_resolutions.clear();

	if (this->IsFullscreen()) {
		/* Full screen, there is only one possible resolution. */
		NSSize screen = [ [ this->window screen ] frame ].size;
		_resolutions.emplace_back((uint)screen.width, (uint)screen.height);
	} else {
		/* Windowed; offer a selection of common window sizes up until the
		 * maximum usable screen space. This excludes the menu and dock areas. */
		NSSize maxSize = [ [ NSScreen mainScreen] visibleFrame ].size;
		for (const auto &d : _default_resolutions) {
			if (d.width < maxSize.width && d.height < maxSize.height) _resolutions.push_back(d);
		}
		_resolutions.emplace_back((uint)maxSize.width, (uint)maxSize.height);
	}
}

/**
 * Build window and view with a given size.
 * @param width Window width.
 * @param height Window height.
 * @return True on success and false otherwise.
 */
bool VideoDriver_Cocoa::MakeWindow(int width, int height)
{
	this->setup = true;

	/* Limit window size to screen frame. */
	NSSize screen_size = [ [ NSScreen mainScreen ] frame ].size;
	if (width > screen_size.width) width = screen_size.width;
	if (height > screen_size.height) height = screen_size.height;

	NSRect contentRect = NSMakeRect(0, 0, width, height);

	/* Create main window. */
	unsigned int style = NSWindowStyleMaskTitled | NSWindowStyleMaskResizable | NSWindowStyleMaskMiniaturizable | NSWindowStyleMaskClosable;
	this->window = [ [ OTTD_CocoaWindow alloc ] initWithContentRect:contentRect styleMask:style backing:NSBackingStoreBuffered defer:NO driver:this ];
	if (this->window == nil) {
		Debug(Facility::Driver, Severity::Critical, "Could not create the Cocoa window.");
		this->setup = false;
		return false;
	}

	/* Add built in full-screen support when available (OS X 10.7 and higher)
	 * This code actually compiles for 10.5 and later, but only makes sense in conjunction
	 * with the quartz fullscreen support as found only in 10.7 and later. */
	if ([ this->window respondsToSelector:@selector(toggleFullScreen:) ]) {
		NSWindowCollectionBehavior behavior = [ this->window collectionBehavior ];
		behavior |= NSWindowCollectionBehaviorFullScreenPrimary;
		[ this->window setCollectionBehavior:behavior ];

		NSButton *fullscreenButton = [ this->window standardWindowButton:NSWindowZoomButton ];
		[ fullscreenButton setAction:@selector(toggleFullScreen:) ];
		[ fullscreenButton setTarget:this->window ];
	}

	this->delegate = [ [ OTTD_CocoaWindowDelegate alloc ] initWithDriver:this ];
	[ this->window setDelegate:this->delegate ];

	[ this->window center ];
	[ this->window makeKeyAndOrderFront:nil ];

	/* Create wrapper view for input and event handling. */
	NSRect view_frame = [ this->window contentRectForFrameRect:[ this->window frame ] ];
	this->cocoaview = [ [ OTTD_CocoaView alloc ] initWithFrame:view_frame ];
	if (this->cocoaview == nil) {
		Debug(Facility::Driver, Severity::Critical, "Could not create the event wrapper view.");
		this->setup = false;
		return false;
	}
	[ this->cocoaview setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable ];

	/* Create content view. */
	NSView *draw_view = this->AllocateDrawView();
	if (draw_view == nil) {
		Debug(Facility::Driver, Severity::Critical, "Could not create the drawing view.");
		this->setup = false;
		return false;
	}
	[ draw_view setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable ];

	/* Create view chain: window -> input wrapper view -> content view. */
	[ this->window setContentView:this->cocoaview ];
	[ this->cocoaview addSubview:draw_view ];

#if defined(WITH_WORLD3D_ENGINE)
	/* The host is a subview of the wrapper view, so its frame is in that view's
	 * coordinate space. view_frame is the window's content rectangle in screen
	 * coordinates, which would place the host outside the visible area. */
	this->world3d_renderer_host = [[World3DRendererHostView alloc] initWithFrame:[ this->cocoaview bounds ]];
	[ this->world3d_renderer_host setAutoresizingMask:NSViewWidthSizable | NSViewHeightSizable];
	[ this->world3d_renderer_host setHidden:YES];
	[ this->cocoaview addSubview:this->world3d_renderer_host];
#endif
	[ this->window makeFirstResponder:this->cocoaview ];

#if defined(WITH_WORLD3D_ENGINE)
	if (!GetWorld3DCocoaViewAdapter().Bind(this->cocoaview)) FatalError("Could not bind World3D Cocoa view adapter.");
#endif
	[ draw_view release ];

	[ this->window setColorSpace:[ NSColorSpace sRGBColorSpace ] ];
	CGColorSpaceRelease(this->colour_space);
	this->colour_space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
	if (this->colour_space == nullptr) this->colour_space = CGColorSpaceCreateDeviceRGB();
	if (this->colour_space == nullptr) FatalError("Could not get a valid colour space for drawing.");

	this->setup = false;

	return true;
}


/**
 * Poll and handle a single event from the OS.
 * @return True if there was an event to handle.
 */
bool VideoDriver_Cocoa::PollEvent()
{
	NSEventMask mask = NSEventMaskAny;
	NSEvent *event = [ NSApp nextEventMatchingMask:mask untilDate:[ NSDate distantPast ] inMode:NSDefaultRunLoopMode dequeue:YES ];

	if (event == nil) return false;

	[ NSApp sendEvent:event ];

	return true;
}

void VideoDriver_Cocoa::InputLoop()
{
	NSUInteger cur_mods = [ NSEvent modifierFlags ];

	bool old_ctrl_pressed = _ctrl_pressed;

	_ctrl_pressed = (cur_mods & ( _settings_client.gui.right_mouse_btn_emulation != RMBE_CONTROL ? NSEventModifierFlagControl : NSEventModifierFlagCommand)) != 0;
	_shift_pressed = (cur_mods & NSEventModifierFlagShift) != 0;

	this->fast_forward_key_pressed = _tab_is_down;

#if defined(WITH_WORLD3D_ENGINE)
	if (World3D::Frontend::ProcessRenderGuard().VoxelUiEnabled()) return;
#endif
	if (old_ctrl_pressed != _ctrl_pressed) HandleCtrlChanged();

#if defined(WITH_WORLD3D_ENGINE)
	const auto now = std::chrono::steady_clock::now();
	const auto viewport = World3D::GetNativeStrategyViewport();
	auto focus = World3D::GetStrategyKeyboardFocus();
	focus.viewport_active &= this->window.isKeyWindow && !this->window.isMiniaturized;
	if (viewport && focus.viewport_active) {
		const double elapsed = this->world3d_navigation_time == std::chrono::steady_clock::time_point{} ? 0 :
			std::chrono::duration<double>(now - this->world3d_navigation_time).count();
		this->world3d_navigation_dt = World3D::AdvanceStrategyNavigation(elapsed, _shift_pressed, focus, *viewport);
		this->world3d_navigation_time = now;
	} else {
		World3D::CancelStrategyNavigation();
		this->world3d_navigation_time = {};
		this->world3d_navigation_dt = 0;
	}
	/* Scripted input needs the same game-state lock and video buffer as
	 * native events. Tick() holds both while calling this InputLoop(). */
	if (IsWorld3DDesktopInteractionProbeEnabled()) {
		TickWorld3DDesktopInteractionProbe();
		this->SynchronizeWorld3DRuntimeActiveState();
	}
	TickWorld3DLandscapeJourney(this);
	if(IsWorld3DInspectionSmokeEnabled()) {TickWorld3DInspectionSmoke(this);this->SynchronizeWorld3DRuntimeActiveState();}
#endif
}

/** Main game loop. */
void VideoDriver_Cocoa::MainLoopReal()
{
	this->StartGameThread();

#if defined(WITH_WORLD3D_ENGINE)
	TickWorld3DLandscapeJourney(this);
	this->InitialiseWorld3DRuntime();
	const bool w02_007_frame_limit = IsW02007FrameLimitEnabled();
	const bool w02_011_live_fixture = IsWorld3DGuiLiveFixtureProbeEnabled();
	uint32_t w02_007_frames = 0;
	World3DCocoaViewAdapter::Handle w02_007_handle;
	if (w02_007_frame_limit) {
		w02_007_handle = GetWorld3DCocoaViewAdapter().GetHandle();
		if (![NSThread isMainThread] || w02_007_handle.view != this->cocoaview || !GetWorld3DCocoaViewAdapter().Probe(w02_007_handle)) {
			FatalError("W02-007 test hook could not verify the borrowed Cocoa view.");
		}
		Debug(Facility::Driver, Severity::Critical, "W02-007 production hook: enabled frames=100 main_thread=1 windows={} generation={}", [NSApp windows].count, w02_007_handle.generation);
	}
#endif

	for (;;) {
		@autoreleasepool {
			if (_exit_game) {
				/* Restore saved resolution if in fullscreen mode. */
				if (this->IsFullscreen()) _cur_resolution = this->orig_res;
				break;
			}

#if defined(WITH_WORLD3D_ENGINE)
			if (IsWorld3DGuiMatteFixtureProbeEnabled()) {
				const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
				const NSRect logical = [this->cocoaview bounds];
				const NSRect drawable = [this->cocoaview convertRectToBacking:logical];
				const uint32_t logical_width = static_cast<uint32_t>(logical.size.width), logical_height = static_cast<uint32_t>(logical.size.height), drawable_width = static_cast<uint32_t>(drawable.size.width), drawable_height = static_cast<uint32_t>(drawable.size.height);
				if (![NSThread isMainThread] || !GetWorld3DCocoaViewAdapter().Probe(handle) || handle.view != this->cocoaview || logical_width != 800 || logical_height != 600 || drawable_width != 1600 || drawable_height != 1200 || !SetWorld3DGuiMatteFixtureMetadata({reinterpret_cast<uintptr_t>(handle.view), handle.generation, GetW02011HostWindowCount(), logical_width, logical_height, drawable_width, drawable_height, true})) FatalError("matte-v1 could not admit the borrowed 800x600 / 1600x1200 Cocoa view metadata.");
			}
#endif
			this->Tick();
#if defined(WITH_WORLD3D_ENGINE)
			if (IsWorld3DStrategyProbeEnabled() && GetWorld3DStrategyMovie().Done()) _exit_game = true;
			auto &w02_015_probe = GetWorld3DProductionCycleProbe();
			w02_015_probe.Tick(this, _game_mode == GameMode::Normal,
				this->world3d_runtime_owner != nullptr && !this->world3d_runtime_failed,
				World3D::IsActive(), this->window != nil && [this->window isMiniaturized]);
			std::string w02_015_failure;
			if (w02_015_probe.TakeFailure(w02_015_failure)) {
				Debug(Facility::Driver, Severity::Critical, "W02-015 B4c fail-closed: {}", w02_015_failure);
				this->FailWorld3DGuiRuntimeOverlay(w02_015_failure);
				_exit_game = true;
			}
			if (w02_015_probe.ShouldExit()) _exit_game = true;
			if (w02_011_live_fixture) {
				auto &probe = GetWorld3DGuiLiveFixtureProbe();
				probe.Tick();
				if (probe.HasTimedOut(120)) FailWorld3DGuiCaptureProbe("live fixture watchdog expired after 120 phase ticks");
				if ((probe.GetState() == World3DGuiLiveFixtureState::BaselineStabilizing || probe.GetState() == World3DGuiLiveFixtureState::BaselineReady || probe.GetState() == World3DGuiLiveFixtureState::BaselineCaptured || probe.GetState() == World3DGuiLiveFixtureState::BaselineQuiescing || probe.GetState() == World3DGuiLiveFixtureState::BaselineReadyForUpdate || probe.GetState() == World3DGuiLiveFixtureState::NeedUpdate) && probe.GetPhaseTickCount() % 30 == 0) Debug(Facility::Driver, Severity::Critical, "W02-011 live fixture probe: phase={} ticks={}", static_cast<uint>(probe.GetState()), probe.GetPhaseTickCount());
			}
#endif
#if defined(WITH_WORLD3D_ENGINE)
			if (w02_007_frame_limit) {
				++w02_007_frames;
				const auto live = GetWorld3DCocoaViewAdapter().GetHandle();
				const bool main_thread = [NSThread isMainThread];
				const auto native_windows = [NSApp windows].count;
				NSUInteger host_windows = 0;
				for (NSWindow *window in [NSApp windows]) {
					if ([window isKindOfClass:[OTTD_CocoaWindow class]]) ++host_windows;
				}
				const bool view_stable = live.view == this->cocoaview;
				const bool generation_stable = live.generation == w02_007_handle.generation;
				const bool probe_ok = GetWorld3DCocoaViewAdapter().Probe(w02_007_handle);
				if (!main_thread || host_windows != 1 || !view_stable || !generation_stable || !probe_ok) {
					Debug(Facility::Driver, Severity::Critical, "W02-007 production hook: invariant_failure frame={} main_thread={} native_windows={} host_windows={} view_stable={} generation_stable={} probe_ok={}", w02_007_frames, main_thread, native_windows, host_windows, view_stable, generation_stable, probe_ok);
					FatalError("W02-007 test hook detected borrowed Cocoa view drift.");
				}
				if (w02_007_frames == 100) {
					Debug(Facility::Driver, Severity::Critical, "W02-007 production hook: frames=100 event_path=Tick main_thread=1 native_windows={} host_windows=1 view_stable=1 generation={} ownership_transfer=0 second_engine_window=0 second_event_loop=0 ogre_presentation=0", native_windows, live.generation);
					_exit_game = true;
				}
			}
#endif
			this->SleepTillNextTick();
		}
	}

	this->StopGameThread();
}


/** Subclass of OTTD_CocoaView to fix Quartz rendering */
@interface OTTD_QuartzView : NSView {
	VideoDriver_CocoaQuartz *driver; ///< The driver to fix rendering for.
}
- (instancetype)initWithFrame:(NSRect)frameRect andDriver:(VideoDriver_CocoaQuartz *)drv;
@end

@implementation OTTD_QuartzView

/**
 * Construct new instance.
 * @param frameRect Size of frame.
 * @param drv Driver to fix rendering for.
 * @return The newly created instance.
 */
- (instancetype)initWithFrame:(NSRect)frameRect andDriver:(VideoDriver_CocoaQuartz *)drv
{
	if (self = [ super initWithFrame:frameRect ]) {
		self->driver = drv;

		/* We manage our content updates ourselves. */
		self.layerContentsRedrawPolicy = NSViewLayerContentsRedrawOnSetNeedsDisplay;
		self.wantsLayer = YES;

		self.layer.magnificationFilter = kCAFilterNearest;
		self.layer.opaque = YES;
	}
	return self;
}

/**
 * Specifies whether the view accepts first responder.
 * @return Always no.
 */
- (BOOL)acceptsFirstResponder
{
	return NO;
}

/**
 * Specifies whether the view is opaque.
 * @return Always yes.
 */
- (BOOL)isOpaque
{
	return YES;
}

/**
 * Specifies whether the view wants updates for layer.
 * @return Always yes.
 */
- (BOOL)wantsUpdateLayer
{
	return YES;
}

/** Updates the layer based on driver data. */
- (void)updateLayer
{
#ifdef WITH_WORLD3D
	if (World3D::Frontend::ProcessRenderGuard().VoxelUiEnabled()) return;
	if (!World3D::Frontend::ProcessRenderGuard().RecordClassicWork(World3D::Frontend::ClassicWork::GuiUpload)) return;
#endif
	if (driver->cgcontext == nullptr) return;

	/* Set layer contents to our backing buffer, which avoids needless copying. */
	CGImageRef fullImage = CGBitmapContextCreateImage(driver->cgcontext);
	if (fullImage == nullptr) return;
	self.layer.contents = (__bridge id)fullImage;
	#if defined(WITH_WORLD3D_ENGINE)
	if (IsWorld3DProductionCycleProbeEnabled()) {
		uint64_t payload_hash = 1469598103934665603ULL;
		CFDataRef data = CGDataProviderCopyData(CGImageGetDataProvider(fullImage));
		if (data != nullptr) {
			const UInt8 *bytes = CFDataGetBytePtr(data);
			const CFIndex length = CFDataGetLength(data);
			for (CFIndex i = 0; i < length; ++i) payload_hash = (payload_hash ^ bytes[i]) * 1099511628211ULL;
			CFRelease(data);
		}
		GetWorld3DProductionCycleProbe().WitnessClassicCompleted([driver->window isMiniaturized], World3D::IsActive(), static_cast<uint32_t>(CGImageGetWidth(fullImage)), static_cast<uint32_t>(CGImageGetHeight(fullImage)), static_cast<uint32_t>(CGBitmapContextGetBytesPerRow(driver->cgcontext) / 4), reinterpret_cast<uintptr_t>(self.layer), reinterpret_cast<uintptr_t>(CGBitmapContextGetData(driver->cgcontext)), payload_hash);
	}
	ClassicWorld3DLandscapeJourneyFrame();
	#endif
	CGImageRelease(fullImage);
}

/** Updates members with new values after changes in driver. */
- (void)viewDidChangeBackingProperties
{
	[ super viewDidChangeBackingProperties ];

	self.layer.contentsScale = [ driver->cocoaview getContentsScale ];
	#if defined(WITH_WORLD3D_ENGINE)
	GetWorld3DProductionCycleProbe().WitnessAppKit("NSViewDidChangeBackingProperties");
	#endif
}

@end

/** Register the cocoa video driver. */
static FVideoDriver_CocoaQuartz iFVideoDriver_CocoaQuartz;

/**
 * Clear buffer to opaque black.
 * @param buffer Pointer to the buffer.
 * @param pitch Width of the buffer.
 * @param height Height of the buffer.
 */
static void ClearWindowBuffer(uint32_t *buffer, uint32_t pitch, uint32_t height)
{
	uint32_t fill = Colour(0, 0, 0).data;
	for (uint32_t y = 0; y < height; y++) {
		for (uint32_t x = 0; x < pitch; x++) {
			buffer[y * pitch + x] = fill;
		}
	}
}

VideoDriver_CocoaQuartz::VideoDriver_CocoaQuartz()
{
	this->window_width  = 0;
	this->window_height = 0;
	this->window_pitch  = 0;
	this->buffer_depth  = 0;
	this->window_buffer = nullptr;
	this->pixel_buffer  = nullptr;

	this->cgcontext     = nullptr;
}

std::optional<std::string_view> VideoDriver_CocoaQuartz::Start(const StringList &param)
{
	auto err = this->Initialize();
	if (err) return err;

	int bpp = BlitterFactory::GetCurrentBlitter()->GetScreenDepth();
	if (bpp != 8 && bpp != 32) {
		Stop();
		return "The cocoa quartz subdriver only supports 8 and 32 bpp.";
	}

	bool fullscreen = _fullscreen;
	if (!this->MakeWindow(_cur_resolution.width, _cur_resolution.height)) {
		Stop();
		return "Could not create window";
	}

	this->AllocateBackingStore(true);

	if (fullscreen) this->ToggleFullscreen(fullscreen);

	this->GameSizeChanged();
	this->UpdateVideoModes();

	this->is_game_threaded = !GetDriverParamBool(param, "no_threads") && !GetDriverParamBool(param, "no_thread");

	return std::nullopt;

}

void VideoDriver_CocoaQuartz::Stop()
{
	this->VideoDriver_Cocoa::Stop();

	if (this->cgcontext != nullptr) CGContextRelease(this->cgcontext);

	this->window_buffer.reset();
	this->pixel_buffer.reset();
}

NSView *VideoDriver_CocoaQuartz::AllocateDrawView()
{
	return [ [ OTTD_QuartzView alloc ] initWithFrame:[ this->cocoaview bounds ] andDriver:this ];
}

void VideoDriver_CocoaQuartz::AllocateBackingStore([[maybe_unused]] bool force)
{
	if (this->window == nil || this->cocoaview == nil || this->setup) return;
#if defined(WITH_WORLD3D_ENGINE)
	const bool recreate_world3d = this->world3d_runtime_owner != nullptr && !this->world3d_runtime_failed;
	if (recreate_world3d) {
		this->world3d_runtime_recreate_pending = true;
		this->world3d_runtime_reactivate_pending = this->world3d_runtime_reactivate_pending || (this->world3d_runtime_active && World3D::IsActive());
		this->ShutdownWorld3DRuntime();
	} else {
		this->CancelWorld3DGuiRuntimeOverlay();
	}
#endif

	NSRect newframe = [ this->cocoaview getRealRect:[ this->cocoaview frame ] ];
	if (newframe.size.width <= 0 || newframe.size.height <= 0) {
#if defined(WITH_WORLD3D_ENGINE)
		if (!this->world3d_runtime_failed) {
			this->world3d_runtime_recreate_pending = true;
			World3D::SetRendererAvailable(false);
		}
#endif
		if (this->cgcontext != nullptr) CGContextRelease(this->cgcontext);
		this->cgcontext = nullptr;
		this->window_buffer.reset();
		this->pixel_buffer.reset();
		this->window_width = 0;
		this->window_height = 0;
		this->window_pitch = 0;
		this->buffer_depth = 0;
		_screen.width = 0;
		_screen.height = 0;
		_screen.pitch = 0;
		_screen.dst_ptr = nullptr;
		this->dirty_rect = {};
		#if defined(WITH_WORLD3D_ENGINE)
		GetWorld3DLifecycleFocusProbe().WitnessBackingStore(GetWorld3DLifecycleFocusFrame(this, false, false, 0));
		#endif
		return;
	}

	this->UpdatePalette(0, 256);

	this->window_width = (int)newframe.size.width;
	this->window_height = (int)newframe.size.height;
	this->window_pitch = Align(this->window_width, 16 / sizeof(uint32_t)); // Quartz likes lines that are multiple of 16-byte.
	this->buffer_depth = BlitterFactory::GetCurrentBlitter()->GetScreenDepth();

	/* Create Core Graphics Context */
	this->window_buffer = std::make_unique<uint32_t[]>(this->window_pitch * this->window_height);
	/* Initialize with opaque black. */
	ClearWindowBuffer(this->window_buffer.get(), this->window_pitch, this->window_height);

	if (this->cgcontext != nullptr) CGContextRelease(this->cgcontext);
	this->cgcontext = CGBitmapContextCreate(
		this->window_buffer.get(), // data
		this->window_width,        // width
		this->window_height,       // height
		8,                         // bits per component
		this->window_pitch * 4,    // bytes per row
		this->colour_space, // colour space
		kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Host
	);

	assert(this->cgcontext != nullptr);
	CGContextSetShouldAntialias(this->cgcontext, FALSE);
	CGContextSetAllowsAntialiasing(this->cgcontext, FALSE);
	CGContextSetInterpolationQuality(this->cgcontext, kCGInterpolationNone);

	if (this->buffer_depth == 8) {
		this->pixel_buffer = std::make_unique<uint8_t[]>(this->window_width * this->window_height);
	} else {
		this->pixel_buffer.reset();
	}

	/* Tell the game that the resolution has changed */
	_screen.width   = this->window_width;
	_screen.height  = this->window_height;
	_screen.pitch   = this->buffer_depth == 8 ? this->window_width : this->window_pitch;
	_screen.dst_ptr = this->GetVideoPointer();

	/* Redraw screen */
	this->MakeDirty(0, 0, _screen.width, _screen.height);
	this->GameSizeChanged();
#if defined(WITH_WORLD3D_ENGINE)
	this->RestoreWorld3DRuntimeAfterBackingStore(this->world3d_runtime_reactivate_pending);
#endif
}

/**
 * This function copies 8bpp pixels from the screen buffer in 32bpp windowed mode.
 *
 * @param left The x coord for the left edge of the box to blit.
 * @param top The y coord for the top edge of the box to blit.
 * @param right The x coord for the right edge of the box to blit.
 * @param bottom The y coord for the bottom edge of the box to blit.
 */
void VideoDriver_CocoaQuartz::BlitIndexedToView32(int left, int top, int right, int bottom)
{
	const uint32_t *pal   = this->palette;
	const uint8_t  *src   = this->pixel_buffer.get();
	uint32_t       *dst   = this->window_buffer.get();
	uint          width = this->window_width;
	uint          pitch = this->window_pitch;

	for (int y = top; y < bottom; y++) {
		for (int x = left; x < right; x++) {
			dst[y * pitch + x] = pal[src[y * width + x]];
		}
	}
}

/**
 * Update the palette
 * @param first_colour Index of first colour to update.
 * @param num_colours How many colours to update, should be greater than 0.
 */
void VideoDriver_CocoaQuartz::UpdatePalette(uint first_colour, uint num_colours)
{
	if (this->buffer_depth != 8) return;

	for (uint i = first_colour; i < first_colour + num_colours; i++) {
		uint32_t clr = 0xff000000;
		clr |= (uint32_t)_local_palette.palette[i].r << 16;
		clr |= (uint32_t)_local_palette.palette[i].g << 8;
		clr |= (uint32_t)_local_palette.palette[i].b;
		this->palette[i] = clr;
	}

	this->MakeDirty(0, 0, _screen.width, _screen.height);
}

void VideoDriver_CocoaQuartz::CheckPaletteAnim()
{
#if defined(WITH_WORLD3D_ENGINE)
	const auto source = World3D::Snapshot::CurrentIndexedSourceStamp();
	if (!source.graphics_ready || (this->world3d_gui_palette && this->world3d_gui_palette->graphics_epoch != source.graphics_epoch)) this->world3d_gui_palette.reset();
	const bool force_gui = source.graphics_ready && source.graphics_epoch != 0 && !this->world3d_gui_palette;
	const bool force_copy = force_gui || (source.source_epoch != 0 && source.source_epoch != this->indexed_palette_source_epoch);
#else
	const bool force_copy = false;
#endif
	if (CopyPalette(_local_palette, force_copy)) {
		Blitter *blitter = BlitterFactory::GetCurrentBlitter();

		switch (blitter->UsePaletteAnimation()) {
			case Blitter::PaletteAnimation::VideoBackend:
				this->UpdatePalette(_local_palette.first_dirty, _local_palette.count_dirty);
				break;

			case Blitter::PaletteAnimation::Blitter:
				blitter->PaletteAnimate(_local_palette);
				break;

			case Blitter::PaletteAnimation::None:
				break;

			default:
				NOT_REACHED();
		}
#if defined(WITH_WORLD3D_ENGINE)
		std::array<uint8_t, 1024> rgba;
		for (size_t i = 0; i < 256; ++i) {
			const auto &colour = _local_palette.palette[i];
			rgba[4 * i] = colour.r; rgba[4 * i + 1] = colour.g;
			rgba[4 * i + 2] = colour.b; rgba[4 * i + 3] = colour.a;
		}
		if (source.source_epoch != 0 && World3D::Snapshot::PublishIndexedPalette(source, rgba)) this->indexed_palette_source_epoch = source.source_epoch;
		const auto current = World3D::Snapshot::CurrentIndexedSourceStamp();
		if (source.graphics_ready && current.graphics_ready && source.graphics_epoch != 0 && source.graphics_epoch == current.graphics_epoch)
			this->world3d_gui_palette = World3DGuiPaletteSample{rgba, source.graphics_epoch, ++this->world3d_gui_palette_revision};
#endif
	}
#if defined(WITH_WORLD3D_ENGINE)
	this->FinalizeWorld3DGuiRuntimeOverlay();
#endif
}

/** Draw window */
void VideoDriver_CocoaQuartz::Paint()
{
#if defined(WITH_WORLD3D_ENGINE)
	if (this->world3d_runtime_active && this->world3d_gui_frame_discarded) return;
	/* Tick deliberately skips GUI collection while an original mode switch is
	 * pending. Keep the last Metal frame until the next coherent GUI/world. */
	if (World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled() && _switch_mode != SwitchMode::None && !HasModalProgress()) return;
	if (World3D::Frontend::ProcessRenderGuard().VoxelUiEnabled()) {
		if (this->world3d_frontend == nullptr) return;
		std::string error;
		const bool suspended = [this->window isMiniaturized];
		const bool ready = suspended ? this->world3d_frontend->SetSuspended(true, error) : this->world3d_frontend->SurfaceChanged(error);
		if (!ready || !this->world3d_frontend->FocusChanged([this->window isKeyWindow] && !suspended, error) ||
			(!suspended && !this->world3d_frontend->Present(error))) {
			this->world3d_frontend->DeviceLost(error);
			World3D::Frontend::RecordLaunchFailure(error); this->world3d_runtime_failed = true; _exit_game = true;
		}
		if (!_exit_game && !suspended) TickWorld3DFrontendProbe(*this);
		return;
	}
#endif
#ifdef WITH_WORLD3D
	if (!World3D::Frontend::ProcessRenderGuard().RecordClassicWork(World3D::Frontend::ClassicWork::GuiUpload)) return;
#endif
	PerformanceMeasurer framerate(PerformanceElement::Video);

	if ([ this->window isMiniaturized ]) {
		#if defined(WITH_WORLD3D_ENGINE)
		this->CancelWorld3DGuiRuntimeOverlay();
		#endif
		return;
	}

#if defined(WITH_WORLD3D_ENGINE)
	const auto restore_classic = [this] {
		if (!this->world3d_classic_redraw_pending) return;
		/* Paint runs after Tick releases these locks. Cancel can also run
		 * inside the locked draw phase, so it only records the request. */
		std::lock_guard<std::mutex> lock_wait(this->game_thread_wait_mutex);
		std::lock_guard<std::mutex> lock_state(this->game_state_mutex);
		this->world3d_classic_redraw_pending = false;
		MarkWholeScreenDirty();
		::UpdateWindows();
	};
	restore_classic();
#endif
	/* Check if we need to do anything after a pending fallback redraw. */
	if (IsEmptyRect(this->dirty_rect)) return;

#if defined(WITH_WORLD3D_ENGINE)
	const bool capture_probe = IsW02011CaptureProbeEnabled();
	const bool live_fixture_probe = IsWorld3DGuiLiveFixtureProbeEnabled();
	const bool cursor_fixture_probe = IsWorld3DGuiCursorProbeEnabled();
	const bool matte_fixture_probe = IsWorld3DGuiMatteFixtureProbeEnabled();
	if (capture_probe || live_fixture_probe) {
		if (live_fixture_probe && BlitterFactory::GetCurrentBlitter()->UsePaletteAnimation() != Blitter::PaletteAnimation::None) FailWorld3DGuiCaptureProbe("requires a 32-bpp blitter without full-screen palette animation");
		const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
		if (this->buffer_depth != 32 || _screen.width <= 0 || _screen.height <= 0 || _screen.pitch < _screen.width || !GetWorld3DCocoaViewAdapter().Probe(handle) || handle.view != this->cocoaview) FailWorld3DGuiCaptureProbe("requires the live 32-bpp borrowed Cocoa view");
		if (!StampWorld3DGuiFramePaddingSentinel(static_cast<uint8_t *>(_screen.dst_ptr), static_cast<uint32_t>(_screen.width), static_cast<uint32_t>(_screen.height), static_cast<uint32_t>(_screen.pitch), 4)) FailWorld3DGuiCaptureProbe("could not stamp row padding");
		const NSRect logical = [this->cocoaview bounds];
		const NSRect drawable = [this->cocoaview convertRectToBacking:logical];
		World3DGuiFrameCapture capture;
		const World3DGuiFrameCaptureInput input{
			static_cast<const uint8_t *>(_screen.dst_ptr), static_cast<uint32_t>(_screen.width), static_cast<uint32_t>(_screen.height), static_cast<uint32_t>(_screen.pitch), 4,
			static_cast<uint32_t>(logical.size.width), static_cast<uint32_t>(logical.size.height),
			static_cast<uint32_t>(drawable.size.width), static_cast<uint32_t>(drawable.size.height), handle.generation,
			{this->dirty_rect.left, this->dirty_rect.top, this->dirty_rect.right, this->dirty_rect.bottom}, this->dirty_rect.left == 0 && this->dirty_rect.top == 0 && this->dirty_rect.right == _screen.width && this->dirty_rect.bottom == _screen.height,
		};
		if (!CaptureWorld3DGuiFrame(input, capture) || !ValidateWorld3DGuiFrameCapture(capture)) FailWorld3DGuiCaptureProbe("rejected the Cocoa GUI frame");
		if (capture_probe) {
			Debug(Facility::Driver, Severity::Critical, "W02-011 capture probe: bytes={} pitch={} dirty={},{},{},{} logical={}x{} drawable={}x{} generation={}", capture.bgra.size(), capture.pitch, capture.dirty.left, capture.dirty.top, capture.dirty.right, capture.dirty.bottom, capture.logical_width, capture.logical_height, capture.drawable_width, capture.drawable_height, capture.view_generation);
		}
		if (live_fixture_probe) {
			const char *output = std::getenv("OPENTTD_W02_011_CAPTURE_OUTPUT");
			if (output == nullptr || !std::filesystem::path(output).is_absolute() || std::filesystem::path(output).filename().empty()) FailWorld3DGuiCaptureProbe("requires an absolute OPENTTD_W02_011_CAPTURE_OUTPUT path");
			auto &probe = GetWorld3DGuiLiveFixtureProbe();
			const uint64_t host_view_identity = GetW02011HostViewIdentity(handle.view);
			const uint32_t host_window_count = GetW02011HostWindowCount();
			switch (probe.GetState()) {
				case World3DGuiLiveFixtureState::NeedBaseline:
					if (!probe.BeginBaselineStabilization()) FailWorld3DGuiCaptureProbe("could not begin baseline stabilization");
					Debug(Facility::Driver, Severity::Critical, "W02-011 live fixture probe ignored its initial full Paint while draining startup dirty blocks.");
					break;

				case World3DGuiLiveFixtureState::BaselineReady:
				case World3DGuiLiveFixtureState::BaselineQuiescing: {
					const bool refresh_after_quiescence = probe.GetState() == World3DGuiLiveFixtureState::BaselineQuiescing;
					if (!probe.CaptureBaseline(capture, host_view_identity, host_window_count)) FailWorld3DGuiCaptureProbe("could not normalize the stabilized baseline from the live Cocoa frame");
					Debug(Facility::Driver, Severity::Critical, "W02-011 live fixture probe {} its stabilized full real GUI baseline.", refresh_after_quiescence ? "refreshed" : "captured");
					break;
				}

				case World3DGuiLiveFixtureState::NeedUpdate:
					if (!probe.CaptureUpdate(capture, host_view_identity, host_window_count)) {
						const auto &fixture = probe.GetFixture();
						const auto &validation = fixture.validation;
						Debug(Facility::Driver, Severity::Critical, "W02-011 live fixture capture rejected: dirty={},{},{},{} full={} update={}x{} pitch={} logical={}x{} drawable={}x{} generation={} baseline={}x{} pitch={} logical={}x{} drawable={}x{} generation={} host_windows={}/{} hashes={}/{} padding_hashes={}/{} validation baseline_valid={} baseline_full={} update_valid={} update_partial={} metadata_equal={} host_stable={} gui_window_delta={} changed_inside={} unchanged_outside={} padding_identical={} dirty_transition={}", capture.dirty.left, capture.dirty.top, capture.dirty.right, capture.dirty.bottom, capture.full_frame, capture.width, capture.height, capture.pitch, capture.logical_width, capture.logical_height, capture.drawable_width, capture.drawable_height, capture.view_generation, fixture.baseline.width, fixture.baseline.height, fixture.baseline.pitch, fixture.baseline.logical_width, fixture.baseline.logical_height, fixture.baseline.drawable_width, fixture.baseline.drawable_height, fixture.baseline.view_generation, fixture.baseline_host_window_count, fixture.update_host_window_count, fixture.baseline.payload_hash, fixture.update.payload_hash, fixture.baseline.padding_hash, fixture.update.padding_hash, validation.baseline_valid, validation.baseline_full_frame, validation.update_valid, validation.update_partial_frame, validation.metadata_equal, validation.host_view_stable, validation.window_count_grew, validation.changed_inside_dirty, validation.unchanged_outside_dirty, validation.padding_identical, validation.dirty_transition_valid);
						FailWorld3DGuiCaptureProbe("rejected the two-frame artifact");
					}
					if (!WriteWorld3DGuiLiveFixture(output, probe.GetFixture())) FailWorld3DGuiCaptureProbe("could not write the two-frame artifact");
					Debug(Facility::Driver, Severity::Critical, "W02-011 live fixture probe captured nonempty dirty={},{},{},{} and wrote {}.", capture.dirty.left, capture.dirty.top, capture.dirty.right, capture.dirty.bottom, output);
					_exit_game = true;
					break;

				case World3DGuiLiveFixtureState::BaselineStabilizing:
				case World3DGuiLiveFixtureState::BaselineCaptured:
				case World3DGuiLiveFixtureState::BaselineReadyForUpdate:
					Debug(Facility::Driver, Severity::Critical, "W02-011 live fixture probe ignored native repaint before the locked fixture transition: dirty={},{},{},{} phase_ticks={}", capture.dirty.left, capture.dirty.top, capture.dirty.right, capture.dirty.bottom, probe.GetPhaseTickCount());
					break;

				case World3DGuiLiveFixtureState::Complete:
				case World3DGuiLiveFixtureState::Failed:
					FailWorld3DGuiCaptureProbe("received an unexpected extra Paint");
			}
		}
	}
	if (cursor_fixture_probe && GetWorld3DGuiCursorProbe().IsReadyToWrite()) {
		const char *output = std::getenv("OPENTTD_W02_011_CAPTURE_OUTPUT");
		const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
		if (output == nullptr || !std::filesystem::path(output).is_absolute() || std::filesystem::path(output).filename().empty() || this->buffer_depth != 32 || _screen.width <= 0 || _screen.height <= 0 || _screen.pitch < _screen.width || ![NSThread isMainThread] || !GetWorld3DCocoaViewAdapter().Probe(handle) || handle.view != this->cocoaview || GetW02011HostWindowCount() != 1) FailWorld3DGuiCaptureProbe("cursor-v1 requires one stable borrowed Cocoa host window and an absolute output path");
		const NSRect logical = [this->cocoaview bounds];
		const NSRect drawable = [this->cocoaview convertRectToBacking:logical];
		auto &probe = GetWorld3DGuiCursorProbe();
		if (!probe.Finalize(reinterpret_cast<uintptr_t>(handle.view), reinterpret_cast<uintptr_t>(handle.view), handle.generation, GetW02011HostWindowCount(), static_cast<uint32_t>(logical.size.width), static_cast<uint32_t>(logical.size.height), static_cast<uint32_t>(drawable.size.width), static_cast<uint32_t>(drawable.size.height))) FailWorld3DGuiCaptureProbe("cursor-v1 rejected the physical cursor artifact");
		if (!WriteWorld3DGuiCursorProbeFixture(output, probe.GetFixture())) FailWorld3DGuiCaptureProbe("cursor-v1 could not write its bounded artifact");
		Debug(Facility::Driver, Severity::Critical, "W02-011 cursor-v1 wrote {} rect={},{},{},{} generation={}", output, probe.GetFixture().cursor_rect.left, probe.GetFixture().cursor_rect.top, probe.GetFixture().cursor_rect.right, probe.GetFixture().cursor_rect.bottom, handle.generation);
		_exit_game = true;
	}
	if (matte_fixture_probe && IsWorld3DGuiMatteFixtureReady()) {
		const char *output = std::getenv("OPENTTD_W02_011_CAPTURE_OUTPUT");
		if (output == nullptr || !std::filesystem::path(output).is_absolute() || std::filesystem::path(output).filename().empty() || !WriteWorld3DGuiMatteFixture(output, GetWorld3DGuiMatteFixture())) FailWorld3DGuiCaptureProbe("matte-v1 could not write its bounded artifact");
		Debug(Facility::Driver, Severity::Critical, "W02-011 matte-v1 wrote {} mirrored={} rejected={} residual={}", output, GetWorld3DGuiMatteFixture().mirrored_operations, GetWorld3DGuiMatteFixture().rejected_operations, GetWorld3DGuiMatteFixture().overlay.max_matte_residual);
		_exit_game = true;
	}
#endif

#if defined(WITH_WORLD3D_ENGINE)
	if (this->PresentWorld3DGuiRuntimeOverlay()) {
		this->dirty_rect = {};
		return;
	}
	if (this->world3d_runtime_active && this->world3d_gui_frame_discarded) return;
	restore_classic();
#endif

	/* We only need to blit in indexed mode since in 32bpp mode the game draws directly to the image. */
	if (this->buffer_depth == 8) {
		BlitIndexedToView32(
			this->dirty_rect.left,
			this->dirty_rect.top,
			this->dirty_rect.right,
			this->dirty_rect.bottom
		);
	}

	NSRect dirtyrect;
	dirtyrect.origin.x = this->dirty_rect.left;
	dirtyrect.origin.y = this->window_height - this->dirty_rect.bottom;
	dirtyrect.size.width = this->dirty_rect.right - this->dirty_rect.left;
	dirtyrect.size.height = this->dirty_rect.bottom - this->dirty_rect.top;

	/* Notify OS X that we have new content to show. */
	[ this->cocoaview setNeedsDisplayInRect:[ this->cocoaview getVirtualRect:dirtyrect ] ];
	#if defined(WITH_WORLD3D_ENGINE)
	const auto w02_015_handle = GetWorld3DCocoaViewAdapter().GetHandle();
	GetWorld3DProductionCycleProbe().WitnessClassicQueued([this->window isMiniaturized], World3D::IsActive(), static_cast<uint32_t>(_screen.width), static_cast<uint32_t>(_screen.height), static_cast<uint32_t>(_screen.pitch), w02_015_handle.generation);
	#endif

	/* Tell the OS to get our contents to screen as soon as possible. */
	[ CATransaction flush ];

	static bool w02_019_first_frame_presented = false;
	if (!w02_019_first_frame_presented) {
		w02_019_first_frame_presented = true;
		Debug(Facility::Driver, Severity::Critical, "W02-019 first Cocoa frame presented");
	}

	this->dirty_rect = {};
}

#endif /* WITH_COCOA or DOXYGEN_API */
