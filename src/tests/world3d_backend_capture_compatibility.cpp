/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_capture_compatibility.cpp Tests for capture compatibility (W05-017). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/capture_compatibility.h"
#include "../screenshot.h"

#include <string>

#include "../safeguards.h"

using World3D::Backend::CAPTURE_MODES;
using World3D::Backend::CaptureDecision;
using World3D::Backend::CaptureIsUnaffected;
using World3D::Backend::CaptureMode;
using World3D::Backend::CaptureModeName;
using World3D::Backend::CaptureProducesPixels;
using World3D::Backend::CaptureRoute;
using World3D::Backend::CaptureRouteName;
using World3D::Backend::RouteCapture;

TEST_CASE("W05-017 every capture mode produces pixels, never a black frame")
{
	for (CaptureMode mode : CAPTURE_MODES) {
		for (bool active : {false, true}) {
			const CaptureDecision decision = RouteCapture(mode, active);
			INFO(std::string(CaptureModeName(mode)) << " with World3D " << (active ? "on" : "off") << ": " << std::string(CaptureRouteName(decision.route)) << " — " << std::string(decision.reason));
			REQUIRE(CaptureProducesPixels(decision));
			REQUIRE_FALSE(decision.reason.empty());
		}
	}
}

TEST_CASE("W05-017 the modes are OpenTTD's own, one for one")
{
	/* If OpenTTD gains a screenshot type, this fails and the table has to be
	 * looked at rather than silently missing a mode. */
	CHECK(static_cast<int>(SC_MINIMAP) == 6);
	CHECK(CAPTURE_MODES.size() == 9); ///< Seven of OpenTTD's, plus recording and sharing.

	CHECK(CaptureModeName(CaptureMode::Viewport) == "viewport");
	CHECK(CaptureModeName(CaptureMode::CrashLog) == "crash-log");
	CHECK(CaptureModeName(CaptureMode::Minimap) == "minimap");
}

TEST_CASE("W05-017 with World3D off nothing changes at all")
{
	for (CaptureMode mode : CAPTURE_MODES) {
		const CaptureDecision off = RouteCapture(mode, false);
		INFO(std::string(CaptureModeName(mode)));
		REQUIRE_FALSE(off.is_fallback); ///< Nothing is a substitute when there is nothing to substitute for.
		if (mode == CaptureMode::Viewport) {
			REQUIRE(off.route == CaptureRoute::ClassicSurface);
		}
	}
}

TEST_CASE("W05-017 only the viewport and the crash log are affected")
{
	for (CaptureMode mode : CAPTURE_MODES) {
		const bool expected_unaffected = mode != CaptureMode::Viewport && mode != CaptureMode::CrashLog;
		INFO(std::string(CaptureModeName(mode)));
		REQUIRE(CaptureIsUnaffected(mode) == expected_unaffected);
	}

	/* The zoomed, world, heightmap and minimap captures never looked at the
	 * screen; a 3D viewport changes nothing about them. */
	CHECK(RouteCapture(CaptureMode::ZoomedIn, true).route == CaptureRoute::ClassicOffscreen);
	CHECK(RouteCapture(CaptureMode::World, true).route == CaptureRoute::ClassicOffscreen);
	CHECK(RouteCapture(CaptureMode::Heightmap, true).route == CaptureRoute::MapData);
	CHECK(RouteCapture(CaptureMode::Minimap, true).route == CaptureRoute::MapData);
}

TEST_CASE("W05-017 the viewport capture is composed when there is something to compose")
{
	const CaptureDecision on = RouteCapture(CaptureMode::Viewport, true);
	CHECK(on.route == CaptureRoute::Composed3D);
	CHECK_FALSE(on.is_fallback);
	CHECK(on.reason.find("GUI") != std::string_view::npos);

	const CaptureDecision off = RouteCapture(CaptureMode::Viewport, false);
	CHECK(off.route == CaptureRoute::ClassicSurface);
}

TEST_CASE("W05-017 the crash log keeps reading the surface, and says so")
{
	const CaptureDecision on = RouteCapture(CaptureMode::CrashLog, true);
	CHECK(on.route == CaptureRoute::ClassicSurface);

	/* It is a fallback, declared as one: a failing program must not wait on the
	 * GPU, so the image is the GUI with a hole rather than the composed frame. */
	CHECK(on.is_fallback);
	CHECK(on.reason.find("GPU") != std::string_view::npos);

	const CaptureDecision off = RouteCapture(CaptureMode::CrashLog, false);
	CHECK_FALSE(off.is_fallback);
	CHECK(off.route == CaptureRoute::ClassicSurface);
}

TEST_CASE("W05-017 recording and sharing rely on the opaque presented layer")
{
	for (CaptureMode mode : {CaptureMode::ScreenRecording, CaptureMode::WindowShare}) {
		const CaptureDecision decision = RouteCapture(mode, true);
		INFO(std::string(CaptureModeName(mode)));
		REQUIRE(decision.route == CaptureRoute::WindowServer);
		REQUIRE(decision.reason.find("opaque") != std::string_view::npos);
		REQUIRE_FALSE(decision.is_fallback);
	}
}
