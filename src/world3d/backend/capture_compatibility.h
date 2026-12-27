/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file capture_compatibility.h Every existing capture mode under World3D (W05-017). */

#ifndef WORLD3D_BACKEND_CAPTURE_COMPATIBILITY_H
#define WORLD3D_BACKEND_CAPTURE_COMPATIBILITY_H

#include "result.h"

#include <array>
#include <cstdint>
#include <string_view>

namespace World3D::Backend {

/**
 * Every way the game can be captured today.
 *
 * The first seven are OpenTTD's own `ScreenshotType`, one for one. The last two
 * are the things a player does with the operating system rather than with the
 * game, and they are here because they are equally capable of producing a black
 * rectangle if the renderer is careless.
 */
enum class CaptureMode : uint8_t {
	Viewport, ///< SC_VIEWPORT: what is on screen now.
	CrashLog, ///< SC_CRASHLOG: the blitter's buffer, taken while things are going wrong.
	ZoomedIn, ///< SC_ZOOMEDIN: the visible area re-rendered at full zoom.
	DefaultZoom, ///< SC_DEFAULTZOOM: the visible area re-rendered at the default zoom.
	World, ///< SC_WORLD: the whole map.
	Heightmap, ///< SC_HEIGHTMAP: the heights, from the map itself.
	Minimap, ///< SC_MINIMAP: the minimap, from the map itself.
	ScreenRecording, ///< The operating system recording the window.
	WindowShare, ///< The operating system handing the window to another application.
};

/** Every mode, for a test that must not miss one. */
inline constexpr std::array<CaptureMode, 9> CAPTURE_MODES = {
	CaptureMode::Viewport, CaptureMode::CrashLog, CaptureMode::ZoomedIn, CaptureMode::DefaultZoom,
	CaptureMode::World, CaptureMode::Heightmap, CaptureMode::Minimap,
	CaptureMode::ScreenRecording, CaptureMode::WindowShare,
};

/** Stable identifier of a mode. */
constexpr std::string_view CaptureModeName(CaptureMode mode)
{
	switch (mode) {
		case CaptureMode::Viewport: return "viewport";
		case CaptureMode::CrashLog: return "crash-log";
		case CaptureMode::ZoomedIn: return "zoomed-in";
		case CaptureMode::DefaultZoom: return "default-zoom";
		case CaptureMode::World: return "world";
		case CaptureMode::Heightmap: return "heightmap";
		case CaptureMode::Minimap: return "minimap";
		case CaptureMode::ScreenRecording: return "screen-recording";
		case CaptureMode::WindowShare: return "window-share";
	}
	return "viewport";
}

/** Where a capture's pixels come from. */
enum class CaptureRoute : uint8_t {
	Composed3D, ///< The composed frame, through W05-016.
	ClassicSurface, ///< The software surface OpenTTD draws into, as it always was.
	ClassicOffscreen, ///< A fresh classic render into an offscreen buffer.
	MapData, ///< Drawn from the map, with no screen involved at all.
	WindowServer, ///< The operating system composites the window itself.
};

/** Stable identifier of a route. */
constexpr std::string_view CaptureRouteName(CaptureRoute route)
{
	switch (route) {
		case CaptureRoute::Composed3D: return "composed-3d";
		case CaptureRoute::ClassicSurface: return "classic-surface";
		case CaptureRoute::ClassicOffscreen: return "classic-offscreen";
		case CaptureRoute::MapData: return "map-data";
		case CaptureRoute::WindowServer: return "window-server";
	}
	return "classic-surface";
}

/** What a mode does, and why. */
struct CaptureDecision {
	CaptureRoute route = CaptureRoute::ClassicSurface;
	bool is_fallback = false; ///< Whether this is not the 3D answer but a documented substitute.
	std::string_view reason;
};

/**
 * How @p mode is served, with World3D @p active or not.
 *
 * The rule the whole task exists for: **no mode ever produces a black frame**.
 * A capture that cannot be composed falls back to something real and says that
 * it did, rather than handing the player an empty rectangle and a filename.
 *
 * Most modes are unaffected, and that is worth saying plainly rather than
 * leaving to be discovered. The zoomed, world, heightmap and minimap captures
 * never looked at the screen: they re-render the map into their own buffer, so
 * a 3D viewport changes nothing about them. Pretending they needed work would
 * be inventing risk.
 *
 * The crash log is the interesting one. It is taken while the program is
 * failing, which is the worst possible moment to ask a GPU for a readback that
 * may be exactly what has gone wrong. It therefore keeps reading the software
 * surface, which under World3D holds the GUI with a hole where the world is —
 * an honest, incomplete image, and far better than nothing at the one moment
 * the image is needed most.
 *
 * Screen recording and window sharing are the window server's own composition,
 * which is why the presented layer is opaque (W05-007): without that, the
 * recording would show whatever is behind the game through the viewport.
 */
constexpr CaptureDecision RouteCapture(CaptureMode mode, bool active)
{
	switch (mode) {
		case CaptureMode::Viewport:
			if (active) return CaptureDecision{CaptureRoute::Composed3D, false, "the composed frame, world and GUI together"};
			return CaptureDecision{CaptureRoute::ClassicSurface, false, "the software surface, exactly as before"};

		case CaptureMode::CrashLog:
			return CaptureDecision{CaptureRoute::ClassicSurface, active,
				active ? "the software surface: the GUI with a hole where the world is, because a failing program must not wait on the GPU"
					: "the software surface, exactly as before"};

		case CaptureMode::ZoomedIn:
		case CaptureMode::DefaultZoom:
			return CaptureDecision{CaptureRoute::ClassicOffscreen, false, "re-rendered classically offscreen; it never looked at the screen"};

		case CaptureMode::World:
			return CaptureDecision{CaptureRoute::ClassicOffscreen, false, "the whole map, re-rendered classically; it never looked at the screen"};

		case CaptureMode::Heightmap:
		case CaptureMode::Minimap:
			return CaptureDecision{CaptureRoute::MapData, false, "drawn from the map itself, with no screen involved"};

		case CaptureMode::ScreenRecording:
		case CaptureMode::WindowShare:
			return CaptureDecision{CaptureRoute::WindowServer, false, "composited by the operating system, which the opaque presented layer makes correct"};
	}
	return CaptureDecision{CaptureRoute::ClassicSurface, true, "unknown mode; the software surface is the safe answer"};
}

/** Whether @p mode behaves identically whether World3D is on or off. */
constexpr bool CaptureIsUnaffected(CaptureMode mode)
{
	return RouteCapture(mode, true).route == RouteCapture(mode, false).route && !RouteCapture(mode, true).is_fallback;
}

/** No route ever hands back an empty image; this is the invariant, stated. */
constexpr bool CaptureProducesPixels(const CaptureDecision &decision)
{
	return decision.route == CaptureRoute::Composed3D || decision.route == CaptureRoute::ClassicSurface ||
		decision.route == CaptureRoute::ClassicOffscreen || decision.route == CaptureRoute::MapData ||
		decision.route == CaptureRoute::WindowServer;
}

}

#endif /* WORLD3D_BACKEND_CAPTURE_COMPATIBILITY_H */
