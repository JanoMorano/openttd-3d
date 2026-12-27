/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_screenshot.cpp Tests for combined screenshot capture (W05-016). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/world_screenshot.h"

#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::CapturePoint;
using World3D::Backend::CompositeOverlayOver;
using World3D::Backend::ConvertPalettedToOverlay;
using World3D::Backend::CursorDrawer;
using World3D::Backend::CursorSprite;
using World3D::Backend::CursorState;
using World3D::Backend::ErrorCategory;
using World3D::Backend::OverlayBuffer;
using World3D::Backend::OverlayColour;
using World3D::Backend::OverlayPalette;
using World3D::Backend::OverlayRect;
using World3D::Backend::PalettedSource;
using World3D::Backend::Screenshot;
using World3D::Backend::ScreenshotContent;
using World3D::Backend::ScreenshotOrder;
using World3D::Backend::ScreenshotService;
using World3D::Backend::SurfaceExtent;

namespace {

constexpr uint32_t LOGICAL_W = 64;
constexpr uint32_t LOGICAL_H = 48;
constexpr SurfaceExtent AT_2X{LOGICAL_W, LOGICAL_H, LOGICAL_W * 2, LOGICAL_H * 2};
constexpr SurfaceExtent AT_1X{LOGICAL_W, LOGICAL_H, LOGICAL_W, LOGICAL_H};

/** A world with a gradient, so a copy is distinguishable from a fill. */
std::vector<uint8_t> World(const SurfaceExtent &extent)
{
	std::vector<uint8_t> world(static_cast<size_t>(extent.drawable_width) * extent.drawable_height * 4);
	for (uint32_t y = 0; y < extent.drawable_height; ++y) {
		for (uint32_t x = 0; x < extent.drawable_width; ++x) {
			const size_t at = (static_cast<size_t>(y) * extent.drawable_width + x) * 4;
			world[at + 0] = static_cast<uint8_t>(x);
			world[at + 1] = static_cast<uint8_t>(y);
			world[at + 2] = static_cast<uint8_t>(x ^ y);
			world[at + 3] = 0xFF;
		}
	}
	return world;
}

/** An overlay with a GUI band at the top and a transparent viewport below. */
void FillOverlay(OverlayBuffer &overlay, const SurfaceExtent &extent)
{
	OverlayPalette palette;
	palette.SetEntry(1, OverlayColour{220, 210, 200});
	std::vector<uint8_t> indices(static_cast<size_t>(extent.drawable_width) * extent.drawable_height, 1);
	const std::array<OverlayRect, 1> hole{OverlayRect{0, 16, static_cast<int32_t>(extent.drawable_width), static_cast<int32_t>(extent.drawable_height) - 16}};
	REQUIRE(overlay.Resize(extent));
	REQUIRE(ConvertPalettedToOverlay(PalettedSource{indices.data(), extent.drawable_width, extent.drawable_height, extent.drawable_width}, palette, hole, overlay));
}

CursorState SoftwareCursor()
{
	CursorState cursor;
	cursor.logical_x = 10.0;
	cursor.logical_y = 10.0;
	cursor.sprite = CursorSprite{16, 16, 1, 1};
	cursor.drawer = CursorDrawer::Overlay;
	return cursor;
}

}

TEST_CASE("W05-016 a capture is the frame the player saw")
{
	OverlayBuffer overlay;
	FillOverlay(overlay, AT_2X);
	const std::vector<uint8_t> world = World(AT_2X);

	ScreenshotService service;
	service.Order(ScreenshotOrder{});
	const auto result = service.Frame(world, overlay, SoftwareCursor(), AT_2X);
	REQUIRE(result);
	REQUIRE(result.Value().has_value());
	const Screenshot &shot = *result.Value();

	/* Byte for byte the composite of W05-007, not a second arrangement. */
	std::vector<uint8_t> expected(world.size());
	REQUIRE(CompositeOverlayOver(world, overlay, expected));
	CHECK(shot.pixels == expected);

	CHECK(shot.content == ScreenshotContent::Composed);
	CHECK(shot.point == CapturePoint::AfterGui);
	for (size_t at = 3; at < shot.pixels.size(); at += 4) REQUIRE(shot.pixels[at] == 0xFF);
}

TEST_CASE("W05-016 the image is in device pixels and says what the window was")
{
	for (const SurfaceExtent &extent : {AT_1X, AT_2X}) {
		OverlayBuffer overlay;
		FillOverlay(overlay, extent);
		ScreenshotService service;
		service.Order(ScreenshotOrder{});
		const auto result = service.Frame(World(extent), overlay, SoftwareCursor(), extent);
		REQUIRE(result);
		const Screenshot &shot = *result.Value();

		INFO(shot.Describe());
		CHECK(shot.width == extent.drawable_width);
		CHECK(shot.height == extent.drawable_height);
		CHECK(shot.logical_width == LOGICAL_W);
		CHECK(shot.logical_height == LOGICAL_H);
		CHECK(shot.pixels.size() == static_cast<size_t>(extent.drawable_width) * extent.drawable_height * 4);
		CHECK(Screenshot::ColourSpace() == "sRGB");
		CHECK(shot.Describe().find("sRGB") != std::string::npos);
	}
}

