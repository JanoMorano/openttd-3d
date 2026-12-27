/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/lifecycle.h"
using namespace World3D::Frontend;

TEST_CASE("W35-005 only the current surface scene and world can present")
{
	FrontendLifecycle life;
	CHECK_FALSE(life.Admit({})); CHECK_FALSE(life.Attach(0, {64, 64, 128, 128}));
	REQUIRE(life.Attach(9, {64, 64, 128, 128}));
	CHECK(life.Admit({9, 1, 0})); CHECK_FALSE(life.Attach(10, {64, 64, 128, 128}));
	REQUIRE(life.PublishScene(2, 41));
	CHECK(life.Admit({9, 2, 41}));
	for (const auto stale : {SceneStamp{8, 2, 41}, SceneStamp{9, 1, 41}, SceneStamp{9, 2, 40}}) CHECK_FALSE(life.Admit(stale));
	CHECK_FALSE(life.PublishScene(2, 42)); CHECK_FALSE(life.PublishScene(1, 42));
	REQUIRE(life.PublishScene(3, 0)); // New menu scene, not a stale world.
	CHECK(life.Admit({9, 3, 0})); CHECK_FALSE(life.Admit({9, 2, 41}));
}

TEST_CASE("W35-005 ten resize suspend restore cycles retire pending frames")
{
	FrontendLifecycle life; REQUIRE(life.Attach(1, {64, 64, 128, 128}));
	for (uint32_t cycle = 0; cycle < 10; ++cycle) {
		const auto previous = life.Stamp(); life.SetFocused(true); REQUIRE(life.CaptureAllowed());
		REQUIRE(life.SurfaceChanged({80 + cycle, 64, 160 + 2 * cycle, 128}));
		CHECK_FALSE(life.Admit(previous)); CHECK_FALSE(life.CaptureAllowed());
		const auto resized = life.Stamp(); CHECK(life.Admit(resized));
		REQUIRE(life.SurfaceChanged({})); CHECK(life.State() == SurfaceState::Suspended);
		CHECK_FALSE(life.Admit(resized)); CHECK_FALSE(life.CaptureAllowed());
		REQUIRE(life.SurfaceChanged({64, 64, 128, 128}));
		CHECK(life.Admit(life.Stamp())); CHECK_FALSE(life.Admit(resized));
	}
	CHECK(life.Stamp().surface_generation == 31);
	const auto current = life.Stamp(); REQUIRE(life.SurfaceChanged({64, 64, 128, 128})); CHECK(life.Admit(current));
	CHECK_FALSE(life.SurfaceChanged({64, 64, 32, 32})); CHECK(life.Admit(current));
}

TEST_CASE("W35-005 focus loss fault and stop release admission without resurrection")
{
	for (const bool fault : {false, true}) {
		FrontendLifecycle life; REQUIRE(life.Attach(1, {64, 64, 64, 64}));
		life.SetFocused(true); REQUIRE(life.CaptureAllowed());
		life.SetFocused(false); CHECK_FALSE(life.CaptureAllowed()); CHECK(life.Admit(life.Stamp()));
		life.SetFocused(true); const auto pending = life.Stamp();
		if (fault) life.Fail(); else life.Stop();
		CHECK_FALSE(life.CaptureAllowed()); CHECK_FALSE(life.Admit(pending));
		CHECK_FALSE(life.PublishScene(2, 1)); CHECK_FALSE(life.SurfaceChanged({80, 80, 80, 80}));
		CHECK_FALSE(life.Attach(2, {80, 80, 80, 80}));
		life.SetFocused(true); CHECK_FALSE(life.CaptureAllowed());
		life.Stop(); const auto stopped = life.Stamp(); life.Stop();
		CHECK(life.State() == SurfaceState::Stopped); CHECK(life.Stamp().surface_generation == stopped.surface_generation);
	}
}

#if defined(WORLD3D_V2_LIFECYCLE_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/world3d_cocoa_view_adapter.h"
#include "../video/cocoa/world3d_frontend.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/world3d.h"
#include "../blitter/factory.hpp"
#include <thread>

