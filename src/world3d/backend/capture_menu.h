/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file capture_menu.h The screenshot menu items, under World3D (W27-022). */

#ifndef WORLD3D_BACKEND_CAPTURE_MENU_H
#define WORLD3D_BACKEND_CAPTURE_MENU_H

#include "capture_compatibility.h"
#include "result.h"
#include "world_screenshot.h"

#include "../../core/format.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace World3D::Backend {

/**
 * The capture entries the player can actually choose, as the toolbar's
 * screenshot menu lists them.
 *
 * These are menu items, not capture implementations: `CaptureMode` says where
 * the pixels come from, and this says what the player asked for. The two are
 * separate because one menu item can mean different modes — "screenshot" is the
 * visible screen, which is the composed frame in 3D and the software surface
 * without it.
 */
enum class CaptureMenuItem : uint8_t {
	Screenshot, ///< The visible screen, GUI and all.
	ZoomedInScreenshot, ///< The visible area at full zoom, without the GUI.
	DefaultZoomScreenshot, ///< The visible area at the default zoom, without the GUI.
	WholeMapScreenshot, ///< The entire map.
	HeightmapScreenshot, ///< The heightmap.
	MinimapScreenshot, ///< The minimap.
	WorldOnlyDebug, ///< The 3D world with no GUI: a developer's capture.
};

/** Every item, so a test cannot miss one. */
inline constexpr std::array<CaptureMenuItem, 7> CAPTURE_MENU_ITEMS = {
	CaptureMenuItem::Screenshot, CaptureMenuItem::ZoomedInScreenshot, CaptureMenuItem::DefaultZoomScreenshot,
	CaptureMenuItem::WholeMapScreenshot, CaptureMenuItem::HeightmapScreenshot, CaptureMenuItem::MinimapScreenshot,
	CaptureMenuItem::WorldOnlyDebug,
};

/** Stable identifier of a menu item. */
constexpr std::string_view CaptureMenuItemName(CaptureMenuItem item)
{
	switch (item) {
		case CaptureMenuItem::Screenshot: return "screenshot";
		case CaptureMenuItem::ZoomedInScreenshot: return "zoomed-in-screenshot";
		case CaptureMenuItem::DefaultZoomScreenshot: return "default-zoom-screenshot";
		case CaptureMenuItem::WholeMapScreenshot: return "whole-map-screenshot";
		case CaptureMenuItem::HeightmapScreenshot: return "heightmap-screenshot";
		case CaptureMenuItem::MinimapScreenshot: return "minimap-screenshot";
		case CaptureMenuItem::WorldOnlyDebug: return "world-only-debug";
	}
	return "screenshot";
}

/** What choosing an item does. */
struct CaptureMenuAction {
	CaptureMode mode = CaptureMode::Viewport; ///< Where the pixels come from.
	bool available = true; ///< Whether the item can be chosen at all.
	bool uses_composed_frame = false; ///< Whether it goes through the 3D capture path.
	std::string_view limitation; ///< Empty unless something is explicitly not possible.
};

/**
 * What @p item does with World3D @p active.
 *
 * The rule inherited from W05-017: an item either does what it says or says
 * what it cannot do. Nothing silently produces a different picture from the one
 * the menu promised, and nothing produces an empty one.
 *
 * Only the plain screenshot changes at all. The zoomed and whole-map captures
 * re-render the map classically into their own buffer and never looked at the
 * screen; the heightmap and minimap are drawn from the map itself. That the
 * menu is almost entirely unaffected is the finding, not a gap in the work.
 *
 * The world-only capture is the one item that exists *because* of World3D, and
 * it is unavailable without it — an explicit limitation rather than a menu
 * entry that quietly produces the classic screen.
 */
constexpr CaptureMenuAction CaptureMenuActionFor(CaptureMenuItem item, bool active)
{
	switch (item) {
		case CaptureMenuItem::Screenshot:
			return CaptureMenuAction{CaptureMode::Viewport, true, active, {}};

		case CaptureMenuItem::ZoomedInScreenshot:
			return CaptureMenuAction{CaptureMode::ZoomedIn, true, false, {}};

		case CaptureMenuItem::DefaultZoomScreenshot:
			return CaptureMenuAction{CaptureMode::DefaultZoom, true, false, {}};

		case CaptureMenuItem::WholeMapScreenshot:
			return CaptureMenuAction{CaptureMode::World, true, false, {}};

		case CaptureMenuItem::HeightmapScreenshot:
			return CaptureMenuAction{CaptureMode::Heightmap, true, false, {}};

		case CaptureMenuItem::MinimapScreenshot:
			return CaptureMenuAction{CaptureMode::Minimap, true, false, {}};

		case CaptureMenuItem::WorldOnlyDebug:
			if (!active) {
				return CaptureMenuAction{CaptureMode::Viewport, false, false,
					"a world-only capture needs the 3D renderer; without it there is no world layer to capture separately"};
			}
			return CaptureMenuAction{CaptureMode::Viewport, true, true, {}};
	}
	return CaptureMenuAction{CaptureMode::Viewport, true, false, {}};
}

/** The order to hand the capture service, for the items that go through it. */
constexpr ScreenshotOrder CaptureMenuOrderFor(CaptureMenuItem item)
{
	if (item == CaptureMenuItem::WorldOnlyDebug) return ScreenshotOrder{ScreenshotContent::WorldOnly, false};
	return ScreenshotOrder{ScreenshotContent::Composed, false};
}

/**
 * Whether choosing @p item behaves identically whether World3D is on or off.
 * What a player sees in the menu, and what the file ends up containing, must
 * not change for the items that were never about the screen.
 */
constexpr bool CaptureMenuItemIsUnaffected(CaptureMenuItem item)
{
	const CaptureMenuAction on = CaptureMenuActionFor(item, true);
	const CaptureMenuAction off = CaptureMenuActionFor(item, false);
	return on.mode == off.mode && on.available == off.available && on.uses_composed_frame == off.uses_composed_frame;
}

/** One line for a log or a tooltip. */
inline std::string DescribeCaptureMenuItem(CaptureMenuItem item, bool active)
{
	const CaptureMenuAction action = CaptureMenuActionFor(item, active);
	if (!action.available) return fmt::format("{}: unavailable — {}", CaptureMenuItemName(item), action.limitation);
	return fmt::format("{}: {} via {}", CaptureMenuItemName(item), CaptureModeName(action.mode), CaptureRouteName(RouteCapture(action.mode, active).route));
}

}

#endif /* WORLD3D_BACKEND_CAPTURE_MENU_H */
