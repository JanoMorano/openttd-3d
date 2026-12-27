/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file cursor_overlay.h The cursor, drawn after the GUI (W05-011). */

#ifndef WORLD3D_BACKEND_CURSOR_OVERLAY_H
#define WORLD3D_BACKEND_CURSOR_OVERLAY_H

#include "backend.h"
#include "coordinates.h"
#include "frame_plan.h"
#include "palette_overlay.h"
#include "result.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace World3D::Backend {

/* The cursor is the last thing drawn, above even the GUI: it is the one part of
 * the screen that must never be occluded by the game. */
static_assert(static_cast<int>(FramePass::SystemCursor) > static_cast<int>(FramePass::GuiOverlay));
static_assert(static_cast<int>(FramePass::SystemCursor) < static_cast<int>(FramePass::Present));

/** Who draws the cursor. */
enum class CursorDrawer : uint8_t {
	System, ///< The window server draws it; it is not in our frame at all.
	Overlay, ///< OpenTTD's software cursor, drawn into the frame after the GUI.
};

/** A cursor sprite in logical pixels, with the point it actually points at. */
struct CursorSprite {
	int32_t width = 0;
	int32_t height = 0;
	int32_t hotspot_x = 0; ///< Offset inside the sprite, in logical pixels.
	int32_t hotspot_y = 0;

	bool IsValid() const
	{
		return this->width > 0 && this->height > 0 && this->hotspot_x >= 0 && this->hotspot_y >= 0 && this->hotspot_x < this->width && this->hotspot_y < this->height;
	}
};

/** Where the cursor is and how it is drawn. */
struct CursorState {
	double logical_x = 0.0;
	double logical_y = 0.0;
	CursorSprite sprite;
	bool visible = true;
	CursorDrawer drawer = CursorDrawer::System;
};

/** Where the cursor's hotspot lands on the drawable. */
inline DrawablePoint CursorHotspot(const CursorState &cursor, const SurfaceExtent &extent)
{
	/* The same conversion every other pointer uses (W05-015), so a cursor and
	 * the clicks it makes land on the same pixel. */
	return ToDrawable(LogicalPoint{cursor.logical_x, cursor.logical_y}, extent);
}

/**
 * The rectangle the cursor sprite occupies on the drawable, placed so that its
 * hotspot sits on the pointer.
 */
inline OverlayRect CursorBounds(const CursorState &cursor, const SurfaceExtent &extent)
{
	if (!cursor.sprite.IsValid()) return OverlayRect{};
	const DrawablePoint hotspot = CursorHotspot(cursor, extent);
	const int32_t offset_x = LogicalLengthToDrawable(cursor.sprite.hotspot_x, extent.logical_width, extent.drawable_width);
	const int32_t offset_y = LogicalLengthToDrawable(cursor.sprite.hotspot_y, extent.logical_height, extent.drawable_height);
	const int32_t width = LogicalLengthToDrawable(cursor.sprite.width, extent.logical_width, extent.drawable_width);
	const int32_t height = LogicalLengthToDrawable(cursor.sprite.height, extent.logical_height, extent.drawable_height);
	return OverlayRect{hotspot.x - offset_x, hotspot.y - offset_y, width, height};
}

/**
 * Whether the frame draws the cursor itself.
 *
 * Only when OpenTTD's software cursor is in use. A cursor the window server
 * draws is not in our frame at all, and drawing it again would show the player
 * two of them a pixel apart.
 *
 * Nothing about World3D being active appears in this decision. The cursor is
 * not suppressed in 3D: suppressing it was the old integration's way of hiding
 * a GUI it could not compose, and there is nothing left to hide.
 */
inline bool OverlayDrawsCursor(const CursorState &cursor)
{
	return cursor.visible && cursor.drawer == CursorDrawer::Overlay && cursor.sprite.IsValid();
}

/** What a screenshot asks for. */
struct CaptureRequest {
	bool include_cursor = false; ///< Off by default: a screenshot is of the game, not the pointer.
};

/**
 * Whether @p request's capture contains the cursor.
 *
 * A cursor the system draws never appears, whatever is asked: it is composited
 * by the window server after the frame has left us, so there is nothing in the
 * frame to capture.
 */
inline bool CursorInCapture(const CaptureRequest &request, const CursorState &cursor)
{
	return request.include_cursor && OverlayDrawsCursor(cursor);
}

/**
 * The cursor across a pointer capture.
 *
 * A capture hides the cursor while it runs — dragging the camera should not
 * drag a crosshair across the screen — and releasing it must give back exactly
 * what was there before, including the position. The state is kept rather than
 * recomputed, because a cursor that reappeared at the pointer's current place
 * after a drag would jump.
 */
class CursorCaptureGuard {
public:
	/** Takes the cursor, remembering it. */
	Status Capture(CursorState &cursor)
	{
		if (this->held) return Failure(ErrorCategory::Internal, "the cursor is already captured");
		this->before = cursor;
		this->held = true;
		cursor.visible = false;
		++this->captures;
		return Status::Ok();
	}

	/** Gives it back exactly as it was. */
	Status Release(CursorState &cursor)
	{
		if (!this->held) return Failure(ErrorCategory::Internal, "the cursor is not captured");
		cursor = this->before;
		this->held = false;
		++this->releases;
		return Status::Ok();
	}

	bool IsHeld() const { return this->held; }
	uint64_t Captures() const { return this->captures; }
	uint64_t Releases() const { return this->releases; }

private:
	CursorState before;
	bool held = false;
	uint64_t captures = 0;
	uint64_t releases = 0;
};

}

#endif /* WORLD3D_BACKEND_CURSOR_OVERLAY_H */
