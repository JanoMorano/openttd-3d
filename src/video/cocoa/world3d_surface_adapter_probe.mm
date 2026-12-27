/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_surface_adapter_probe.mm Windowed evidence run for the Cocoa surface adapter (W04-010). */

#include "../../stdafx.h"

#include "world3d_surface_adapter_probe.h"

#include "world3d_cocoa_surface.h"

#include "../../core/format.hpp"
#include "../../world3d/backend/ogre_backend.h"
#include "../../world3d/backend/display_transition.h"
#include "../../world3d/backend/resize_controller.h"

#import <Cocoa/Cocoa.h>
#import <QuartzCore/QuartzCore.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include "../../safeguards.h"

using World3D::Backend::ENGINE_STAGES;
using World3D::Backend::NativeSurface;
using World3D::Backend::OgreRenderBackend;
using World3D::Backend::RendererConfig;
using World3D::Backend::DisplayState;
using World3D::Backend::DisplayTransitionController;
using World3D::Backend::DisplayTransitionPlan;
using World3D::Backend::PresentationMode;
using World3D::Backend::ResizeController;
using World3D::Backend::ResizeDecision;
using World3D::Backend::ResizeDecisionName;
using World3D::Backend::Status;
using World3D::Backend::SurfaceExtent;

namespace {

constexpr int PROBE_FRAMES = 3;

std::string Escape(const std::string &value)
{
	std::string escaped;
	for (char character : value) {
		if (character == '"' || character == '\\') escaped += '\\';
		escaped += character;
	}
	return escaped;
}

std::string JsonArray(const std::vector<std::string> &values)
{
	std::string text = "[";
	for (size_t index = 0; index < values.size(); ++index) {
		if (index > 0) text += ", ";
		text += '"' + Escape(values[index]) + '"';
	}
	return text + "]";
}

void Write(const std::filesystem::path &path, const std::string &text)
{
	std::ofstream file(path, std::ios::binary | std::ios::trunc);
	file << text;
}

[[noreturn]] void Finish(const std::filesystem::path &output, const std::string &body, bool accepted)
{
	Write(output / "result.json", fmt::format("{{\"schema_version\":1,\"probe\":\"W04-010-surface\",\"status\":\"{}\",{}}}\n", accepted ? "accepted" : "failed", body));
	/* The record is on disk, so leave immediately: running the ordinary exit
	 * path here would tear the video driver down from inside its own start-up
	 * call, which AppKit refuses. */
	std::fflush(nullptr);
	_exit(accepted ? 0 : 1);
}

/** Captures the one window this run owns; returns whether a PNG was written. */
bool CaptureWindow(NSWindow *window, const std::filesystem::path &path)
{
	if (window == nil || [window windowNumber] == 0) return false;
	CGImageRef image = CGWindowListCreateImage(CGRectNull, kCGWindowListOptionIncludingWindow, static_cast<CGWindowID>([window windowNumber]), kCGWindowImageBoundsIgnoreFraming);
	if (image == nullptr) return false;
	NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithCGImage:image];
	CGImageRelease(image);
	if (bitmap == nil) return false;
	NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
	[bitmap release];
	if (png == nil) return false;
	return [png writeToFile:[NSString stringWithUTF8String:path.c_str()] atomically:YES];
}