TEST_CASE("W35-005 Metal lifecycle retires resized suspended failed and stopped work", "[.world3d-native]")
{
	@autoreleasepool {
		REQUIRE(ProcessRenderGuard().EnableVoxelMode());
		REQUIRE(BlitterFactory::SelectBlitter("32bpp-simple"));
		DriverFactoryBase::SelectDriver("cocoa:no_threads", Driver::Type::Video);
		auto *driver = static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()); REQUIRE(driver);
		struct Cleanup { ~Cleanup() { VideoDriver::GetInstance()->SetMouseLocked(false); VideoDriver::GetInstance()->Stop(); } } cleanup;
		NSView *host = driver->world3d_renderer_host; REQUIRE(host != nil);
		const auto generation = GetWorld3DCocoaViewAdapter().GetHandle().generation;
		const char *executable = [NSBundle.mainBundle.executablePath fileSystemRepresentation];
		World3DFrontend frontend; std::string error;
		const auto require = [&](bool success) { INFO(error); REQUIRE(success); };
		require(frontend.Start(executable, host, generation, error));
		require(frontend.Present(error));
		require(frontend.Present(frontend.Lifecycle().Stamp(), error));
		const auto old_scene = frontend.Lifecycle().Stamp();
		require(frontend.PublishScene(2, 0, error)); CHECK_FALSE(frontend.Present(old_scene, error)); require(frontend.Present(error));
		std::array<bool, 7> rejected{};
		std::thread foreign([&] {
			std::string worker_error;
			rejected[0] = !frontend.Present(worker_error);
			rejected[1] = !frontend.SurfaceChanged(worker_error);
			rejected[2] = !frontend.SetSuspended(true, worker_error);
			rejected[3] = !frontend.FocusChanged(false, worker_error);
			rejected[4] = !frontend.DeviceLost(worker_error);
			rejected[5] = !frontend.PublishScene(3, 0, worker_error);
			rejected[6] = !frontend.Stop(worker_error);
		}); foreign.join();
		for (bool refused : rejected) CHECK(refused);
		CHECK(frontend.Lifecycle().State() == SurfaceState::Ready); require(frontend.Present(error));
		REQUIRE(frontend.Resources().Progress()); // Load the extension before its first retirement.
		for (unsigned cycle = 0; cycle < 10; ++cycle) {
			const auto old = frontend.Lifecycle().Stamp();
			[host setFrameSize:NSMakeSize(120 + cycle, 100 + cycle)];
			require(frontend.SurfaceChanged(error)); CHECK_FALSE(frontend.Present(old, error));
			require(frontend.Present(error));
			REQUIRE(frontend.Resources().Progress()); // Rebind native storage/fence APIs in the new lifetime.
			const auto resized = frontend.Lifecycle().Stamp();
			require(frontend.SetSuspended(true, error)); CHECK(host.subviews.count == 0);
			CHECK_FALSE(frontend.Present(resized, error));
			require(frontend.SetSuspended(false, error)); CHECK_FALSE(frontend.Present(resized, error));
			require(frontend.Present(error));
			World3DRuntimeFrameWitness witness{}; require(frontend.Resources().GetLastPresentWitness(witness, error));
			CHECK(witness.generation == generation + 3 * (cycle + 1));
			CHECK(witness.engine == 1); CHECK(witness.renderer_children == 1); CHECK(witness.native_windows == 1);
		}
		require(frontend.FocusChanged(true, error)); CHECK(frontend.Lifecycle().CaptureAllowed());
		require(driver->SetMouseLocked(true)); require(frontend.FocusChanged(false, error));
		CHECK_FALSE(frontend.Lifecycle().CaptureAllowed()); CHECK_FALSE(World3D::IsMouseCaptured());
		require(frontend.Present(error));
		const auto pending = frontend.Lifecycle().Stamp();
		require(driver->SetMouseLocked(true)); require(frontend.DeviceLost(error));
		CHECK(frontend.Lifecycle().State() == SurfaceState::Failed);
		CHECK_FALSE(frontend.Lifecycle().CaptureAllowed()); CHECK_FALSE(frontend.Present(pending, error));
		CHECK(host.subviews.count == 0); CHECK_FALSE(World3D::IsMouseCaptured());
		require(frontend.Stop(error)); require(frontend.Stop(error));
		CHECK_FALSE(frontend.Present(pending, error));
		World3DFrontend stopping;
		require(stopping.Start(executable, host, 1024, error)); require(stopping.Present(error));
		const auto stopped_work = stopping.Lifecycle().Stamp();
		require(driver->SetMouseLocked(true)); require(stopping.Stop(error)); require(stopping.Stop(error));
		CHECK_FALSE(stopping.Present(stopped_work, error)); CHECK(host.subviews.count == 0);
		World3DFrontend failed_present;
		require(failed_present.Start(executable, host, 2048, error)); require(failed_present.Present(error));
		require(failed_present.Resources().SetActive(false, error)); // Real owner now refuses presentation.
		CHECK_FALSE(failed_present.Present(error)); CHECK_FALSE(error.empty());
		CHECK(failed_present.Lifecycle().State() == SurfaceState::Failed);
		CHECK(host.subviews.count == 0); require(failed_present.Stop(error));
		CHECK(ProcessRenderGuard().CheckNoClassicWork()); CHECK(NSApp.windows.count == 1);
	}
}
#endif
