/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_composite_metrics.cpp Tests for GUI composite metrics (W05-018). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/composite_metrics.h"
#include "../world3d/backend/palette_animation.h"
#include "../world3d/gui_overlay_palette.h"

#include "world3d_palette_fixture.h"

#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::ApplyOverlayPaletteDirty;
using World3D::LoadOverlayPalette;
using World3D::Backend::AnimatedRegionMap;
using World3D::Backend::COMPOSITE_SAMPLE_RING;
using World3D::Backend::CompositeMetrics;
using World3D::Backend::CompositeSample;
using World3D::Backend::OverlayPalette;
using World3D::Backend::OverlayRect;
using World3D::Backend::OverlayUploader;
using World3D::Backend::PaletteAnimationController;
using World3D::Backend::PalettedSource;
using World3D::Backend::ScanAnimatedIndices;
using World3D::Backend::UploadPlan;

namespace {

constexpr uint32_t WIDTH = 128;
constexpr uint32_t HEIGHT = 96;
constexpr uint8_t STATIC_INDEX = 15;
constexpr uint8_t WATER_INDEX = PALETTE_ANIM_START + 20;

OverlayUploader ReadyUploader()
{
	OverlayUploader uploader;
	REQUIRE(uploader.Resize(WIDTH, HEIGHT));
	REQUIRE(uploader.PlanFrame().full);
	return uploader;
}

}

TEST_CASE("W05-018 the ring keeps the last 240 frames and the totals keep everything")
{
	CompositeMetrics metrics;
	CHECK(metrics.Held() == 0);
	CHECK(metrics.Newest().IsQuiet());

	for (uint32_t frame = 0; frame < 1000; ++frame) {
		metrics.Record(CompositeSample{1, frame, frame * 2, frame * 3});
	}

	CHECK(metrics.Held() == COMPOSITE_SAMPLE_RING);
	CHECK(metrics.Frames() == 1000);

	/* The ring holds frames 760 to 999, oldest first. */
	for (size_t index = 0; index < COMPOSITE_SAMPLE_RING; ++index) {
		INFO("ring slot " << index);
		REQUIRE(metrics.Sample(index).bytes == 1000 - COMPOSITE_SAMPLE_RING + index);
	}
	CHECK(metrics.Newest().bytes == 999);
	CHECK(metrics.RingPeakBytes() == 999);

	/* The totals are over every frame, not only the ring. */
	CHECK(metrics.TotalRegions() == 1000);
	CHECK(metrics.TotalBytes() == 999ull * 1000 / 2);
	CHECK(metrics.TotalUploadNanoseconds() == 999ull * 1000);
	CHECK(metrics.RingBytes() < metrics.TotalBytes());
}

TEST_CASE("W05-018 a static GUI reports no activity at all")
{
	OverlayUploader uploader = ReadyUploader();
	CompositeMetrics metrics;

	for (int frame = 0; frame < 300; ++frame) {
		const UploadPlan plan = uploader.PlanFrame();
		metrics.RecordPlan(plan, 0, 0);
	}

	CHECK(metrics.Frames() == 300);
	CHECK(metrics.BusyFrames() == 0);
	CHECK(metrics.TotalBytes() == 0);
	CHECK(metrics.TotalRegions() == 0);
	CHECK(metrics.RingIsQuiet());
	CHECK(metrics.RingPeakBytes() == 0);
}

TEST_CASE("W05-018 an animated GUI reports activity on exactly the ticks that moved")
{
	/* Real numbers: the same water fixture, uploader and animation controller
	 * the rest of the wave uses, rather than samples invented for the test. */
	std::vector<uint8_t> indices(static_cast<size_t>(WIDTH) * HEIGHT, STATIC_INDEX);
	const OverlayRect water{40, 24, 40, 20};
	for (int32_t y = water.top; y < water.top + water.height; ++y) {
		for (int32_t x = water.left; x < water.left + water.width; ++x) indices[static_cast<size_t>(y) * WIDTH + x] = WATER_INDEX;
	}

	AnimatedRegionMap map;
	REQUIRE(ScanAnimatedIndices(PalettedSource{indices.data(), WIDTH, HEIGHT, WIDTH}, {}, map));

	OverlayPalette palette;
	LoadOverlayPalette(_palette, palette);
	OverlayUploader uploader = ReadyUploader();
	PaletteAnimationController controller;
	controller.Accept(palette);
	CompositeMetrics metrics;

	for (int step = 1; step <= 64; ++step) {
		REQUIRE(ApplyOverlayPaletteDirty(World3DTestPalette::AnimatedPalette(8 * step), palette));
		controller.Frame(palette, map, uploader);
		metrics.RecordPlan(uploader.PlanFrame(), 1000, 2000);
	}

	CHECK(metrics.Frames() == 64);
	CHECK(metrics.BusyFrames() == controller.AnimatingFrames());
	CHECK(metrics.BusyFrames() > 0);
	CHECK(metrics.BusyFrames() < 64); ///< Not every tick moves a colour.
	CHECK_FALSE(metrics.RingIsQuiet());

	/* Every busy frame uploaded the water's cells and nothing more. */
	constexpr uint64_t WATER_BYTES = 4ull * AnimatedRegionMap::CELL * AnimatedRegionMap::CELL * 4;
	CHECK(metrics.RingPeakBytes() == WATER_BYTES);
	CHECK(metrics.TotalBytes() == metrics.BusyFrames() * WATER_BYTES);

	/* And the time recorded follows the frames that did something. */
	CHECK(metrics.TotalUploadNanoseconds() == 64ull * 1000);
	CHECK(metrics.TotalCompositeNanoseconds() == 64ull * 2000);
}

TEST_CASE("W05-018 a window drag is visible in the ring and then gone from it")
{
	OverlayUploader uploader = ReadyUploader();
	CompositeMetrics metrics;

	for (int frame = 0; frame < 30; ++frame) {
		uploader.MarkDirty(OverlayRect{frame * 2, 10, 40, 30});
		metrics.RecordPlan(uploader.PlanFrame(), 500, 700);
	}
	CHECK(metrics.BusyFrames() == 30);
	CHECK(metrics.RingPeakBytes() == 40ull * 30 * 4);

	/* Quiet for longer than the ring holds, and the drag is out of it. */
	for (size_t frame = 0; frame < COMPOSITE_SAMPLE_RING; ++frame) {
		metrics.RecordPlan(uploader.PlanFrame(), 0, 0);
	}
	CHECK(metrics.RingIsQuiet());
	CHECK(metrics.RingBytes() == 0);

	/* But the session's total remembers it. */
	CHECK(metrics.TotalBytes() == 30ull * 40 * 30 * 4);
	CHECK(metrics.BusyFrames() == 30);
	CHECK(metrics.Describe().find("30 busy") != std::string::npos);
}

TEST_CASE("W05-018 a reset forgets everything")
{
	CompositeMetrics metrics;
	for (int frame = 0; frame < 50; ++frame) metrics.Record(CompositeSample{2, 100, 10, 20});
	REQUIRE(metrics.TotalBytes() == 5000);

	metrics.Reset();
	CHECK(metrics.Frames() == 0);
	CHECK(metrics.Held() == 0);
	CHECK(metrics.TotalBytes() == 0);
	CHECK(metrics.TotalRegions() == 0);
	CHECK(metrics.RingIsQuiet());
	CHECK(metrics.Newest().IsQuiet());
}