/** The mean colour of the centre of the capture, as evidence of what was shown. */
bool SampleCentre(const std::filesystem::path &path, uint32_t &red, uint32_t &green, uint32_t &blue)
{
	NSImage *image = [[NSImage alloc] initWithContentsOfFile:[NSString stringWithUTF8String:path.c_str()]];
	if (image == nil) return false;
	NSBitmapImageRep *bitmap = [NSBitmapImageRep imageRepWithData:[image TIFFRepresentation]];
	[image release];
	if (bitmap == nil) return false;
	const NSInteger width = [bitmap pixelsWide];
	const NSInteger height = [bitmap pixelsHigh];
	if (width < 8 || height < 8) return false;
	uint64_t sums[3] = {0, 0, 0};
	uint64_t samples = 0;
	for (NSInteger y = height / 3; y < 2 * height / 3; y += 4) {
		for (NSInteger x = width / 3; x < 2 * width / 3; x += 4) {
			NSColor *colour = [bitmap colorAtX:x y:y];
			if (colour == nil) continue;
			sums[0] += static_cast<uint64_t>([colour redComponent] * 255.0);
			sums[1] += static_cast<uint64_t>([colour greenComponent] * 255.0);
			sums[2] += static_cast<uint64_t>([colour blueComponent] * 255.0);
			++samples;
		}
	}
	if (samples == 0) return false;
	red = static_cast<uint32_t>(sums[0] / samples);
	green = static_cast<uint32_t>(sums[1] / samples);
	blue = static_cast<uint32_t>(sums[2] / samples);
	return true;
}

}

namespace {

/** Which run is armed, if any. */
std::string ArmedMode()
{
	const char *armed = std::getenv("OPENTTD_W04_010");
	const char *output = std::getenv("OUTPUT");
	if (armed == nullptr || output == nullptr || *output == '\0') return std::string();
	const std::string mode(armed);
	return mode == "surface-v1" || mode == "resize-v1" || mode == "fullscreen-v1" ? mode : std::string();
}

/** The window sizes the W04-012 stress walks through, in logical points. */
constexpr struct { uint32_t width; uint32_t height; } RESIZE_STEPS[] = {
	{800, 600}, {1024, 768}, {1024, 768}, {640, 480}, {1280, 720}, {900, 900}, {1280, 720}, {800, 600},
};

}

bool IsWorld3DSurfaceAdapterProbeEnabled()
{
	return !ArmedMode().empty();
}


