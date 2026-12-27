/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world_screenshot.h Capturing the composed frame (W05-016). */

#ifndef WORLD3D_BACKEND_WORLD_SCREENSHOT_H
#define WORLD3D_BACKEND_WORLD_SCREENSHOT_H

#include "cursor_overlay.h"
#include "frame_plan.h"
#include "gui_composite.h"
#include "overlay_buffer.h"
#include "result.h"

#include "../../core/format.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace World3D::Backend {

/** What a capture contains. */
enum class ScreenshotContent : uint8_t {
	Composed, ///< The world with the GUI over it, as the player sees it.
	WorldOnly, ///< The world alone, for looking at the renderer.
};

/** Stable identifier of a content kind. */
constexpr std::string_view ScreenshotContentName(ScreenshotContent content)
{
	return content == ScreenshotContent::WorldOnly ? "world-only" : "composed";
}

/** Which pass a capture was taken after. */
enum class CapturePoint : uint8_t {
	AfterGui, ///< Before the cursor was drawn: what a screenshot normally is.
	AfterCursor, ///< With the cursor in it, when one was asked for.
};

/** What is being asked for. */
struct ScreenshotOrder {
	ScreenshotContent content = ScreenshotContent::Composed; ///< The GUI is in it by default.
	bool include_cursor = false; ///< The cursor is not, by default.
};

/** A captured image. */
struct Screenshot {
	uint32_t width = 0; ///< In device pixels: a 2x display gives a 2x image.
	uint32_t height = 0;
	uint32_t logical_width = 0; ///< What the window called itself, for the metadata.
	uint32_t logical_height = 0;
	ScreenshotContent content = ScreenshotContent::Composed;
	CapturePoint point = CapturePoint::AfterGui;
	std::vector<uint8_t> pixels; ///< RGBA8, sRGB, opaque.

	/** The colour space the file records. Everything here is sRGB. */
	static constexpr std::string_view ColourSpace() { return "sRGB"; }

	/** One line of metadata, as a PNG comment would carry it. */
	std::string Describe() const
	{
		return fmt::format("{}x{} device pixels of a {}x{} window, {}, {}, captured {}",
			this->width, this->height, this->logical_width, this->logical_height,
			ScreenshotContentName(this->content), ColourSpace(),
			this->point == CapturePoint::AfterCursor ? "after the cursor" : "before the cursor");
	}
};

/**
 * Takes screenshots of the composed frame.
 *
 * **A capture is the frame the player saw**, which is the world with the GUI
 * composited over it — not the world with the GUI pasted on afterwards, and not
 * the GUI alone. The composite is the one from W05-007, so what lands in the
 * file is what the compositor produced, tolerance and all.
 *
 * **It is taken before the cursor** unless a cursor was asked for. A screenshot
 * of a game is of the game; the pointer happened to be somewhere.
 *
 * **Nothing is read back unless something asked.** A readback stalls the
 * pipeline waiting for the GPU, and doing it every frame to have an image ready
 * in case one is wanted would cost every player frames for the few who press
 * the key. The service therefore does nothing at all on a frame with no order,
 * and the test counts that over a thousand of them.
 *
 * The image is in device pixels: a 2x display gives a 2x image, because
 * downsampling it to the logical size would throw away exactly what the player
 * is looking at. The logical size is kept in the metadata for whoever needs it.
 */
class ScreenshotService {
public:
	/** Asks for a capture on the next frame. */
	void Order(const ScreenshotOrder &order)
	{
		this->pending = order;
		this->has_pending = true;
		++this->ordered;
	}

	/** Whether a capture is waiting to be taken. */
	bool HasPending() const { return this->has_pending; }

	/** How many orders were placed, and how many frames read anything back. */
	uint64_t Ordered() const { return this->ordered; }
	uint64_t Readbacks() const { return this->readbacks; }
	uint64_t Frames() const { return this->frames; }

	/**
	 * Runs one frame. Returns the capture if one was ordered, and nothing at
	 * all otherwise — including no readback.
	 */
	Result<std::optional<Screenshot>> Frame(std::span<const uint8_t> world, const OverlayBuffer &overlay, const CursorState &cursor, const SurfaceExtent &extent)
	{
		++this->frames;
		if (!this->has_pending) return std::optional<Screenshot>{};

		const ScreenshotOrder order = this->pending;
		this->has_pending = false;

		if (!overlay.IsAllocated()) return Error(ErrorCategory::Internal, "there is no overlay to capture");
		if (overlay.Width() != extent.drawable_width || overlay.Height() != extent.drawable_height) {
			return Error(ErrorCategory::InvalidData, fmt::format("a {}x{} overlay does not match a {}x{} drawable", overlay.Width(), overlay.Height(), extent.drawable_width, extent.drawable_height));
		}
		if (world.size() != overlay.Size()) {
			return Error(ErrorCategory::InvalidData, fmt::format("the world ({} bytes) is not the overlay's {}", world.size(), overlay.Size()));
		}

		Screenshot shot;
		shot.width = extent.drawable_width;
		shot.height = extent.drawable_height;
		shot.logical_width = extent.logical_width;
		shot.logical_height = extent.logical_height;
		shot.content = order.content;
		shot.point = CursorInCapture(CaptureRequest{order.include_cursor}, cursor) ? CapturePoint::AfterCursor : CapturePoint::AfterGui;
		shot.pixels.resize(world.size());

		if (order.content == ScreenshotContent::WorldOnly) {
			/* The world as the renderer produced it, opaque, with no GUI over
			 * it — the debug capture, not what the player saw. */
			std::copy(world.begin(), world.end(), shot.pixels.begin());
			for (size_t at = 3; at < shot.pixels.size(); at += OVERLAY_BYTES_PER_PIXEL) shot.pixels[at] = 0xFF;
		} else {
			const Status composited = CompositeOverlayOver(world, overlay, shot.pixels);
			if (!composited) return composited.GetError();
		}

		++this->readbacks;
		return std::optional<Screenshot>{std::move(shot)};
	}

private:
	ScreenshotOrder pending;
	bool has_pending = false;
	uint64_t ordered = 0;
	uint64_t readbacks = 0;
	uint64_t frames = 0;
};

}

#endif /* WORLD3D_BACKEND_WORLD_SCREENSHOT_H */
