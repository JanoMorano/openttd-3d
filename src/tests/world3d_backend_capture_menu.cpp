/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_capture_menu.cpp Tests for the screenshot menu bridge (W27-022). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/capture_menu.h"

#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::CAPTURE_MENU_ITEMS;
using World3D::Backend::CaptureMenuAction;
using World3D::Backend::CaptureMenuActionFor;
using World3D::Backend::CaptureMenuItem;
using World3D::Backend::CaptureMenuItemIsUnaffected;
using World3D::Backend::CaptureMenuItemName;
using World3D::Backend::CaptureMenuOrderFor;
using World3D::Backend::CaptureMode;
using World3D::Backend::CaptureProducesPixels;
using World3D::Backend::ConvertPalettedToOverlay;
using World3D::Backend::DescribeCaptureMenuItem;
using World3D::Backend::OverlayBuffer;
using World3D::Backend::OverlayColour;
using World3D::Backend::OverlayPalette;
using World3D::Backend::PalettedSource;
using World3D::Backend::RouteCapture;
using World3D::Backend::ScreenshotContent;
using World3D::Backend::ScreenshotService;
using World3D::Backend::SurfaceExtent;

namespace {

constexpr SurfaceExtent EXTENT{64, 48, 128, 96};

}

TEST_CASE("W27-022 every menu item either works or says what it cannot do")
{
	for (CaptureMenuItem item : CAPTURE_MENU_ITEMS) {
		for (bool active : {false, true}) {
			const CaptureMenuAction action = CaptureMenuActionFor(item, active);
			INFO(DescribeCaptureMenuItem(item, active));
			if (action.available) {
				/* It produces real pixels through a real route. */
				REQUIRE(CaptureProducesPixels(RouteCapture(action.mode, active)));
				REQUIRE(action.limitation.empty());
			} else {
				/* Or it is explicit about why not. */
				REQUIRE_FALSE(action.limitation.empty());
			}
		}
	}
}

TEST_CASE("W27-022 the menu is almost entirely unaffected")
{
	for (CaptureMenuItem item : CAPTURE_MENU_ITEMS) {
		const bool expected = item != CaptureMenuItem::Screenshot && item != CaptureMenuItem::WorldOnlyDebug;
		INFO(std::string(CaptureMenuItemName(item)));
		REQUIRE(CaptureMenuItemIsUnaffected(item) == expected);
	}

	/* The zoomed and whole-map captures re-render the map into their own
	 * buffer; the heightmap and minimap are drawn from the map itself. */
	CHECK(CaptureMenuActionFor(CaptureMenuItem::ZoomedInScreenshot, true).mode == CaptureMode::ZoomedIn);
	CHECK(CaptureMenuActionFor(CaptureMenuItem::WholeMapScreenshot, true).mode == CaptureMode::World);
	CHECK(CaptureMenuActionFor(CaptureMenuItem::HeightmapScreenshot, true).mode == CaptureMode::Heightmap);
	CHECK(CaptureMenuActionFor(CaptureMenuItem::MinimapScreenshot, true).mode == CaptureMode::Minimap);
}

TEST_CASE("W27-022 the plain screenshot becomes the composed frame")
{
	const CaptureMenuAction on = CaptureMenuActionFor(CaptureMenuItem::Screenshot, true);
	CHECK(on.available);
	CHECK(on.uses_composed_frame);
	CHECK(on.mode == CaptureMode::Viewport);

	const CaptureMenuAction off = CaptureMenuActionFor(CaptureMenuItem::Screenshot, false);
	CHECK(off.available);
	CHECK_FALSE(off.uses_composed_frame);
	CHECK(off.mode == CaptureMode::Viewport);

	CHECK(DescribeCaptureMenuItem(CaptureMenuItem::Screenshot, true).find("composed-3d") != std::string::npos);
	CHECK(DescribeCaptureMenuItem(CaptureMenuItem::Screenshot, false).find("classic-surface") != std::string::npos);
}

TEST_CASE("W27-022 the world-only capture is unavailable without the renderer")
{
	const CaptureMenuAction off = CaptureMenuActionFor(CaptureMenuItem::WorldOnlyDebug, false);
	CHECK_FALSE(off.available);
	CHECK(off.limitation.find("3D renderer") != std::string_view::npos);
	CHECK(DescribeCaptureMenuItem(CaptureMenuItem::WorldOnlyDebug, false).find("unavailable") != std::string::npos);

	const CaptureMenuAction on = CaptureMenuActionFor(CaptureMenuItem::WorldOnlyDebug, true);
	CHECK(on.available);
	CHECK(on.uses_composed_frame);
}

TEST_CASE("W27-022 the items that go through the capture service ask for the right content")
{
	CHECK(CaptureMenuOrderFor(CaptureMenuItem::Screenshot).content == ScreenshotContent::Composed);
	CHECK(CaptureMenuOrderFor(CaptureMenuItem::WorldOnlyDebug).content == ScreenshotContent::WorldOnly);
	CHECK_FALSE(CaptureMenuOrderFor(CaptureMenuItem::Screenshot).include_cursor);
	CHECK_FALSE(CaptureMenuOrderFor(CaptureMenuItem::WorldOnlyDebug).include_cursor);
}

TEST_CASE("W27-022 choosing an item produces a file of the right dimensions")
{
	/* End to end through the real service: the menu item, its order, the
	 * capture, and the dimensions the file would carry. */
	OverlayPalette palette;
	palette.SetEntry(1, OverlayColour{200, 200, 200});
	std::vector<uint8_t> indices(static_cast<size_t>(EXTENT.drawable_width) * EXTENT.drawable_height, 1);
	OverlayBuffer overlay;
	REQUIRE(overlay.Resize(EXTENT));
	REQUIRE(ConvertPalettedToOverlay(PalettedSource{indices.data(), EXTENT.drawable_width, EXTENT.drawable_height, EXTENT.drawable_width}, palette, {}, overlay));
	const std::vector<uint8_t> world(overlay.Size(), 0x40);

	for (CaptureMenuItem item : {CaptureMenuItem::Screenshot, CaptureMenuItem::WorldOnlyDebug}) {
		ScreenshotService service;
		service.Order(CaptureMenuOrderFor(item));
		const auto result = service.Frame(world, overlay, World3D::Backend::CursorState{}, EXTENT);
		REQUIRE(result);
		REQUIRE(result.Value().has_value());
		const auto &shot = *result.Value();
		INFO(std::string(CaptureMenuItemName(item)) << ": " << shot.Describe());

		/* The file is the drawable's size, and it says which window it came
		 * from — the same at 2x as the menu promised at 1x. */
		REQUIRE(shot.width == EXTENT.drawable_width);
		REQUIRE(shot.height == EXTENT.drawable_height);
		REQUIRE(shot.logical_width == EXTENT.logical_width);
		REQUIRE(shot.content == CaptureMenuOrderFor(item).content);
	}
}