namespace {

/**
 * W04-012: drives real window resizes through the controller and the facade,
 * capturing one frame per accepted size. Every report goes through
 * ResizeController, so the record shows how many were coalesced away and that
 * each frame rebuilt at most once.
 */
[[noreturn]] void RunResizeStress(const std::filesystem::path &output, NSWindow *window, NSView *view, void *host_view, const std::string &executable, const NativeSurface &first)
{
	auto session = std::make_unique<World3DCocoaEngineSession>(host_view, executable);
	OgreRenderBackend backend(std::move(session), RendererConfig{});
	const Status initialised = backend.Initialize(first.extent);
	if (!initialised) Finish(output, fmt::format("\"failure\":\"{}\"", Escape(initialised.GetError().DebugMessage())), false);

	ResizeController controller;
	controller.Adopt(first.extent);

	std::vector<std::string> steps;
	uint64_t rebuilds = 0;
	uint64_t frames = 0;
	bool every_aspect_matched = true;
	bool every_frame_rebuilt_once = true;
	bool every_frame_presented = true;

	for (const auto &step : RESIZE_STEPS) {
		/* Ask AppKit for the new size and let it settle. */
		[window setContentSize:NSMakeSize(step.width, step.height)];
		[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.10]];

		/* Two reports per frame: the duplicate is what coalescing removes. */
		const World3DCocoaViewMetrics metrics = World3DReadCocoaViewMetrics(host_view);
		const auto described = World3DDescribeCocoaSurface(host_view, metrics);
		if (!described.IsOk()) {
			steps.push_back(fmt::format("{}x{} rejected {}", step.width, step.height, Escape(described.GetError().Message())));
			every_aspect_matched = false;
			continue;
		}
		const SurfaceExtent extent = described.Value().extent;
		const ResizeDecision first_decision = controller.Report(extent);
		const ResizeDecision second_decision = controller.Report(extent);
		if (second_decision != ResizeDecision::Ignored) every_frame_rebuilt_once = false;

		int rebuilds_this_frame = 0;
		const auto rebuild = controller.TakeRebuild();
		if (rebuild.has_value()) {
			++rebuilds_this_frame;
			const Status resized = backend.Resize(*rebuild);
			if (!resized) Finish(output, fmt::format("\"failure\":\"{}\"", Escape(resized.GetError().DebugMessage())), false);
			++rebuilds;
		}
		/* A second boundary in the same frame must find nothing to do. */
		if (controller.TakeRebuild().has_value()) {
			++rebuilds_this_frame;
			every_frame_rebuilt_once = false;
		}
		if (rebuilds_this_frame > 1) every_frame_rebuilt_once = false;

		const Status begun = backend.BeginFrame();
		const Status submitted = begun.IsOk() ? backend.Submit() : begun;
		const Status ended = submitted.IsOk() ? backend.EndFrame() : submitted;
		if (!ended) Finish(output, fmt::format("\"failure\":\"{}\"", Escape(ended.GetError().DebugMessage())), false);
		++frames;
		/* Pumping the run loop lets the driver handle the window resize, and
		 * its resize path hides the renderer host until the ordinary runtime
		 * presents again. This probe is that runtime for this run, so it
		 * unhides the host itself before the capture. */
		[view setHidden:NO];
		[CATransaction flush];
		[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];

		/* One more frame after the host is back on screen, so the capture
		 * shows what this run presented rather than an empty layer. */
		if (backend.BeginFrame().IsOk() && backend.Submit().IsOk() && backend.EndFrame().IsOk()) ++frames;
		[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];

		const std::filesystem::path capture = output / fmt::format("resize-{}x{}.png", extent.drawable_width, extent.drawable_height);
		const bool captured = CaptureWindow(window, capture);
		uint32_t red = 0;
		uint32_t green = 0;
		uint32_t blue = 0;
		const bool sampled = captured && SampleCentre(capture, red, green, blue);
		if (!sampled || (red == 0 && green == 0 && blue == 0)) every_frame_presented = false;

		/* The aspect the renderer was built for, against the aspect of the
		 * view the window actually gave us. */
		const double built = controller.AspectRatio();
		const double reported = metrics.logical_height > 0.0 ? metrics.logical_width / metrics.logical_height : 0.0;
		const double difference = reported > 0.0 ? std::abs(built - reported) / reported : 1.0;
		if (difference > 0.005) every_aspect_matched = false;

		steps.push_back(fmt::format("{}x{} logical {}x{} drawable {}x{} decision {}/{} rebuilds {} aspect {:.5f} vs {:.5f} captured {}",
			step.width, step.height, extent.logical_width, extent.logical_height, extent.drawable_width, extent.drawable_height,
			ResizeDecisionName(first_decision), ResizeDecisionName(second_decision), rebuilds_this_frame, built, reported, captured ? fmt::format("{},{},{}", red, green, blue) : std::string("no")));
	}

	/* A zero drawable: the window is ordered out, so there is nothing to
	 * present to. No rebuild and no frame may happen while it is gone. */
	const uint64_t rebuilds_before_zero = controller.Rebuilds();
	const uint64_t frames_before_zero = backend.FrameCount();
	[window orderOut:nil];
	[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.10]];
	const ResizeDecision zero_decision = controller.Report(SurfaceExtent{});
	const bool zero_rebuilt = controller.TakeRebuild().has_value();
	const bool can_present_while_zero = controller.CanPresent();
	[window makeKeyAndOrderFront:nil];
	[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.10]];

	const Status shut_down = backend.Shutdown();
	const bool accepted = shut_down.IsOk() && every_frame_presented && every_aspect_matched && every_frame_rebuilt_once && zero_decision == ResizeDecision::Suspend && !zero_rebuilt && !can_present_while_zero && controller.Rebuilds() == rebuilds_before_zero && backend.FrameCount() == frames_before_zero && frames == 2 * std::size(RESIZE_STEPS);

	Finish(output, fmt::format("\"mode\":\"resize-v1\",\"every_frame_presented\":{},\"frames\":{},\"rebuilds\":{},\"unique_sizes\":{},\"every_frame_rebuilt_at_most_once\":{},\"every_aspect_within_half_percent\":{},\"zero_drawable_decision\":\"{}\",\"zero_drawable_rebuilt\":{},\"zero_drawable_presentable\":{},\"steps\":{}",
		every_frame_presented ? "true" : "false", frames, rebuilds, 5, every_frame_rebuilt_once ? "true" : "false", every_aspect_matched ? "true" : "false",
		ResizeDecisionName(zero_decision), zero_rebuilt ? "true" : "false", can_present_while_zero ? "true" : "false", JsonArray(steps)), accepted);
}

}