TEST_CASE("W05-016 a world-only capture ignores the GUI entirely")
{
	OverlayBuffer overlay;
	FillOverlay(overlay, AT_2X);
	const std::vector<uint8_t> world = World(AT_2X);

	ScreenshotService service;
	service.Order(ScreenshotOrder{ScreenshotContent::WorldOnly, false});
	const auto result = service.Frame(world, overlay, SoftwareCursor(), AT_2X);
	REQUIRE(result);
	const Screenshot &shot = *result.Value();

	CHECK(shot.content == ScreenshotContent::WorldOnly);
	for (size_t at = 0; at < world.size(); at += 4) {
		REQUIRE(shot.pixels[at + 0] == world[at + 0]);
		REQUIRE(shot.pixels[at + 1] == world[at + 1]);
		REQUIRE(shot.pixels[at + 2] == world[at + 2]);
		REQUIRE(shot.pixels[at + 3] == 0xFF);
	}

	/* Which is a different image from the composed one, where the GUI band is. */
	std::vector<uint8_t> composed(world.size());
	REQUIRE(CompositeOverlayOver(world, overlay, composed));
	CHECK(shot.pixels != composed);
}

TEST_CASE("W05-016 the cursor is out of the picture unless it is asked for")
{
	OverlayBuffer overlay;
	FillOverlay(overlay, AT_2X);
	const std::vector<uint8_t> world = World(AT_2X);
	ScreenshotService service;

	service.Order(ScreenshotOrder{});
	const auto without = service.Frame(world, overlay, SoftwareCursor(), AT_2X);
	REQUIRE(without);
	CHECK(without.Value()->point == CapturePoint::AfterGui);

	service.Order(ScreenshotOrder{ScreenshotContent::Composed, true});
	const auto with = service.Frame(world, overlay, SoftwareCursor(), AT_2X);
	REQUIRE(with);
	CHECK(with.Value()->point == CapturePoint::AfterCursor);

	/* A cursor the window server draws is not in the frame, so asking for it
	 * changes nothing: the capture is still the pre-cursor frame. */
	CursorState system = SoftwareCursor();
	system.drawer = CursorDrawer::System;
	service.Order(ScreenshotOrder{ScreenshotContent::Composed, true});
	const auto system_shot = service.Frame(world, overlay, system, AT_2X);
	REQUIRE(system_shot);
	CHECK(system_shot.Value()->point == CapturePoint::AfterGui);
}

TEST_CASE("W05-016 an ordinary frame reads nothing back at all")
{
	OverlayBuffer overlay;
	FillOverlay(overlay, AT_2X);
	const std::vector<uint8_t> world = World(AT_2X);
	ScreenshotService service;

	for (int frame = 0; frame < 1000; ++frame) {
		const auto result = service.Frame(world, overlay, SoftwareCursor(), AT_2X);
		REQUIRE(result);
		REQUIRE_FALSE(result.Value().has_value());
	}
	CHECK(service.Readbacks() == 0);
	CHECK(service.Frames() == 1000);

	/* One order, one readback, and then quiet again. */
	service.Order(ScreenshotOrder{});
	CHECK(service.HasPending());
	REQUIRE(service.Frame(world, overlay, SoftwareCursor(), AT_2X).Value().has_value());
	CHECK(service.Readbacks() == 1);
	CHECK_FALSE(service.HasPending());

	for (int frame = 0; frame < 100; ++frame) {
		REQUIRE_FALSE(service.Frame(world, overlay, SoftwareCursor(), AT_2X).Value().has_value());
	}
	CHECK(service.Readbacks() == 1);
	CHECK(service.Ordered() == 1);
}

TEST_CASE("W05-016 a capture refuses what does not fit together")
{
	const std::vector<uint8_t> world = World(AT_2X);
	ScreenshotService service;

	SECTION("no overlay")
	{
		OverlayBuffer empty;
		service.Order(ScreenshotOrder{});
		const auto result = service.Frame(world, empty, SoftwareCursor(), AT_2X);
		REQUIRE_FALSE(result);
		CHECK(result.GetError().Category() == ErrorCategory::Internal);
	}

	SECTION("an overlay of the wrong size")
	{
		OverlayBuffer overlay;
		FillOverlay(overlay, AT_1X);
		service.Order(ScreenshotOrder{});
		const auto result = service.Frame(world, overlay, SoftwareCursor(), AT_2X);
		REQUIRE_FALSE(result);
		CHECK(result.GetError().Category() == ErrorCategory::InvalidData);
	}

	SECTION("a world of the wrong size")
	{
		OverlayBuffer overlay;
		FillOverlay(overlay, AT_2X);
		service.Order(ScreenshotOrder{});
		const auto result = service.Frame(World(AT_1X), overlay, SoftwareCursor(), AT_2X);
		REQUIRE_FALSE(result);
		CHECK(result.GetError().Category() == ErrorCategory::InvalidData);
	}
}
