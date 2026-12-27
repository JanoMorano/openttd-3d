/* Pure validation tests; no Cocoa handler or production controller is invoked. */
#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"
#include "../video/cocoa/world3d_production_cycle_validation.h"

#include <filesystem>
#include <fstream>

namespace {
World3DProductionSnapshot Snapshot() { return {101, 0x1000, 0x2000, 0x3000, 0x4000, 0x5000, 0x6000, 0x7000, 512, 512, 3, 4, 7}; }
World3DRuntimeFrameWitness Present() { return {7, 1, 1, 1, 1, 2, 3, 4, 5, 6, 7, 1, 1, 1, 1, 1, 1}; }
World3DRuntimeCleanupWitness Cleanup() { return {0, 100, 100, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 1}; }
W02_015_Admission Admission() { return {true, true, true, true, true, true, true, true, true, true, true, true, true, true, true, true}; }
W02_015_WindowVisibility Visibility() { return {true, true, true, true, true, false, true, true, true}; }
}

TEST_CASE("W02-015 B4c frame and snapshot validators")
{
	SECTION("accepts one exact six-event frame") {
		W02_015_FrameValidator validator;
		for (uint8_t event = 0; event != 6; ++event) REQUIRE(validator.Observe(static_cast<World3DProductionFrameWitness>(event), 1));
		CHECK(validator.complete);
	}
	SECTION("rejects replay, order, and snapshot binding") {
		W02_015_FrameValidator validator;
		REQUIRE(validator.Observe(World3DProductionFrameWitness::Begin, 1));
		CHECK_FALSE(validator.Observe(World3DProductionFrameWitness::Begin, 1));
		CHECK_FALSE(validator.Observe(World3DProductionFrameWitness::DrawDirtyBlocks, 1));
		CHECK_FALSE(validator.Observe(World3DProductionFrameWitness::RedrawScreenRect, 2));
	}
	SECTION("rejects each immutable snapshot field and tick regression") {
		const auto base = Snapshot(); auto changed = base;
		CHECK(W02_015_ValidSnapshot(base, base, base));
		changed.tick = 100; CHECK_FALSE(W02_015_ValidSnapshot(base, base, changed)); changed = base;
		changed.map_seal++; CHECK_FALSE(W02_015_ValidSnapshot(base, base, changed)); changed = base;
		changed.main_window_identity++; CHECK_FALSE(W02_015_ValidSnapshot(base, base, changed)); changed = base;
		changed.main_viewport_identity++; CHECK_FALSE(W02_015_ValidSnapshot(base, base, changed)); changed = base;
		changed.screen_identity++; CHECK_FALSE(W02_015_ValidSnapshot(base, base, changed)); changed = base;
		changed.view_identity++; CHECK_FALSE(W02_015_ValidSnapshot(base, base, changed)); changed = base;
		changed.vehicle_hash++; CHECK_FALSE(W02_015_ValidSnapshot(base, base, changed)); changed = base;
		changed.gui_hash++; CHECK_FALSE(W02_015_ValidSnapshot(base, base, changed)); changed = base;
		changed.map_width = 256; CHECK_FALSE(W02_015_ValidSnapshot(base, base, changed)); changed = base;
		changed.map_height = 256; CHECK_FALSE(W02_015_ValidSnapshot(base, base, changed)); changed = base;
		changed.vehicle_count++; CHECK_FALSE(W02_015_ValidSnapshot(base, base, changed)); changed = base;
		changed.gui_count++; CHECK_FALSE(W02_015_ValidSnapshot(base, base, changed)); changed = base;
		changed.generation++; CHECK_FALSE(W02_015_ValidSnapshot(base, base, changed));
	}
}

TEST_CASE("W02-015 B4c present and Classic validators")
{
	SECTION("accepts 100 exact per-present legs") {
		const auto base = Present(); for (uint64_t cycle = 1; cycle <= 100; ++cycle) { auto witness = base; witness.upload_sequence = witness.render_sequence = witness.present_sequence = cycle; REQUIRE(W02_015_ValidPresent(witness, base, cycle, 7, 7, true)); }
	}
	SECTION("rejects present sequence, generation, identities, and counts") {
		const auto base = Present(); auto changed = base;
		changed.upload_sequence = 2; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.render_sequence = 2; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.present_sequence = 2; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.generation++; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.root_identity++; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.render_system_identity++; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.workspace_identity++; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.readback_workspace_identity++; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.overlay_identity++; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.native_window_identity++; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.host_view_identity++; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.engine = 0; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.render_system = 0; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.workspace = 0; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.renderer_children++; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.native_windows = 2; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true)); changed = base;
		changed.active = 0; CHECK_FALSE(W02_015_ValidPresent(changed, base, 1, 7, 7, true));
	}
	SECTION("requires queued and stable post-flush Classic completion") {
		W02_015_ClassicValidator validator;
		CHECK_FALSE(validator.Complete(800, 600, 800, 1, 2, 7));
		validator.queued = true; REQUIRE(validator.Complete(800, 600, 800, 1, 2, 7));
		CHECK_FALSE(validator.Complete(801, 600, 800, 1, 2, 7));
		CHECK_FALSE(validator.Complete(800, 601, 800, 1, 2, 7));
		CHECK_FALSE(validator.Complete(800, 600, 801, 1, 2, 7));
		CHECK_FALSE(validator.Complete(800, 600, 800, 2, 2, 7));
		CHECK_FALSE(validator.Complete(800, 600, 800, 1, 3, 7));
		CHECK_FALSE(validator.Complete(800, 600, 800, 1, 2, 8));
	}
}