namespace {

/**
 * W04-015: ten windowed/fullscreen toggles on a real window. Each transition
 * goes through DisplayTransitionController, so the record shows what was
 * actually redone, and the identities that must survive a toggle are compared
 * before and after.
 */
[[noreturn]] void RunFullscreenToggles(const std::filesystem::path &output, NSWindow *window, NSView *view, void *host_view, const std::string &executable, const NativeSurface &first)
{
	auto session = std::make_unique<World3DCocoaEngineSession>(host_view, executable);
	World3DCocoaEngineSession *observer = session.get();
	OgreRenderBackend backend(std::move(session), RendererConfig{});
	const Status initialised = backend.Initialize(first.extent);
	if (!initialised) Finish(output, fmt::format("\"failure\":\"{}\"", Escape(initialised.GetError().DebugMessage())), false);

	const auto describe_display = [&](PresentationMode mode) {
		const World3DCocoaViewMetrics metrics = World3DReadCocoaViewMetrics(host_view);
		DisplayState state;
		state.mode = mode;
		state.scale = static_cast<float>(metrics.backing_scale);
		state.extent = {static_cast<uint32_t>(metrics.logical_width + 0.5), static_cast<uint32_t>(metrics.logical_height + 0.5), static_cast<uint32_t>(metrics.drawable_width + 0.5), static_cast<uint32_t>(metrics.drawable_height + 0.5)};
		NSColorSpace *space = window.colorSpace;
		state.colour_space = space == nil || space.localizedName == nil ? std::string("unknown") : std::string(space.localizedName.UTF8String);
		return state;
	};

	const auto present = [&]() {
		[view setHidden:NO];
		[CATransaction flush];
		return backend.BeginFrame().IsOk() && backend.Submit().IsOk() && backend.EndFrame().IsOk();
	};

	DisplayTransitionController display;
	display.Adopt(describe_display(PresentationMode::Windowed));
	if (!present()) Finish(output, "\"failure\":\"the first frame could not be presented\"", false);

	/* What a toggle must not disturb. */
	const uintptr_t session_identity = reinterpret_cast<uintptr_t>(observer);
	const size_t creates_before = observer->Record().size();
	const bool key_before = [window isKeyWindow];
	const bool app_active_before = [NSApp isActive];

	std::vector<std::string> steps;
	int toggles = 0;
	int toggles_completed = 0;
	bool every_frame_presented = true;
	bool every_toggle_completed = true;

	for (int toggle = 0; toggle < 10; ++toggle) {
		for (int half = 0; half < 2; ++half) {
			/* What the toggle should reach is the opposite of where the window
			 * actually is, not of where this loop assumed it would be. */
			const bool was_fullscreen = ([window styleMask] & NSWindowStyleMaskFullScreen) != 0;
			const bool going_fullscreen = !was_fullscreen;
			/* AppKit refuses a fullscreen transition for a window that is not
			 * in the active application, and a run launched from a shell does
			 * not always get the front on the first ask, so each transition is
			 * retried a few times before it counts as refused. */
			for (int attempt = 0; attempt < 3; ++attempt) {
				[NSApp activateIgnoringOtherApps:YES];
				[window makeKeyAndOrderFront:nil];
				[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.15]];
				[window toggleFullScreen:nil];
				bool settled = false;
				for (int wait = 0; wait < 80 && !settled; ++wait) {
					[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
					settled = (([window styleMask] & NSWindowStyleMaskFullScreen) != 0) == going_fullscreen;
				}
				if (settled) break;
			}
			const bool in_fullscreen = ([window styleMask] & NSWindowStyleMaskFullScreen) != 0;
			(void)half;
			if (in_fullscreen != going_fullscreen) {
				/* AppKit refuses a fullscreen transition while the application
				 * is not frontmost, which a run launched from a shell cannot
				 * always be. The refusal is recorded rather than hidden. */
				every_toggle_completed = false;
			} else {
				++toggles_completed;
			}
			const DisplayState next = describe_display(in_fullscreen ? PresentationMode::BorderlessFullscreen : PresentationMode::Windowed);
			const DisplayTransitionPlan plan = display.Plan(next);
			if (plan.rebuild_targets) {
				const Status resized = backend.Resize(next.extent);
				if (!resized) Finish(output, fmt::format("\"failure\":\"{}\"", Escape(resized.GetError().DebugMessage())), false);
			}
			display.Apply(next, plan);
			if (!present()) every_frame_presented = false;
			++toggles;
			steps.push_back(fmt::format("{} {}x{} scale {}{}{}", in_fullscreen ? "fullscreen" : "windowed", next.extent.drawable_width, next.extent.drawable_height, static_cast<double>(next.scale), plan.rebuild_targets ? " rebuild" : "", plan.recreate_colour_pipeline ? " colour" : ""));
		}
	}

	const bool key_after = [window isKeyWindow];
	const bool app_active_after = [NSApp isActive];
	const bool same_session = reinterpret_cast<uintptr_t>(observer) == session_identity;
	/* A toggle must not have created another engine: only resize entries may
	 * have been appended, never another "create root". */
	size_t root_creations = 0;
	for (const std::string &entry : observer->Record()) {
		if (entry == "create root") ++root_creations;
	}

	/* One more presented frame with the host on screen, as the resize stress
	 * does: a driver-side transition leaves it hidden until something
	 * presents. */
	[NSApp activateIgnoringOtherApps:YES];
	[window makeKeyAndOrderFront:nil];
	if (!present()) every_frame_presented = false;
	[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.10]];

