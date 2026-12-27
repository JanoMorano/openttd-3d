/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../video/cocoa/world3d_frontend.h"
#include "../world3d/frontend/render_guard.h"

namespace {
World3DRuntimeFrameWitness NativeWitness()
{
	return {7, 0, 2, 2, 11, 12, 13, 14, 0, 15, 16, 1, 1, 2, 1, 1, 1};
}
}

TEST_CASE("W35-004 native witness requires real stable resources and a new present")
{
	const auto before = NativeWitness(); auto after = before;
	CHECK_FALSE(World3DValidateVoxelPresent({}, {}, 0));
	CHECK_FALSE(World3DValidateVoxelPresent(before, after, 7));
	++after.render_sequence; ++after.present_sequence;
	CHECK(World3DValidateVoxelPresent(before, after, 7));
	CHECK_FALSE(World3DValidateVoxelPresent(before, after, 0));
	CHECK_FALSE(World3DValidateVoxelPresent(before, after, 8));
	for (auto field : {&World3DRuntimeFrameWitness::root_identity, &World3DRuntimeFrameWitness::render_system_identity,
		&World3DRuntimeFrameWitness::workspace_identity, &World3DRuntimeFrameWitness::readback_workspace_identity,
		&World3DRuntimeFrameWitness::native_window_identity, &World3DRuntimeFrameWitness::host_view_identity}) {
		auto bad = after; bad.*field = 0; CHECK_FALSE(World3DValidateVoxelPresent(before, bad, 7));
		bad.*field = 99; CHECK_FALSE(World3DValidateVoxelPresent(before, bad, 7));
	}
}

TEST_CASE("W35-004 native witness rejects overlays uploads count drift and sequence overflow")
{
	const auto before = NativeWitness(); auto after = before;
	++after.render_sequence; ++after.present_sequence;
	CHECK(World3DValidateVoxelPresent(before, after, 7));
	for (auto field : {&World3DRuntimeFrameWitness::upload_sequence, &World3DRuntimeFrameWitness::overlay_identity}) {
		auto bad = before; bad.*field = 1; CHECK_FALSE(World3DValidateVoxelPresent(bad, after, 7));
		bad = after; bad.*field = 1; CHECK_FALSE(World3DValidateVoxelPresent(before, bad, 7));
	}
	for (auto field : {&World3DRuntimeFrameWitness::engine, &World3DRuntimeFrameWitness::render_system,
		&World3DRuntimeFrameWitness::workspace, &World3DRuntimeFrameWitness::renderer_children,
		&World3DRuntimeFrameWitness::native_windows, &World3DRuntimeFrameWitness::active}) {
		auto bad = after; ++(bad.*field); CHECK_FALSE(World3DValidateVoxelPresent(before, bad, 7));
		bad = before; ++(bad.*field); CHECK_FALSE(World3DValidateVoxelPresent(bad, after, 7));
	}
	auto bad_sequence = after; ++bad_sequence.render_sequence;
	CHECK_FALSE(World3DValidateVoxelPresent(before, bad_sequence, 7));
	bad_sequence = after; ++bad_sequence.render_sequence; ++bad_sequence.present_sequence;
	CHECK_FALSE(World3DValidateVoxelPresent(before, bad_sequence, 7));
	auto bad = before; bad.render_sequence = UINT64_MAX; bad.present_sequence = UINT64_MAX;
	after.render_sequence = 0; after.present_sequence = 0;
	CHECK_FALSE(World3DValidateVoxelPresent(bad, after, 7));
}

#if defined(WORLD3D_V2_FRONTEND_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/world3d_cocoa_view_adapter.h"
#include "../blitter/factory.hpp"
#include "../window_func.h"
#include "../window_type.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"

TEST_CASE("W35-004 Metal boot borrows original Cocoa host without a map", "[.world3d-native]")
{
	@autoreleasepool {
		auto &guard = World3D::Frontend::ProcessRenderGuard(); REQUIRE(guard.EnableVoxelMode());
		REQUIRE([NSThread isMainThread]);
		REQUIRE(FindWindowById(WindowClass::MainWindow, 0) == nullptr);
		REQUIRE_FALSE(World3D::Snapshot::LatestTickSnapshot());
		REQUIRE(BlitterFactory::SelectBlitter("32bpp-simple"));
		DriverFactoryBase::SelectDriver("cocoa:no_threads", Driver::Type::Video);
		auto *driver = static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()); REQUIRE(driver);
		struct Cleanup { ~Cleanup() { VideoDriver::GetInstance()->Stop(); } } cleanup;
		REQUIRE(driver->world3d_renderer_host != nil);
		const auto handle = GetWorld3DCocoaViewAdapter().GetHandle(); REQUIRE(handle.generation != 0);
		const auto window = reinterpret_cast<uintptr_t>(driver->window);
		const auto host = reinterpret_cast<uintptr_t>(driver->world3d_renderer_host);
		World3DFrontend frontend; std::string error;
		const bool started = frontend.Start([NSBundle.mainBundle.executablePath fileSystemRepresentation], driver->world3d_renderer_host, handle.generation, error);
		INFO(error); REQUIRE(started);
		const bool presented = frontend.Present(error);
		INFO(error); REQUIRE(presented); REQUIRE(frontend.Present(error));
		World3DRuntimeFrameWitness witness{};
		REQUIRE(frontend.Resources().GetLastPresentWitness(witness, error));
		CHECK(witness.present_sequence == 2); CHECK(witness.upload_sequence == 0); CHECK(witness.overlay_identity == 0);
		CHECK(witness.native_window_identity != 0); CHECK(witness.host_view_identity == host);
		CHECK(reinterpret_cast<uintptr_t>(driver->world3d_renderer_host.window) == window);
		CHECK(NSApp.windows.count == 1);
		CHECK(witness.engine == 1); CHECK(witness.native_windows == 1); CHECK(witness.renderer_children == 1);
		CHECK(guard.Trace().native_presents == 2); CHECK(guard.CheckNoClassicWork());
		CHECK(FindWindowById(WindowClass::MainWindow, 0) == nullptr);
		CHECK_FALSE(World3D::Snapshot::LatestTickSnapshot());
		std::vector<uint8_t> pixels; World3DRuntimeExtent extent{};
		REQUIRE(frontend.Resources().ReadbackRGBA8(pixels, extent, error));
		REQUIRE(pixels.size() == size_t(extent.width) * extent.height * 4);
		REQUIRE_FALSE(pixels.empty());
		CHECK(pixels[0] > 0); CHECK(pixels[1] > pixels[0]); CHECK(pixels[2] > pixels[1]); CHECK(pixels[3] == 255);
		REQUIRE(frontend.Stop(error)); REQUIRE(frontend.Stop(error));
		World3DRuntimeCleanupWitness released{};
		REQUIRE(frontend.Resources().GetLastCleanupWitness(released, error));
		CHECK(released.engine == 0); CHECK(released.workspace == 0); CHECK(released.renderer_children == 0);
		CHECK(released.destroy_completed == 1); CHECK(released.library_close_completed == 1);
		CHECK(driver->world3d_renderer_host.subviews.count == 0);
	}
}
#endif
