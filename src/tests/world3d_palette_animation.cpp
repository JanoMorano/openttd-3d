/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_palette_animation.cpp Tests for palette animation under World3D (W05-008). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/palette_animation.h"
#include "../world3d/gui_overlay_palette.h"

#include "world3d_palette_fixture.h"

#include <algorithm>
#include <array>
#include <string>
#include <vector>


#include "../safeguards.h"

using World3D::ApplyOverlayPaletteDirty;
using World3D::LoadOverlayPalette;
using World3D::Backend::AnimatedRegionMap;
using World3D::Backend::ConvertPalettedToOverlay;
using World3D::Backend::ErrorCategory;
using World3D::Backend::OverlayBuffer;
using World3D::Backend::OverlayPalette;
using World3D::Backend::OverlayPixel;
using World3D::Backend::OverlayRect;
using World3D::Backend::OverlayUploader;
using World3D::Backend::PaletteAnimationController;
using World3D::Backend::PalettedSource;
using World3D::Backend::ScanAnimatedIndices;
using World3D::Backend::SurfaceExtent;
using World3D::Backend::UploadPlan;

namespace {

constexpr uint32_t WIDTH = 128;
constexpr uint32_t HEIGHT = 96;
constexpr uint8_t STATIC_INDEX = 15; ///< A plain GUI grey.
constexpr uint8_t WATER_INDEX = PALETTE_ANIM_START + 20; ///< Inside the dark-water part of the animated block.

/** A GUI screen with one patch of animated water in it. */
struct WaterFixture {
	std::vector<uint8_t> indices;
	OverlayRect water{40, 24, 40, 20};

	WaterFixture() : indices(static_cast<size_t>(WIDTH) * HEIGHT, STATIC_INDEX)
	{
		for (int32_t y = this->water.top; y < this->water.top + this->water.height; ++y) {
			for (int32_t x = this->water.left; x < this->water.left + this->water.width; ++x) {
				this->indices[static_cast<size_t>(y) * WIDTH + x] = WATER_INDEX;
			}
		}
	}

	PalettedSource Source() const { return PalettedSource{this->indices.data(), WIDTH, HEIGHT, WIDTH}; }
};

/** An uploader sized to the fixture, with its opening full upload consumed. */
OverlayUploader ReadyUploader()
{
	OverlayUploader uploader;
	REQUIRE(uploader.Resize(WIDTH, HEIGHT));
	REQUIRE(uploader.PlanFrame().full);
	return uploader;
}

}

TEST_CASE("W05-008 the map finds the animated pixels and nothing else")
{
	const WaterFixture fixture;
	AnimatedRegionMap map;
	REQUIRE(ScanAnimatedIndices(fixture.Source(), {}, map));

	CHECK_FALSE(map.IsEmpty());
	const std::vector<OverlayRect> regions = map.Regions();
	REQUIRE_FALSE(regions.empty());

	/* Every region overlaps the water, and together they cover all of it. */
	std::vector<uint8_t> covered(static_cast<size_t>(WIDTH) * HEIGHT, 0);
	for (const OverlayRect &region : regions) {
		bool touches_water = false;
		for (int32_t y = region.top; y < region.top + region.height; ++y) {
			for (int32_t x = region.left; x < region.left + region.width; ++x) {
				covered[static_cast<size_t>(y) * WIDTH + x] = 1;
				if (fixture.water.Contains(x, y)) touches_water = true;
			}
		}
		CHECK(touches_water);
	}
	for (int32_t y = fixture.water.top; y < fixture.water.top + fixture.water.height; ++y) {
		for (int32_t x = fixture.water.left; x < fixture.water.left + fixture.water.width; ++x) {
			REQUIRE(covered[static_cast<size_t>(y) * WIDTH + x] == 1);
		}
	}

	/* A GUI with no animated index has no animated cells at all. */
	std::vector<uint8_t> plain(static_cast<size_t>(WIDTH) * HEIGHT, STATIC_INDEX);
	AnimatedRegionMap none;
	REQUIRE(ScanAnimatedIndices(PalettedSource{plain.data(), WIDTH, HEIGHT, WIDTH}, {}, none));
	CHECK(none.IsEmpty());
	CHECK(none.Regions().empty());
}

