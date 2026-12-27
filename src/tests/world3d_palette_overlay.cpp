/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_palette_overlay.cpp Tests for the paletted GUI to RGBA overlay conversion (W05-005). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/gui_overlay_palette.h"

#include <algorithm>
#include <array>
#include <vector>

#include "world3d_palette_fixture.h"

#include "../safeguards.h"

using World3D::ApplyOverlayPaletteDirty;
using World3D::LoadOverlayPalette;
using World3D::Backend::ConvertPalettedToOverlay;
using World3D::Backend::ErrorCategory;
using World3D::Backend::OverlayBuffer;
using World3D::Backend::OverlayColour;
using World3D::Backend::OverlayPalette;
using World3D::Backend::OverlayPixel;
using World3D::Backend::OverlayRect;
using World3D::Backend::PalettedSource;
using World3D::Backend::SurfaceExtent;

namespace {

/** A 16x16 image holding every palette index exactly once. */
struct IndexAtlas {
	static constexpr uint32_t SIDE = 16;
	std::array<uint8_t, SIDE * SIDE> pixels{};

	IndexAtlas()
	{
		for (size_t index = 0; index < this->pixels.size(); ++index) this->pixels[index] = static_cast<uint8_t>(index);
	}

	PalettedSource Source() const { return PalettedSource{this->pixels.data(), SIDE, SIDE, SIDE}; }
	static SurfaceExtent Extent() { return SurfaceExtent{SIDE, SIDE, SIDE, SIDE}; }
};

}

TEST_CASE("W05-005 every palette entry converts to its own opaque RGBA")
{
	OverlayPalette palette;
	LoadOverlayPalette(_palette, palette);

	const IndexAtlas atlas;
	OverlayBuffer buffer;
	REQUIRE(buffer.Resize(IndexAtlas::Extent()));

	const auto conversion = ConvertPalettedToOverlay(atlas.Source(), palette, {}, buffer);
	REQUIRE(conversion);
	CHECK(conversion.Value().drawn == IndexAtlas::SIDE * IndexAtlas::SIDE);
	CHECK(conversion.Value().suppressed == 0);

	for (uint32_t index = 0; index < 256; ++index) {
		const uint32_t x = index % IndexAtlas::SIDE;
		const uint32_t y = index / IndexAtlas::SIDE;
		const std::span<const uint8_t> pixel = OverlayPixel(buffer, x, y);
		REQUIRE(pixel.size() == 4);
		const Colour expected = _palette.palette[index];
		INFO("palette index " << index);
		CHECK(pixel[0] == expected.r);
		CHECK(pixel[1] == expected.g);
		CHECK(pixel[2] == expected.b);
		CHECK(pixel[3] == 0xFF);
	}
}

TEST_CASE("W05-005 index 0 is drawn, not treated as a sprite's transparency")
{
	OverlayPalette palette;
	LoadOverlayPalette(_palette, palette);

	/* The palette declares entry 0 transparent for sprites; on the screen it is
	 * a colour like any other and must stay opaque. */
	CHECK(_palette.palette[0].a == 0);

	const std::array<uint8_t, 4> zeros{};
	OverlayBuffer buffer;
	REQUIRE(buffer.Resize(SurfaceExtent{2, 2, 2, 2}));
	const PalettedSource source{zeros.data(), 2, 2, 2};
	REQUIRE(ConvertPalettedToOverlay(source, palette, {}, buffer));

	for (uint32_t y = 0; y < 2; ++y) {
		for (uint32_t x = 0; x < 2; ++x) {
			const std::span<const uint8_t> pixel = OverlayPixel(buffer, x, y);
			REQUIRE(pixel.size() == 4);
			CHECK(pixel[3] == 0xFF);
			CHECK(pixel[0] == _palette.palette[0].r);
		}
	}
}

