/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_viewport_hole.cpp Tests for the hole under secondary windows (W05-009). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/overlay_buffer.h"
#include "../world3d/backend/viewport_hole.h"

#include <array>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::AreDisjointRects;
using World3D::Backend::ComputeViewportHole;
using World3D::Backend::ConvertPalettedToOverlay;
using World3D::Backend::OverlayBuffer;
using World3D::Backend::OverlayColour;
using World3D::Backend::OverlayPalette;
using World3D::Backend::OverlayPixel;
using World3D::Backend::OverlayRect;
using World3D::Backend::OverlayWindow;
using World3D::Backend::PalettedSource;
using World3D::Backend::SubtractRect;
using World3D::Backend::SurfaceExtent;
using World3D::Backend::TotalArea;

namespace {

constexpr uint32_t WIDTH = 128;
constexpr uint32_t HEIGHT = 96;
constexpr int32_t MAIN_Z = 0;

constexpr OverlayRect MAIN_VIEWPORT{0, 16, 128, 80};

/** A bitmap of what a set of rectangles covers, for a pixel-exact comparison. */
std::vector<uint8_t> Mask(std::span<const OverlayRect> rects)
{
	std::vector<uint8_t> mask(static_cast<size_t>(WIDTH) * HEIGHT, 0);
	for (const OverlayRect &rect : rects) {
		for (int32_t y = std::max<int32_t>(rect.top, 0); y < std::min<int32_t>(rect.top + rect.height, HEIGHT); ++y) {
			for (int32_t x = std::max<int32_t>(rect.left, 0); x < std::min<int32_t>(rect.left + rect.width, WIDTH); ++x) {
				mask[static_cast<size_t>(y) * WIDTH + x] = 1;
			}
		}
	}
	return mask;
}

/** What the hole should be: the viewport minus every opaque window above it. */
std::vector<uint8_t> ExpectedMask(std::span<const OverlayWindow> windows)
{
	std::vector<uint8_t> mask = Mask(std::array<OverlayRect, 1>{MAIN_VIEWPORT});
	for (const OverlayWindow &window : windows) {
		if (!window.opaque || window.z <= MAIN_Z) continue;
		for (int32_t y = std::max<int32_t>(window.bounds.top, 0); y < std::min<int32_t>(window.bounds.top + window.bounds.height, HEIGHT); ++y) {
			for (int32_t x = std::max<int32_t>(window.bounds.left, 0); x < std::min<int32_t>(window.bounds.left + window.bounds.width, WIDTH); ++x) {
				mask[static_cast<size_t>(y) * WIDTH + x] = 0;
			}
		}
	}
	return mask;
}

struct Lcg {
	uint64_t state;
	uint32_t Next(uint32_t bound)
	{
		this->state = this->state * 6364136223846793005ull + 1442695040888963407ull;
		return static_cast<uint32_t>((this->state >> 33) % bound);
	}
};

}

TEST_CASE("W05-009 an uncovered viewport is one whole hole")
{
	const std::vector<OverlayRect> hole = ComputeViewportHole(MAIN_VIEWPORT, {}, MAIN_Z);
	REQUIRE(hole.size() == 1);
	CHECK(hole[0].left == MAIN_VIEWPORT.left);
	CHECK(hole[0].top == MAIN_VIEWPORT.top);
	CHECK(hole[0].width == MAIN_VIEWPORT.width);
	CHECK(hole[0].height == MAIN_VIEWPORT.height);
}

TEST_CASE("W05-009 a secondary viewport keeps its own classic pixels")
{
	/* An extra viewport window sitting over the middle of the main one. */
	const std::array<OverlayWindow, 1> windows{OverlayWindow{OverlayRect{32, 32, 48, 32}, 1, true}};
	const std::vector<OverlayRect> hole = ComputeViewportHole(MAIN_VIEWPORT, windows, MAIN_Z);

	REQUIRE_FALSE(hole.empty());
	CHECK(AreDisjointRects(hole));
	CHECK(Mask(hole) == ExpectedMask(windows));

	/* The 3D around it is not cleared: everything of the viewport that the
	 * window does not cover is still a hole. */
	CHECK(TotalArea(hole) == static_cast<uint64_t>(MAIN_VIEWPORT.width) * MAIN_VIEWPORT.height - 48ull * 32);

	/* And no piece of the hole reaches into the window. */
	for (const OverlayRect &piece : hole) {
		for (int32_t y = piece.top; y < piece.top + piece.height; ++y) {
			for (int32_t x = piece.left; x < piece.left + piece.width; ++x) {
				REQUIRE_FALSE(windows[0].bounds.Contains(x, y));
			}
		}
	}
}