TEST_CASE("W05-008 animated pixels hidden by the viewport do not animate")
{
	const WaterFixture fixture;
	const std::array<OverlayRect, 1> suppressed{OverlayRect{0, 0, static_cast<int32_t>(WIDTH), static_cast<int32_t>(HEIGHT)}};

	AnimatedRegionMap map;
	REQUIRE(ScanAnimatedIndices(fixture.Source(), suppressed, map));
	CHECK(map.IsEmpty());
}

TEST_CASE("W05-008 a palette tick invalidates the water and nothing else")
{
	const WaterFixture fixture;
	AnimatedRegionMap map;
	REQUIRE(ScanAnimatedIndices(fixture.Source(), {}, map));

	OverlayPalette palette;
	LoadOverlayPalette(_palette, palette);
	OverlayUploader uploader = ReadyUploader();
	PaletteAnimationController controller;
	controller.Accept(palette);

	/* A frame in which only the world moved changes nothing on the overlay. */
	CHECK(controller.Frame(palette, map, uploader) == 0);
	CHECK(uploader.PlanFrame().IsEmpty());

	/* A tick of animation that really moves a colour invalidates the water. */
	int counter = 8;
	while (counter <= 4096 && World3DTestPalette::AnimatedPalette(counter).palette[WATER_INDEX] == _palette.palette[WATER_INDEX]) counter += 8;
	REQUIRE(counter <= 4096);
	REQUIRE(ApplyOverlayPaletteDirty(World3DTestPalette::AnimatedPalette(counter), palette));
	CHECK(controller.Frame(palette, map, uploader) > 0);

	const UploadPlan plan = uploader.PlanFrame();
	REQUIRE_FALSE(plan.IsEmpty());
	CHECK_FALSE(plan.full);

	/* Everything the plan uploads touches the water; the toolbars do not move. */
	for (const OverlayRect &region : plan.regions) {
		bool touches_water = false;
		for (int32_t y = region.top; y < region.top + region.height && !touches_water; ++y) {
			for (int32_t x = region.left; x < region.left + region.width; ++x) {
				if (fixture.water.Contains(x, y)) {
					touches_water = true;
					break;
				}
			}
		}
		CHECK(touches_water);
	}
	/* The payload is the cells the water touches — two columns by two rows,
	 * merged into one 64x64 upload — not the screen. */
	constexpr uint64_t CELL_BYTES = static_cast<uint64_t>(AnimatedRegionMap::CELL) * AnimatedRegionMap::CELL * 4;
	CHECK(plan.bytes == 4 * CELL_BYTES);
	CHECK(plan.bytes < static_cast<uint64_t>(WIDTH) * HEIGHT * 4 / 2);

	/* And the frame after it is quiet again until the palette moves again. */
	CHECK(controller.Frame(palette, map, uploader) == 0);
	CHECK(uploader.PlanFrame().IsEmpty());
}

TEST_CASE("W05-008 the cadence is the game's own, not a timer of ours")
{
	const WaterFixture fixture;
	AnimatedRegionMap map;
	REQUIRE(ScanAnimatedIndices(fixture.Source(), {}, map));

	OverlayPalette palette;
	LoadOverlayPalette(_palette, palette);
	OverlayUploader uploader = ReadyUploader();
	PaletteAnimationController controller;
	controller.Accept(palette);

	/* Walk the game's counter and count the ticks on which the classic path
	 * would have marked its palette dirty — the animated block differing from
	 * the one before it. The controller must invalidate on exactly those. */
	/* The baseline is what the palette actually holds now — the DOS table as
	 * loaded — not the first tick of the animation, because that is the state
	 * the controller was handed. */
	std::array<Colour, PALETTE_ANIM_SIZE> previous{};
	std::copy_n(&_palette.palette[PALETTE_ANIM_START], PALETTE_ANIM_SIZE, previous.begin());
	size_t classic_changes = 0;
	for (int step = 1; step <= 64; ++step) {
		const int counter = 8 * step;
		const std::array<Colour, PALETTE_ANIM_SIZE> block = World3DTestPalette::AnimatedBlock(counter);
		const bool classic_dirty = !std::equal(block.begin(), block.end(), previous.begin());
		previous = block;
		if (classic_dirty) ++classic_changes;

		REQUIRE(ApplyOverlayPaletteDirty(World3DTestPalette::AnimatedPalette(counter), palette));
		const uint64_t regions = controller.Frame(palette, map, uploader);
		const UploadPlan plan = uploader.PlanFrame();
		INFO("counter " << counter);
		CHECK((regions > 0) == classic_dirty);
		CHECK(plan.IsEmpty() == !classic_dirty);
	}

	CHECK(classic_changes > 0);
	CHECK(controller.Frames() == 64);
	CHECK(controller.PaletteChanges() == classic_changes);
	CHECK(controller.AnimatingFrames() == classic_changes);
	CHECK(controller.Describe().find("64 frames") != std::string::npos);
}

