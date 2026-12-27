/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file viewport_hole.h The transparent hole, minus whatever is drawn over it (W05-009). */

#ifndef WORLD3D_BACKEND_VIEWPORT_HOLE_H
#define WORLD3D_BACKEND_VIEWPORT_HOLE_H

#include "palette_overlay.h"
#include "result.h"

#include <algorithm>
#include <cstdint>
#include <span>
#include <vector>

namespace World3D::Backend {

/**
 * One window as the composition sees it: where it is, how high it sits and
 * whether it draws over what is behind it.
 *
 * The depth is OpenTTD's own z-order, which the window manager already
 * maintains; nothing here decides which window is in front, it only reads the
 * order that exists. A window that is not opaque — one still being sized, or a
 * shaded title bar with nothing under it — does not occlude and does not take a
 * bite out of the hole.
 */
struct OverlayWindow {
	OverlayRect bounds;
	int32_t z = 0; ///< Higher is nearer the player.
	bool opaque = true; ///< Whether it covers what is behind it.
};

/**
 * @p from minus @p cut, as up to four disjoint rectangles.
 *
 * The pieces are cut in the order top, bottom, left, right, so the left and
 * right pieces are only as tall as the overlap: the four never share a pixel,
 * and their union is exactly the part of @p from that @p cut does not cover.
 */
inline std::vector<OverlayRect> SubtractRect(const OverlayRect &from, const OverlayRect &cut)
{
	std::vector<OverlayRect> pieces;
	if (from.IsEmpty()) return pieces;
	if (cut.IsEmpty()) {
		pieces.push_back(from);
		return pieces;
	}

	const int32_t left = std::max(from.left, cut.left);
	const int32_t top = std::max(from.top, cut.top);
	const int32_t right = std::min(from.left + from.width, cut.left + cut.width);
	const int32_t bottom = std::min(from.top + from.height, cut.top + cut.height);
	if (right <= left || bottom <= top) {
		/* They do not meet; nothing is taken away. */
		pieces.push_back(from);
		return pieces;
	}

	if (top > from.top) pieces.push_back(OverlayRect{from.left, from.top, from.width, top - from.top});
	if (bottom < from.top + from.height) pieces.push_back(OverlayRect{from.left, bottom, from.width, from.top + from.height - bottom});
	if (left > from.left) pieces.push_back(OverlayRect{from.left, top, left - from.left, bottom - top});
	if (right < from.left + from.width) pieces.push_back(OverlayRect{right, top, from.left + from.width - right, bottom - top});
	return pieces;
}

/**
 * The part of @p viewport that is still the 3D world after everything above it
 * has been drawn.
 *
 * A secondary viewport window, a toolbar or a dropdown over the main viewport
 * keeps its classic pixels: it is an ordinary opaque window, and the hole is
 * cut around it rather than through it. This is what lets an extra viewport
 * show live 2D content without clearing the 3D around it — the surrounding
 * pixels are never touched, because they are not part of any window's bounds.
 *
 * Only windows with a higher z than @p viewport_z take part. A window behind
 * the main viewport cannot hide it, whatever it overlaps.
 */
inline std::vector<OverlayRect> ComputeViewportHole(const OverlayRect &viewport, std::span<const OverlayWindow> windows, int32_t viewport_z)
{
	std::vector<OverlayRect> hole;
	if (viewport.IsEmpty()) return hole;
	hole.push_back(viewport);

	/* Front to back or back to front makes no difference to a subtraction, so
	 * the order the caller keeps its windows in is left alone. */
	for (const OverlayWindow &window : windows) {
		if (!window.opaque || window.z <= viewport_z || window.bounds.IsEmpty()) continue;
		std::vector<OverlayRect> remaining;
		for (const OverlayRect &piece : hole) {
			const std::vector<OverlayRect> cut = SubtractRect(piece, window.bounds);
			remaining.insert(remaining.end(), cut.begin(), cut.end());
		}
		hole.swap(remaining);
		if (hole.empty()) break;
	}
	return hole;
}

/** How many pixels @p rects hold, which is only their sum when they are disjoint. */
inline uint64_t TotalArea(std::span<const OverlayRect> rects)
{
	uint64_t area = 0;
	for (const OverlayRect &rect : rects) area += static_cast<uint64_t>(rect.width) * rect.height;
	return area;
}

/** Whether @p rects share no pixel. */
inline bool AreDisjointRects(std::span<const OverlayRect> rects)
{
	for (size_t a = 0; a < rects.size(); ++a) {
		for (size_t b = a + 1; b < rects.size(); ++b) {
			const OverlayRect &one = rects[a];
			const OverlayRect &two = rects[b];
			if (one.left < two.left + two.width && two.left < one.left + one.width && one.top < two.top + two.height && two.top < one.top + one.height) return false;
		}
	}
	return true;
}

}

#endif /* WORLD3D_BACKEND_VIEWPORT_HOLE_H */