TEST_CASE("W05-005 suppressed rectangles become transparent black")
{
	OverlayPalette palette;
	LoadOverlayPalette(_palette, palette);

	constexpr uint32_t WIDTH = 32;
	constexpr uint32_t HEIGHT = 24;
	constexpr uint8_t GUI_INDEX = 15; ///< A bright grey the GUI really uses.
	std::vector<uint8_t> indices(static_cast<size_t>(WIDTH) * HEIGHT, GUI_INDEX);

	OverlayBuffer buffer;
	REQUIRE(buffer.Resize(SurfaceExtent{WIDTH, HEIGHT, WIDTH, HEIGHT}));
	const PalettedSource source{indices.data(), WIDTH, HEIGHT, WIDTH};

	SECTION("one rectangle inside the overlay")
	{
		const std::array<OverlayRect, 1> suppressed{OverlayRect{4, 6, 10, 8}};
		const auto conversion = ConvertPalettedToOverlay(source, palette, suppressed, buffer);
		REQUIRE(conversion);
		CHECK(conversion.Value().suppressed == 10 * 8);
		CHECK(conversion.Value().Total() == WIDTH * HEIGHT);

		for (uint32_t y = 0; y < HEIGHT; ++y) {
			for (uint32_t x = 0; x < WIDTH; ++x) {
				const std::span<const uint8_t> pixel = OverlayPixel(buffer, x, y);
				REQUIRE(pixel.size() == 4);
				const bool inside = suppressed[0].Contains(static_cast<int32_t>(x), static_cast<int32_t>(y));
				INFO("pixel " << x << "," << y);
				if (inside) {
					CHECK(pixel[0] == 0);
					CHECK(pixel[1] == 0);
					CHECK(pixel[2] == 0);
					CHECK(pixel[3] == 0);
				} else {
					CHECK(pixel[0] == _palette.palette[GUI_INDEX].r);
					CHECK(pixel[3] == 0xFF);
				}
			}
		}
	}

	SECTION("a rectangle reaching past the overlay is clipped, not refused")
	{
		const std::array<OverlayRect, 1> suppressed{OverlayRect{-4, -4, 8, 8}};
		const auto conversion = ConvertPalettedToOverlay(source, palette, suppressed, buffer);
		REQUIRE(conversion);
		CHECK(conversion.Value().suppressed == 4 * 4);
		CHECK(OverlayPixel(buffer, 0, 0)[3] == 0);
		CHECK(OverlayPixel(buffer, 4, 4)[3] == 0xFF);
	}

	SECTION("overlapping rectangles count each pixel once")
	{
		const std::array<OverlayRect, 2> suppressed{OverlayRect{0, 0, 10, 10}, OverlayRect{5, 5, 10, 10}};
		const auto conversion = ConvertPalettedToOverlay(source, palette, suppressed, buffer);
		REQUIRE(conversion);
		CHECK(conversion.Value().suppressed == 10 * 10 + 10 * 10 - 5 * 5);
		CHECK(conversion.Value().Total() == WIDTH * HEIGHT);
	}

	SECTION("an empty rectangle suppresses nothing")
	{
		const std::array<OverlayRect, 2> suppressed{OverlayRect{4, 4, 0, 9}, OverlayRect{4, 4, 9, 0}};
		const auto conversion = ConvertPalettedToOverlay(source, palette, suppressed, buffer);
		REQUIRE(conversion);
		CHECK(conversion.Value().suppressed == 0);
	}
}

TEST_CASE("W05-005 a source with a wider pitch is read row by row")
{
	OverlayPalette palette;
	LoadOverlayPalette(_palette, palette);

	constexpr uint32_t WIDTH = 5;
	constexpr uint32_t HEIGHT = 3;
	constexpr size_t PITCH = 9;
	std::vector<uint8_t> indices(PITCH * HEIGHT, 0xEE); ///< Padding the conversion must not read.
	for (uint32_t y = 0; y < HEIGHT; ++y) {
		for (uint32_t x = 0; x < WIDTH; ++x) indices[y * PITCH + x] = static_cast<uint8_t>(y * WIDTH + x);
	}

	OverlayBuffer buffer;
	REQUIRE(buffer.Resize(SurfaceExtent{WIDTH, HEIGHT, WIDTH, HEIGHT}));
	REQUIRE(ConvertPalettedToOverlay(PalettedSource{indices.data(), WIDTH, HEIGHT, PITCH}, palette, {}, buffer));

	for (uint32_t y = 0; y < HEIGHT; ++y) {
		for (uint32_t x = 0; x < WIDTH; ++x) {
			const Colour expected = _palette.palette[y * WIDTH + x];
			const std::span<const uint8_t> pixel = OverlayPixel(buffer, x, y);
			INFO("pixel " << x << "," << y);
			CHECK(pixel[0] == expected.r);
			CHECK(pixel[1] == expected.g);
			CHECK(pixel[2] == expected.b);
		}
	}
}