	const std::filesystem::path capture = output / "after-toggles.png";
	const bool captured = CaptureWindow(window, capture);
	uint32_t red = 0;
	uint32_t green = 0;
	uint32_t blue = 0;
	const bool sampled = captured && SampleCentre(capture, red, green, blue);

	const Status shut_down = backend.Shutdown();
	const bool accepted = shut_down.IsOk() && every_frame_presented && toggles_completed >= 20 && same_session && root_creations == 1 && key_after == key_before && app_active_after == app_active_before && sampled && !(red == 0 && green == 0 && blue == 0) && toggles == 20;

	Finish(output, fmt::format("\"mode\":\"fullscreen-v1\",\"toggles\":{},\"toggles_completed\":{},\"frames\":{},\"mode_changes\":{},\"target_rebuilds\":{},\"colour_pipeline_recreations\":{},\"adapter_recreations\":{},\"engine_root_creations\":{},\"same_session\":{},\"every_toggle_completed\":{},\"every_frame_presented\":{},\"key_window_before_after\":[{},{}],\"app_active_before_after\":[{},{}],\"records_before\":{},\"centre_rgb\":[{},{},{}],\"steps\":{}",
		toggles, toggles_completed, backend.FrameCount(), display.ModeChanges(), display.TargetRebuilds(), display.ColourPipelineRecreations(), display.AdapterRecreations(), root_creations,
		same_session ? "true" : "false", every_toggle_completed ? "true" : "false", every_frame_presented ? "true" : "false",
		key_before ? "true" : "false", key_after ? "true" : "false", app_active_before ? "true" : "false", app_active_after ? "true" : "false",
		creates_before, red, green, blue, JsonArray(steps)), accepted);
}

}

