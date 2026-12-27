/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_cursor_overlay.cpp Tests for the cursor pass (W05-011). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/cursor_overlay.h"

#include <vector>

#include "../safeguards.h"

using World3D::Backend::CaptureRequest;
using World3D::Backend::CursorBounds;
using World3D::Backend::CursorCaptureGuard;
using World3D::Backend::CursorDrawer;
using World3D::Backend::CursorHotspot;
using World3D::Backend::CursorInCapture;
using World3D::Backend::CursorSprite;
using World3D::Backend::CursorState;
using World3D::Backend::DrawablePoint;
using World3D::Backend::FramePass;
using World3D::Backend::FramePlan;
using World3D::Backend::LogicalPointToDrawable;
using World3D::Backend::OverlayDrawsCursor;
using World3D::Backend::OverlayRect;
using World3D::Backend::SurfaceExtent;

namespace {

constexpr SurfaceExtent AT_1X{800, 600, 800, 600};
constexpr SurfaceExtent AT_2X{800, 600, 1600, 1200};
constexpr SurfaceExtent AT_1_5X{800, 600, 1200, 900};

/** OpenTTD's arrow: 16x16 logical pixels pointing at its top-left corner. */
constexpr CursorSprite ARROW{16, 16, 1, 1};

CursorState ArrowAt(double x, double y, CursorDrawer drawer = CursorDrawer::Overlay)
{
	CursorState cursor;
	cursor.logical_x = x;
	cursor.logical_y = y;
	cursor.sprite = ARROW;
	cursor.visible = true;
	cursor.drawer = drawer;
	return cursor;
}

}

TEST_CASE("W05-011 the cursor converts by the rule every other pointer uses")
{
	/* The W02-012 contract's own published fixtures, so the cursor is held to
	 * the same rule as every click: an exact half goes to the larger
	 * coordinate, and everything outside the window clamps onto it. */
	CHECK(LogicalPointToDrawable(400.5, 801, 801) == 401);
	CHECK(LogicalPointToDrawable(400.5, 801, 1202) == 601);
	CHECK(LogicalPointToDrawable(400.5, 801, 1602) == 801);
	CHECK(LogicalPointToDrawable(-20.0, 801, 1602) == 0);
	CHECK(LogicalPointToDrawable(801.0, 801, 1602) == 1601);
	CHECK(LogicalPointToDrawable(800.49, 801, 1602) == 1601);

	/* And the cursor's own conversion is that function, at every scale. */
	for (const SurfaceExtent &extent : {AT_1X, AT_1_5X, AT_2X}) {
		for (double y = 0.0; y < extent.logical_height; y += 7.5) {
			for (double x = 0.0; x < extent.logical_width; x += 6.25) {
				const DrawablePoint hotspot = CursorHotspot(ArrowAt(x, y), extent);
				INFO("at " << x << "," << y << " on " << extent.drawable_width << "x" << extent.drawable_height);
				REQUIRE(hotspot.x == LogicalPointToDrawable(x, extent.logical_width, extent.drawable_width));
				REQUIRE(hotspot.y == LogicalPointToDrawable(y, extent.logical_height, extent.drawable_height));
			}
		}
	}
}

TEST_CASE("W05-011 the hotspot lands within one logical pixel at every scale")
{
	for (const SurfaceExtent &extent : {AT_1X, AT_1_5X, AT_2X}) {
		const double scale_x = static_cast<double>(extent.drawable_width) / extent.logical_width;
		const double scale_y = static_cast<double>(extent.drawable_height) / extent.logical_height;
		for (double y = 0.5; y < extent.logical_height - 1; y += 11.0) {
			for (double x = 0.5; x < extent.logical_width - 1; x += 13.0) {
				const CursorState cursor = ArrowAt(x, y);
				const DrawablePoint hotspot = CursorHotspot(cursor, extent);

				/* Back to logical, and compare with where the pointer was. */
				const double back_x = hotspot.x / scale_x;
				const double back_y = hotspot.y / scale_y;
				INFO("at " << x << "," << y << " on " << extent.drawable_width << "x" << extent.drawable_height);
				REQUIRE(std::abs(back_x - x) <= 1.0);
				REQUIRE(std::abs(back_y - y) <= 1.0);

				/* And the sprite is placed so the hotspot is inside it. */
				const OverlayRect bounds = CursorBounds(cursor, extent);
				REQUIRE(bounds.Contains(hotspot.x, hotspot.y));
			}
		}
	}
}