TEST_CASE("W02-015 B4c admission, cleanup, timeout, disruption, and writes")
{
		SECTION("requires every admission predicate") {
			for (bool W02_015_Admission::*field : {&W02_015_Admission::exact_gate, &W02_015_Admission::core_phase, &W02_015_Admission::exact_cycles, &W02_015_Admission::exact_timeout, &W02_015_Admission::package_requested, &W02_015_Admission::exit_on_complete, &W02_015_Admission::absolute_paths, &W02_015_Admission::descendant, &W02_015_Admission::exact_bundle, &W02_015_Admission::exact_executable, &W02_015_Admission::normal_game, &W02_015_Admission::owner, &W02_015_Admission::inactive, &W02_015_Admission::one_window, &W02_015_Admission::stable_adapter, &W02_015_Admission::opengfx}) { auto admission = Admission(); CHECK(W02_015_ValidAdmission(admission)); admission.*field = false; CHECK_FALSE(W02_015_ValidAdmission(admission)); }
		}
		SECTION("requires a visible, active, key, main, frontmost non-miniaturized window for screenshots") {
			for (bool W02_015_WindowVisibility::*field : {&W02_015_WindowVisibility::attached, &W02_015_WindowVisibility::visible, &W02_015_WindowVisibility::on_screen, &W02_015_WindowVisibility::key, &W02_015_WindowVisibility::main, &W02_015_WindowVisibility::app_active, &W02_015_WindowVisibility::active_window, &W02_015_WindowVisibility::frontmost}) { auto visibility = Visibility(); CHECK(W02_015_ValidScreenshotVisibility(visibility)); visibility.*field = false; CHECK_FALSE(W02_015_ValidScreenshotVisibility(visibility)); }
			auto miniaturized = Visibility(); miniaturized.miniaturized = true; CHECK_FALSE(W02_015_ValidScreenshotVisibility(miniaturized));
	}
	SECTION("requires zeroed renderer cleanup but stable Cocoa count and sequences") {
		auto cleanup = Cleanup(); CHECK(W02_015_ValidCleanup(cleanup, 1));
		cleanup.generation = 1; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1)); cleanup = Cleanup(); cleanup.upload_sequence = 99; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1));
		cleanup = Cleanup(); cleanup.render_sequence = 99; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1)); cleanup = Cleanup(); cleanup.present_sequence = 99; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1));
		cleanup = Cleanup(); cleanup.root_identity = 1; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1)); cleanup = Cleanup(); cleanup.render_system_identity = 1; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1));
		cleanup = Cleanup(); cleanup.workspace_identity = 1; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1)); cleanup = Cleanup(); cleanup.readback_workspace_identity = 1; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1));
		cleanup = Cleanup(); cleanup.overlay_identity = 1; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1)); cleanup = Cleanup(); cleanup.native_window_identity = 1; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1));
		cleanup = Cleanup(); cleanup.host_view_identity = 1; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1)); cleanup = Cleanup(); cleanup.engine = 1; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1));
		cleanup = Cleanup(); cleanup.render_system = 1; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1)); cleanup = Cleanup(); cleanup.workspace = 1; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1));
		cleanup = Cleanup(); cleanup.renderer_children = 1; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1)); cleanup = Cleanup(); cleanup.native_windows = 2; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1));
		cleanup = Cleanup(); cleanup.active = 1; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1)); cleanup = Cleanup(); cleanup.destroy_completed = 0; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1));
		cleanup = Cleanup(); cleanup.library_close_completed = 0; CHECK_FALSE(W02_015_ValidCleanup(cleanup, 1));
	}
	SECTION("rejects timeout and all core AppKit disruptions") {
		CHECK_FALSE(W02_015_TimedOut(std::chrono::seconds(240), std::chrono::seconds(5)));
		CHECK(W02_015_TimedOut(std::chrono::seconds(241), std::chrono::seconds(1)));
		CHECK(W02_015_TimedOut(std::chrono::seconds(1), std::chrono::seconds(6)));
		for (const char *event : {"NSWindowDidResizeNotification", "NSWindowWillMiniaturizeNotification", "NSWindowDidDeminiaturizeNotification", "NSWindowDidEnterFullScreenNotification", "NSWindowDidExitFullScreenNotification", "NSViewDidChangeBackingProperties"}) CHECK(W02_015_CoreDisruption(event));
		CHECK_FALSE(W02_015_CoreDisruption("NSWindowDidBecomeKeyNotification"));
	}
	SECTION("atomically writes success and rejects an invalid target") {
		const auto path = std::filesystem::temp_directory_path() / "w02-015-b4c-atomic-write-test";
		std::error_code error; std::filesystem::remove_all(path, error); REQUIRE(W02_015_AtomicWrite(path, "ok"));
		std::ifstream input(path, std::ios::binary); std::string text; input >> text; CHECK(text == "ok");
		CHECK_FALSE(W02_015_AtomicWrite(path / "child", "no")); std::filesystem::remove(path, error);
	}
}