void RunWorld3DSurfaceAdapterProbe(void *host_view, void *window_pointer, const char *executable)
{
	const std::filesystem::path output(std::getenv("OUTPUT"));
	std::error_code error_code;
	std::filesystem::create_directories(output, error_code);
	NSWindow *window = (__bridge NSWindow *)window_pointer;
	NSView *view = (__bridge NSView *)host_view;

	if (![NSThread isMainThread]) Finish(output, "\"failure\":\"the probe ran off the main thread\"", false);

	/* The capture needs a window that is actually on screen. */
	[NSApp activateIgnoringOtherApps:YES];
	[window makeKeyAndOrderFront:nil];
	[view setHidden:NO];
	[CATransaction flush];

	const World3DCocoaViewMetrics metrics = World3DReadCocoaViewMetrics(host_view);
	const auto described = World3DDescribeCocoaSurface(host_view, metrics);
	if (!described.IsOk()) {
		Finish(output, fmt::format("\"failure\":\"{}\"", Escape(described.GetError().DebugMessage())), false);
	}
	const NativeSurface surface = described.Value();

	if (ArmedMode() == "fullscreen-v1") {
		RunFullscreenToggles(output, window, view, host_view, executable == nullptr ? std::string() : std::string(executable), surface);
	}
	if (ArmedMode() == "resize-v1") {
		RunResizeStress(output, window, view, host_view, executable == nullptr ? std::string() : std::string(executable), surface);
	}

	auto session = std::make_unique<World3DCocoaEngineSession>(host_view, executable == nullptr ? std::string() : std::string(executable));
	World3DCocoaEngineSession *observer = session.get();
	const std::string geometry = fmt::format("\"scale\":{},\"logical\":[{},{}],\"drawable\":[{},{}]", static_cast<double>(surface.scale), surface.extent.logical_width, surface.extent.logical_height, surface.extent.drawable_width, surface.extent.drawable_height);

	OgreRenderBackend backend(std::move(session), RendererConfig{});
	const Status initialised = backend.Initialize(surface.extent);
	if (!initialised) {
		Finish(output, fmt::format("{},\"failure\":\"{}\"", geometry, Escape(initialised.GetError().DebugMessage())), false);
	}

	for (int frame = 0; frame < PROBE_FRAMES; ++frame) {
		const Status begun = backend.BeginFrame();
		const Status submitted = begun.IsOk() ? backend.Submit() : begun;
		const Status ended = submitted.IsOk() ? backend.EndFrame() : submitted;
		if (!ended) {
			Finish(output, fmt::format("{},\"frames\":{},\"failure\":\"{}\"", geometry, frame, Escape(ended.GetError().DebugMessage())), false);
		}
		/* Let the window server composite what was just presented. */
		[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
	}

	const std::filesystem::path capture = output / "window.png";
	const bool captured = CaptureWindow(window, capture);
	uint32_t red = 0;
	uint32_t green = 0;
	uint32_t blue = 0;
	const bool sampled = captured && SampleCentre(capture, red, green, blue);

	/* Teardown: the session releases the compositor before this function
	 * returns, which is before the driver releases the native view. */
	const bool held_view_before_shutdown = observer->HoldsView();
	const Status shut_down = backend.Shutdown();
	const bool holds_view_after_shutdown = observer->HoldsView();
	const std::vector<std::string> record = observer->Record();

	const std::string body = fmt::format("{},\"frames\":{},\"captured\":{},\"centre_rgb\":[{},{},{}],\"held_view_before_shutdown\":{},\"holds_view_after_shutdown\":{},\"live_objects_after_shutdown\":{},\"stages\":{},\"record\":{}",
		geometry, backend.FrameCount(), captured ? "true" : "false", red, green, blue,
		held_view_before_shutdown ? "true" : "false", holds_view_after_shutdown ? "true" : "false",
		backend.LiveObjectCount(), ENGINE_STAGES.size(), JsonArray(record));

	const bool accepted = shut_down.IsOk() && captured && sampled && held_view_before_shutdown && !holds_view_after_shutdown && backend.LiveObjectCount() == 0 && backend.FrameCount() == PROBE_FRAMES;
	Finish(output, body, accepted);
}
