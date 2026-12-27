/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file coordinates.h Logical, drawable and overlay coordinates (W05-015). */

#ifndef WORLD3D_BACKEND_COORDINATES_H
#define WORLD3D_BACKEND_COORDINATES_H

#include "backend.h"
#include "palette_overlay.h"
#include "result.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <optional>

namespace World3D::Backend {

/** A point in the window's own coordinates, where the GUI is laid out. */
struct LogicalPoint {
	double x = 0.0;
	double y = 0.0;
};

/** A point in device pixels, where the overlay and the world are drawn. */
struct DrawablePoint {
	int32_t x = 0;
	int32_t y = 0;

	constexpr bool operator==(const DrawablePoint &) const = default;
};

/**
 * There are two rules here, and they are different on purpose.
 *
 * A **point** — where the pointer is — converts to the nearest device pixel,
 * with exact halves going to the larger coordinate. That is W02-012's rule, and
 * every pointer in the program has to use it or a click lands somewhere other
 * than the crosshair the player aimed with.
 *
 * A **rectangle** — a dirty region, a window's bounds — converts by flooring
 * its near edge and ceiling its far edge, so the device rectangle covers every
 * pixel the logical one touches even partly. Rounding a rectangle's edges to
 * the nearest pixel would leave a seam of stale pixels along one side at 1.5x,
 * which is exactly where fractional scales hurt.
 *
 * Both keep rectangles half-open: a pixel belongs to a rectangle when
 * left <= x < left + width. Adjacent logical rectangles therefore never leave a
 * device pixel uncovered between them. At a fractional scale two neighbours may
 * both claim the pixel they share, which is the price of covering: an overlap
 * costs one pixel uploaded twice and the uploader merges it away, while a gap
 * would leave a seam of stale pixels down the screen. At integer scales there
 * is no overlap at all.
 */

/** The device pixel a logical coordinate falls on, on one axis. */
inline int32_t LogicalPointToDrawable(double coordinate, uint32_t logical_extent, uint32_t drawable_extent)
{
	if (logical_extent == 0 || drawable_extent == 0) return 0;
	if (!std::isfinite(coordinate) || coordinate <= 0.0) return 0;
	if (coordinate >= logical_extent) return static_cast<int32_t>(drawable_extent) - 1;
	const double scaled = coordinate * drawable_extent / logical_extent;
	const int64_t rounded = static_cast<int64_t>(std::floor(scaled + 0.5));
	return static_cast<int32_t>(std::min<int64_t>(rounded, static_cast<int64_t>(drawable_extent) - 1));
}

/** The logical coordinate a device pixel's own position corresponds to. */
inline double DrawablePointToLogical(int32_t pixel, uint32_t logical_extent, uint32_t drawable_extent)
{
	if (drawable_extent == 0) return 0.0;
	return static_cast<double>(pixel) * logical_extent / drawable_extent;
}

/** A logical length as a device length, rounded to the nearest pixel. */
inline int32_t LogicalLengthToDrawable(double length, uint32_t logical_extent, uint32_t drawable_extent)
{
	if (logical_extent == 0) return static_cast<int32_t>(length);
	return static_cast<int32_t>(std::floor(length * drawable_extent / logical_extent + 0.5));
}

/** A logical point as a device point. */
inline DrawablePoint ToDrawable(const LogicalPoint &point, const SurfaceExtent &extent)
{
	return DrawablePoint{
		LogicalPointToDrawable(point.x, extent.logical_width, extent.drawable_width),
		LogicalPointToDrawable(point.y, extent.logical_height, extent.drawable_height),
	};
}

/** A device point back in logical coordinates. */
inline LogicalPoint ToLogical(const DrawablePoint &point, const SurfaceExtent &extent)
{
	return LogicalPoint{
		DrawablePointToLogical(point.x, extent.logical_width, extent.drawable_width),
		DrawablePointToLogical(point.y, extent.logical_height, extent.drawable_height),
	};
}

/** Cocoa's GUI canvas may be logical pixels even on a HiDPI drawable. */
inline std::optional<SurfaceExtent> GuiCanvasCoordinates(const SurfaceExtent &native, uint32_t width, uint32_t height)
{
	if (!native.IsValid() || !((width == native.logical_width && height == native.logical_height) ||
		(width == native.drawable_width && height == native.drawable_height))) return std::nullopt;
	return SurfaceExtent{native.logical_width, native.logical_height, width, height};
}

/** Canvas rectangle back to logical units, covering both rounded edges. */
inline OverlayRect ToLogicalRect(const OverlayRect &rect, const SurfaceExtent &canvas)
{
	if (rect.IsEmpty() || !canvas.IsValid()) return {};
	const auto first = ToLogical({rect.left, rect.top}, canvas);
	const auto last = ToLogical({rect.left + rect.width, rect.top + rect.height}, canvas);
	const int32_t left = int32_t(std::floor(first.x)), top = int32_t(std::floor(first.y));
	return {left, top, int32_t(std::ceil(last.x)) - left, int32_t(std::ceil(last.y)) - top};
}

/** A logical rectangle as the device rectangle covering every pixel it touches. */
inline OverlayRect ToDrawableRect(const OverlayRect &rect, const SurfaceExtent &extent)
{
	if (rect.IsEmpty() || extent.logical_width == 0 || extent.logical_height == 0) return OverlayRect{};
	const double scale_x = static_cast<double>(extent.drawable_width) / extent.logical_width;
	const double scale_y = static_cast<double>(extent.drawable_height) / extent.logical_height;
	const int32_t left = static_cast<int32_t>(std::floor(rect.left * scale_x));
	const int32_t top = static_cast<int32_t>(std::floor(rect.top * scale_y));
	const int32_t right = static_cast<int32_t>(std::ceil((rect.left + rect.width) * scale_x));
	const int32_t bottom = static_cast<int32_t>(std::ceil((rect.top + rect.height) * scale_y));
	return OverlayRect{left, top, right - left, bottom - top};
}

/** @p rect clipped to the drawable, half-open. */
inline OverlayRect ClampToDrawable(const OverlayRect &rect, const SurfaceExtent &extent)
{
	if (rect.IsEmpty()) return OverlayRect{};
	const int32_t left = std::max<int32_t>(rect.left, 0);
	const int32_t top = std::max<int32_t>(rect.top, 0);
	const int32_t right = std::min<int32_t>(rect.left + rect.width, static_cast<int32_t>(extent.drawable_width));
	const int32_t bottom = std::min<int32_t>(rect.top + rect.height, static_cast<int32_t>(extent.drawable_height));
	if (right <= left || bottom <= top) return OverlayRect{};
	return OverlayRect{left, top, right - left, bottom - top};
}

/** Whether @p point is inside the drawable at all. */
inline bool IsOnDrawable(const DrawablePoint &point, const SurfaceExtent &extent)
{
	return point.x >= 0 && point.y >= 0 && point.x < static_cast<int32_t>(extent.drawable_width) && point.y < static_cast<int32_t>(extent.drawable_height);
}

}

#endif /* WORLD3D_BACKEND_COORDINATES_H */