TEST_CASE("W05-009 a window covering the viewport leaves no hole at all")
{
	const std::array<OverlayWindow, 1> windows{OverlayWindow{OverlayRect{-10, 0, 200, 200}, 5, true}};
	CHECK(ComputeViewportHole(MAIN_VIEWPORT, windows, MAIN_Z).empty());
}

TEST_CASE("W05-009 the z-order decides, and it is OpenTTD's own")
{
	const OverlayRect bounds{32, 32, 48, 32};

	SECTION("a window in front takes its bite")
	{
		const std::array<OverlayWindow, 1> windows{OverlayWindow{bounds, 1, true}};
		CHECK(TotalArea(ComputeViewportHole(MAIN_VIEWPORT, windows, MAIN_Z)) < static_cast<uint64_t>(MAIN_VIEWPORT.width) * MAIN_VIEWPORT.height);
	}

	SECTION("a window behind the viewport cannot hide it")
	{
		const std::array<OverlayWindow, 1> windows{OverlayWindow{bounds, -1, true}};
		const std::vector<OverlayRect> hole = ComputeViewportHole(MAIN_VIEWPORT, windows, MAIN_Z);
		REQUIRE(hole.size() == 1);
		CHECK(TotalArea(hole) == static_cast<uint64_t>(MAIN_VIEWPORT.width) * MAIN_VIEWPORT.height);
	}

	SECTION("a window at the viewport's own depth is not in front of it")
	{
		const std::array<OverlayWindow, 1> windows{OverlayWindow{bounds, MAIN_Z, true}};
		CHECK(TotalArea(ComputeViewportHole(MAIN_VIEWPORT, windows, MAIN_Z)) == static_cast<uint64_t>(MAIN_VIEWPORT.width) * MAIN_VIEWPORT.height);
	}

	SECTION("a window that draws nothing occludes nothing")
	{
		const std::array<OverlayWindow, 1> windows{OverlayWindow{bounds, 9, false}};
		CHECK(TotalArea(ComputeViewportHole(MAIN_VIEWPORT, windows, MAIN_Z)) == static_cast<uint64_t>(MAIN_VIEWPORT.width) * MAIN_VIEWPORT.height);
	}
}

TEST_CASE("W05-009 several overlapping windows cut one exact hole")
{
	const std::array<OverlayWindow, 4> windows{
		OverlayWindow{OverlayRect{0, 0, 128, 16}, 3, true}, ///< The toolbar, above the viewport.
		OverlayWindow{OverlayRect{20, 24, 40, 40}, 1, true}, ///< An extra viewport.
		OverlayWindow{OverlayRect{48, 40, 40, 40}, 2, true}, ///< A finances window over it.
		OverlayWindow{OverlayRect{100, 70, 40, 40}, 4, true}, ///< Half off the right edge.
	};

	const std::vector<OverlayRect> hole = ComputeViewportHole(MAIN_VIEWPORT, windows, MAIN_Z);
	CHECK(AreDisjointRects(hole));
	CHECK(Mask(hole) == ExpectedMask(windows));
	CHECK(TotalArea(hole) > 0);
}

TEST_CASE("W05-009 the subtraction is exact for random window stacks")
{
	Lcg random{0xC0FFEEu};
	for (int round = 0; round < 500; ++round) {
		std::vector<OverlayWindow> windows;
		const uint32_t count = random.Next(6);
		for (uint32_t index = 0; index < count; ++index) {
			OverlayWindow window;
			window.bounds = OverlayRect{
				static_cast<int32_t>(random.Next(WIDTH)) - 8,
				static_cast<int32_t>(random.Next(HEIGHT)) - 8,
				1 + static_cast<int32_t>(random.Next(60)),
				1 + static_cast<int32_t>(random.Next(50)),
			};
			window.z = static_cast<int32_t>(random.Next(5)) - 1;
			window.opaque = random.Next(4) != 0;
			windows.push_back(window);
		}

		const std::vector<OverlayRect> hole = ComputeViewportHole(MAIN_VIEWPORT, windows, MAIN_Z);
		INFO("round " << round << " with " << windows.size() << " windows");
		REQUIRE(AreDisjointRects(hole));
		REQUIRE(Mask(hole) == ExpectedMask(windows));
		for (const OverlayRect &piece : hole) {
			REQUIRE(piece.width > 0);
			REQUIRE(piece.height > 0);
		}
	}
}