TEST_CASE("W05-011 the sprite is the size the scale asks for")
{
	const CursorState cursor = ArrowAt(100.0, 100.0);

	const OverlayRect at_1x = CursorBounds(cursor, AT_1X);
	CHECK(at_1x.width == 16);
	CHECK(at_1x.height == 16);

	const OverlayRect at_2x = CursorBounds(cursor, AT_2X);
	CHECK(at_2x.width == 32);
	CHECK(at_2x.height == 32);

	const OverlayRect at_1_5x = CursorBounds(cursor, AT_1_5X);
	CHECK(at_1_5x.width == 24);
	CHECK(at_1_5x.height == 24);

	/* An invalid sprite has no bounds rather than a guessed size. */
	CursorState broken = cursor;
	broken.sprite = CursorSprite{0, 16, 0, 0};
	CHECK(CursorBounds(broken, AT_1X).IsEmpty());
	broken.sprite = CursorSprite{16, 16, 16, 0}; ///< Hotspot outside the sprite.
	CHECK(CursorBounds(broken, AT_1X).IsEmpty());
}

TEST_CASE("W05-011 World3D does not suppress the cursor")
{
	/* Nothing about the renderer appears in the decision: the only reasons not
	 * to draw one are that it is hidden, or that the system draws it. */
	CHECK(OverlayDrawsCursor(ArrowAt(10.0, 10.0, CursorDrawer::Overlay)));
	CHECK_FALSE(OverlayDrawsCursor(ArrowAt(10.0, 10.0, CursorDrawer::System)));

	CursorState hidden = ArrowAt(10.0, 10.0);
	hidden.visible = false;
	CHECK_FALSE(OverlayDrawsCursor(hidden));

	CursorState spriteless = ArrowAt(10.0, 10.0);
	spriteless.sprite = CursorSprite{};
	CHECK_FALSE(OverlayDrawsCursor(spriteless));
}

TEST_CASE("W05-011 a screenshot has no cursor unless one is asked for")
{
	const CursorState software = ArrowAt(10.0, 10.0, CursorDrawer::Overlay);
	const CursorState system = ArrowAt(10.0, 10.0, CursorDrawer::System);

	CHECK_FALSE(CursorInCapture(CaptureRequest{}, software));
	CHECK(CursorInCapture(CaptureRequest{true}, software));

	/* A cursor the window server draws is composited after the frame has left
	 * us, so there is nothing in the frame to capture, asked for or not. */
	CHECK_FALSE(CursorInCapture(CaptureRequest{}, system));
	CHECK_FALSE(CursorInCapture(CaptureRequest{true}, system));
}

TEST_CASE("W05-011 the cursor survives a capture and comes back where it was")
{
	CursorState cursor = ArrowAt(123.0, 456.0);
	CursorCaptureGuard guard;

	REQUIRE(guard.Capture(cursor));
	CHECK(guard.IsHeld());
	CHECK_FALSE(cursor.visible); ///< Dragging the camera does not drag a crosshair.
	CHECK_FALSE(OverlayDrawsCursor(cursor));

	/* A second capture is a defect in the caller, not a nesting. */
	REQUIRE_FALSE(guard.Capture(cursor));

	REQUIRE(guard.Release(cursor));
	CHECK_FALSE(guard.IsHeld());
	CHECK(cursor.visible);
	CHECK(cursor.logical_x == 123.0);
	CHECK(cursor.logical_y == 456.0);
	CHECK(OverlayDrawsCursor(cursor));

	REQUIRE_FALSE(guard.Release(cursor));

	/* Twenty captures and releases leave the cursor exactly as it started. */
	const CursorState before = cursor;
	for (int cycle = 0; cycle < 20; ++cycle) {
		REQUIRE(guard.Capture(cursor));
		cursor.logical_x += 10.0; ///< The pointer moves while captured.
		REQUIRE(guard.Release(cursor));
		REQUIRE(cursor.logical_x == before.logical_x);
		REQUIRE(cursor.visible);
	}
	CHECK(guard.Captures() == 21);
	CHECK(guard.Releases() == 21);
}

TEST_CASE("W05-011 the cursor is drawn after the GUI and before the present")
{
	FramePlan plan;
	plan.Begin();
	REQUIRE(plan.Submit(FramePass::WorldOpaque));
	REQUIRE(plan.Submit(FramePass::GuiOverlay));
	REQUIRE(plan.Submit(FramePass::SystemCursor));
	REQUIRE(plan.Submit(FramePass::Present));
	REQUIRE(plan.Complete());

	/* The GUI cannot be composited after the cursor. */
	FramePlan late;
	late.Begin();
	REQUIRE(late.Submit(FramePass::WorldOpaque));
	REQUIRE(late.Submit(FramePass::SystemCursor));
	CHECK_FALSE(late.Submit(FramePass::GuiOverlay));
}