TEST_CASE("W05-008 the re-converted water shows the palette's new colours")
{
	const WaterFixture fixture;
	OverlayPalette palette;
	LoadOverlayPalette(_palette, palette);

	OverlayBuffer overlay;
	REQUIRE(overlay.Resize(SurfaceExtent{WIDTH, HEIGHT, WIDTH, HEIGHT}));
	REQUIRE(ConvertPalettedToOverlay(fixture.Source(), palette, {}, overlay));

	const std::span<const uint8_t> first = OverlayPixel(overlay, fixture.water.left, fixture.water.top);
	const std::array<uint8_t, 4> before{first[0], first[1], first[2], first[3]};
	const std::span<const uint8_t> static_first = OverlayPixel(overlay, 0, 0);
	const std::array<uint8_t, 4> static_before{static_first[0], static_first[1], static_first[2], static_first[3]};

	int counter = 8;
	while (counter <= 4096 && World3DTestPalette::AnimatedPalette(counter).palette[WATER_INDEX] == _palette.palette[WATER_INDEX]) counter += 8;
	REQUIRE(counter <= 4096);
	const Palette moved = World3DTestPalette::AnimatedPalette(counter);
	REQUIRE(ApplyOverlayPaletteDirty(moved, palette));
	REQUIRE(ConvertPalettedToOverlay(fixture.Source(), palette, {}, overlay));

	const std::span<const uint8_t> after = OverlayPixel(overlay, fixture.water.left, fixture.water.top);
	CHECK(after[0] == moved.palette[WATER_INDEX].r);
	CHECK(after[1] == moved.palette[WATER_INDEX].g);
	CHECK(after[2] == moved.palette[WATER_INDEX].b);
	CHECK(after[3] == 0xFF);
	CHECK_FALSE(std::equal(after.begin(), after.end(), before.begin()));

	/* The GUI around it did not move one byte. */
	const std::span<const uint8_t> static_after = OverlayPixel(overlay, 0, 0);
	CHECK(std::equal(static_after.begin(), static_after.end(), static_before.begin()));
}

TEST_CASE("W05-008 a company-colour redraw travels the ordinary dirty path")
{
	/* Company colours are a recolour applied when a sprite is drawn, not a
	 * palette animation: the indices on the screen change, the palette does
	 * not. The controller must stay out of it and the window's own bounds must
	 * do the work. */
	WaterFixture fixture;
	AnimatedRegionMap map;
	REQUIRE(ScanAnimatedIndices(fixture.Source(), {}, map));

	OverlayPalette palette;
	LoadOverlayPalette(_palette, palette);
	OverlayUploader uploader = ReadyUploader();
	PaletteAnimationController controller;
	controller.Accept(palette);

	const OverlayRect window{4, 4, 32, 16};
	for (int32_t y = window.top; y < window.top + window.height; ++y) {
		for (int32_t x = window.left; x < window.left + window.width; ++x) {
			fixture.indices[static_cast<size_t>(y) * WIDTH + x] = 198; ///< A company colour, not animated.
		}
	}
	uploader.MarkDirty(window);

	CHECK(controller.Frame(palette, map, uploader) == 0);
	CHECK(controller.PaletteChanges() == 0);

	const UploadPlan plan = uploader.PlanFrame();
	REQUIRE(plan.regions.size() == 1);
	CHECK(plan.regions[0].left == window.left);
	CHECK(plan.regions[0].width == window.width);
	CHECK(plan.regions[0].height == window.height);
}

TEST_CASE("W05-008 the map refuses a source it cannot scan")
{
	AnimatedRegionMap map;

	SECTION("a source without pixels")
	{
		const World3D::Backend::Status status = ScanAnimatedIndices(PalettedSource{nullptr, WIDTH, HEIGHT, WIDTH}, {}, map);
		REQUIRE_FALSE(status);
		CHECK(status.GetError().Category() == ErrorCategory::InvalidData);
	}

	SECTION("a map sized to nothing")
	{
		const World3D::Backend::Status status = map.Resize(0, 32);
		REQUIRE_FALSE(status);
		CHECK(status.GetError().Category() == ErrorCategory::InvalidData);
	}
}