TEST_CASE("W05-009 a hole cut around a window makes exactly those pixels transparent")
{
	OverlayPalette palette;
	palette.SetEntry(1, OverlayColour{210, 210, 210}); ///< The GUI.
	palette.SetEntry(2, OverlayColour{60, 90, 160}); ///< The secondary viewport's own pixels.

	std::vector<uint8_t> indices(static_cast<size_t>(WIDTH) * HEIGHT, 1);
	const OverlayRect secondary{32, 32, 48, 32};
	for (int32_t y = secondary.top; y < secondary.top + secondary.height; ++y) {
		for (int32_t x = secondary.left; x < secondary.left + secondary.width; ++x) indices[static_cast<size_t>(y) * WIDTH + x] = 2;
	}

	const std::array<OverlayWindow, 1> windows{OverlayWindow{secondary, 1, true}};
	const std::vector<OverlayRect> hole = ComputeViewportHole(MAIN_VIEWPORT, windows, MAIN_Z);

	OverlayBuffer overlay;
	REQUIRE(overlay.Resize(SurfaceExtent{WIDTH, HEIGHT, WIDTH, HEIGHT}));
	const auto conversion = ConvertPalettedToOverlay(PalettedSource{indices.data(), WIDTH, HEIGHT, WIDTH}, palette, hole, overlay);
	REQUIRE(conversion);
	CHECK(conversion.Value().suppressed == TotalArea(hole));

	const std::vector<uint8_t> expected = ExpectedMask(windows);
	for (uint32_t y = 0; y < HEIGHT; ++y) {
		for (uint32_t x = 0; x < WIDTH; ++x) {
			const std::span<const uint8_t> pixel = OverlayPixel(overlay, x, y);
			INFO("pixel " << x << "," << y);
			if (expected[static_cast<size_t>(y) * WIDTH + x] != 0) {
				REQUIRE(pixel[3] == 0); ///< The 3D world shows through here.
			} else {
				REQUIRE(pixel[3] == 0xFF); ///< Classic pixels: toolbar, or the extra viewport.
			}
		}
	}

	/* The extra viewport's live 2D content survives intact. */
	const std::span<const uint8_t> inside = OverlayPixel(overlay, secondary.left + 1, secondary.top + 1);
	CHECK(inside[0] == 60);
	CHECK(inside[1] == 90);
	CHECK(inside[2] == 160);
}

TEST_CASE("W05-009 one rectangle minus another is up to four disjoint pieces")
{
	const OverlayRect from{0, 0, 100, 100};

	SECTION("a bite out of the middle leaves four")
	{
		const std::vector<OverlayRect> pieces = SubtractRect(from, OverlayRect{40, 40, 20, 20});
		REQUIRE(pieces.size() == 4);
		CHECK(AreDisjointRects(pieces));
		CHECK(TotalArea(pieces) == 100ull * 100 - 20 * 20);
	}

	SECTION("a bite out of a corner leaves two")
	{
		const std::vector<OverlayRect> pieces = SubtractRect(from, OverlayRect{-10, -10, 40, 40});
		REQUIRE(pieces.size() == 2);
		CHECK(TotalArea(pieces) == 100ull * 100 - 30 * 30);
	}

	SECTION("a cut that misses changes nothing")
	{
		const std::vector<OverlayRect> pieces = SubtractRect(from, OverlayRect{200, 200, 10, 10});
		REQUIRE(pieces.size() == 1);
		CHECK(TotalArea(pieces) == 100ull * 100);
	}

	SECTION("a cut that swallows it leaves nothing")
	{
		CHECK(SubtractRect(from, OverlayRect{-1, -1, 200, 200}).empty());
	}
}