TEST_CASE("W05-005 palette animation reaches the overlay and touches nothing else")
{
	const IndexAtlas atlas;
	OverlayPalette palette;
	LoadOverlayPalette(_palette, palette);

	OverlayBuffer buffer;
	REQUIRE(buffer.Resize(IndexAtlas::Extent()));

	std::vector<std::vector<uint8_t>> frames;
	std::vector<uint64_t> revisions;

	/* Eight ticks of the game's own counter, which advances by 8. */
	for (int step = 0; step < 8; ++step) {
		const Palette animated = World3DTestPalette::AnimatedPalette(8 * (step + 1));
		REQUIRE(ApplyOverlayPaletteDirty(animated, palette));
		revisions.push_back(palette.Revision());
		REQUIRE(ConvertPalettedToOverlay(atlas.Source(), palette, {}, buffer));

		for (uint32_t index = 0; index < 256; ++index) {
			const std::span<const uint8_t> pixel = OverlayPixel(buffer, index % IndexAtlas::SIDE, index / IndexAtlas::SIDE);
			const Colour expected = animated.palette[index];
			INFO("step " << step << " index " << index);
			CHECK(pixel[0] == expected.r);
			CHECK(pixel[1] == expected.g);
			CHECK(pixel[2] == expected.b);
			CHECK(pixel[3] == 0xFF);
		}

		const std::span<const uint8_t> pixels = buffer.Pixels();
		frames.emplace_back(pixels.begin(), pixels.end());
	}

	/* Outside the animated range every frame is byte-identical. */
	bool animation_moved = false;
	for (size_t step = 1; step < frames.size(); ++step) {
		size_t differing_static = 0;
		size_t differing_animated = 0;
		for (uint32_t index = 0; index < 256; ++index) {
			const size_t at = (index / IndexAtlas::SIDE) * buffer.Pitch() + (index % IndexAtlas::SIDE) * 4;
			const bool same = std::equal(frames[step].begin() + at, frames[step].begin() + at + 4, frames[0].begin() + at);
			if (same) continue;
			if (OverlayPalette::IsAnimated(static_cast<uint8_t>(index))) {
				++differing_animated;
			} else {
				++differing_static;
			}
		}
		INFO("step " << step);
		CHECK(differing_static == 0);
		CHECK(differing_animated <= PALETTE_ANIM_SIZE);
		if (differing_animated > 0) animation_moved = true;
	}

	/* The animation really moved somewhere in the run, so the comparison above
	 * proves something. It does not move every tick: the cycle tables are
	 * sampled from a counter that advances by 8, and dark water takes until 48
	 * to reach its next entry. */
	CHECK(animation_moved);
	for (size_t step = 1; step < revisions.size(); ++step) CHECK(revisions[step] >= revisions[step - 1]);

	/* Applying the same tick twice is not a change. */
	const Palette repeated = World3DTestPalette::AnimatedPalette(8 * 8);
	const uint64_t before = palette.Revision();
	REQUIRE(ApplyOverlayPaletteDirty(repeated, palette));
	CHECK(palette.Revision() == before);
}

TEST_CASE("W05-005 the conversion refuses what it cannot convert")
{
	OverlayPalette palette;
	LoadOverlayPalette(_palette, palette);
	const IndexAtlas atlas;

	OverlayBuffer buffer;

	SECTION("an overlay without storage")
	{
		const auto conversion = ConvertPalettedToOverlay(atlas.Source(), palette, {}, buffer);
		REQUIRE_FALSE(conversion);
		CHECK(conversion.GetError().Category() == ErrorCategory::Internal);
	}

	REQUIRE(buffer.Resize(IndexAtlas::Extent()));

	SECTION("a source of a different size")
	{
		std::vector<uint8_t> indices(8 * 8, 1);
		const auto conversion = ConvertPalettedToOverlay(PalettedSource{indices.data(), 8, 8, 8}, palette, {}, buffer);
		REQUIRE_FALSE(conversion);
		CHECK(conversion.GetError().Category() == ErrorCategory::InvalidData);
	}

	SECTION("a source without pixels")
	{
		const auto conversion = ConvertPalettedToOverlay(PalettedSource{nullptr, 16, 16, 16}, palette, {}, buffer);
		REQUIRE_FALSE(conversion);
		CHECK(conversion.GetError().Category() == ErrorCategory::InvalidData);
	}

	SECTION("a pitch narrower than the row")
	{
		std::vector<uint8_t> indices(16 * 16, 1);
		const auto conversion = ConvertPalettedToOverlay(PalettedSource{indices.data(), 16, 16, 8}, palette, {}, buffer);
		REQUIRE_FALSE(conversion);
		CHECK(conversion.GetError().Category() == ErrorCategory::InvalidData);
	}
}

TEST_CASE("W05-005 a dirty range outside the palette is refused")
{
	OverlayPalette palette;
	Palette source = _palette;
	source.first_dirty = 250;
	source.count_dirty = 20;
	const World3D::Backend::Status status = ApplyOverlayPaletteDirty(source, palette);
	REQUIRE_FALSE(status);
	CHECK(status.GetError().Category() == ErrorCategory::InvalidData);
	CHECK(palette.Revision() == 0);
}
