/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file palette_animation.h Keeping palette animation alive under World3D (W05-008). */

#ifndef WORLD3D_BACKEND_PALETTE_ANIMATION_H
#define WORLD3D_BACKEND_PALETTE_ANIMATION_H

#include "overlay_uploader.h"
#include "palette_overlay.h"
#include "result.h"

#include "../../core/format.hpp"

#include <cstdint>
#include <span>
#include <vector>

namespace World3D::Backend {

/**
 * Where on the overlay the animated palette indices are.
 *
 * The classic path animates by rewriting the hardware palette: the pixels never
 * move, and every pixel drawn in an animated index changes colour for free. An
 * RGBA overlay has no palette to rewrite, so those pixels have to be converted
 * again — but only those. This map records which parts of the overlay hold
 * them, so a tick of animation costs the water and the blinking towers rather
 * than the whole screen.
 *
 * The resolution is a cell, not a pixel. A per-pixel map would be exact and
 * useless: the upload works in rectangles, and a rectangle around scattered
 * pixels is the cell anyway.
 */
class AnimatedRegionMap {
public:
	/** The side of one cell, in pixels. */
	static constexpr int32_t CELL = 32;

	/** Sizes the map to an overlay and forgets what it held. */
	Status Resize(uint32_t width, uint32_t height)
	{
		if (width == 0 || height == 0) return Failure(ErrorCategory::InvalidData, "an animated-region map needs an area");
		this->width = width;
		this->height = height;
		this->columns = (width + CELL - 1) / CELL;
		this->rows = (height + CELL - 1) / CELL;
		this->cells.assign(static_cast<size_t>(this->columns) * this->rows, 0);
		return Status::Ok();
	}

	/** Forgets every cell, keeping the size. */
	void Clear() { std::fill(this->cells.begin(), this->cells.end(), static_cast<uint8_t>(0)); }

	/** Records that the pixel at @p x, @p y is drawn in an animated index. */
	void Observe(uint32_t x, uint32_t y)
	{
		if (x >= this->width || y >= this->height) return;
		this->cells[static_cast<size_t>(y / CELL) * this->columns + (x / CELL)] = 1;
	}

	/** How many cells hold at least one animated pixel. */
	uint64_t AnimatedCells() const
	{
		uint64_t count = 0;
		for (uint8_t cell : this->cells) count += cell;
		return count;
	}

	/** Whether any pixel of the overlay is animated at all. */
	bool IsEmpty() const { return this->AnimatedCells() == 0; }

	/** The cells that hold animated pixels, clipped to the overlay. */
	std::vector<OverlayRect> Regions() const
	{
		std::vector<OverlayRect> regions;
		for (uint32_t row = 0; row < this->rows; ++row) {
			for (uint32_t column = 0; column < this->columns; ++column) {
				if (this->cells[static_cast<size_t>(row) * this->columns + column] == 0) continue;
				const int32_t left = static_cast<int32_t>(column) * CELL;
				const int32_t top = static_cast<int32_t>(row) * CELL;
				const int32_t right = std::min<int32_t>(left + CELL, static_cast<int32_t>(this->width));
				const int32_t bottom = std::min<int32_t>(top + CELL, static_cast<int32_t>(this->height));
				regions.push_back(OverlayRect{left, top, right - left, bottom - top});
			}
		}
		return regions;
	}

private:
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t columns = 0;
	uint32_t rows = 0;
	std::vector<uint8_t> cells;
};

/**
 * Records which cells of @p source are drawn in an animated index.
 *
 * Pixels inside @p suppressed are skipped: they are the transparent viewport,
 * and their palette index never reaches the screen.
 */
inline Status ScanAnimatedIndices(const PalettedSource &source, std::span<const OverlayRect> suppressed, AnimatedRegionMap &map)
{
	if (!source.IsValid()) return Failure(ErrorCategory::InvalidData, "the paletted source needs pixels, an area and a pitch of at least its width");
	const Status sized = map.Resize(source.width, source.height);
	if (!sized) return sized;

	for (uint32_t y = 0; y < source.height; ++y) {
		const uint8_t *row = source.pixels + static_cast<size_t>(y) * source.pitch;
		for (uint32_t x = 0; x < source.width; ++x) {
			if (!OverlayPalette::IsAnimated(row[x])) continue;
			bool hidden = false;
			for (const OverlayRect &rect : suppressed) {
				if (rect.Contains(static_cast<int32_t>(x), static_cast<int32_t>(y))) {
					hidden = true;
					break;
				}
			}
			if (!hidden) map.Observe(x, y);
		}
	}
	return Status::Ok();
}

/**
 * Turns a palette that moved into the overlay regions that have to be uploaded
 * again.
 *
 * The cadence is the game's, not this class's: it follows the palette's own
 * revision, which advances when OpenTTD's animation writes a colour that is
 * actually different. A tick that rewrites the colours already there moves
 * nothing, exactly as it changes nothing on the classic path.
 *
 * A frame in which only the world moved invalidates nothing at all. That is the
 * whole point of asking the palette rather than the clock.
 */
class PaletteAnimationController {
public:
	/**
	 * Marks what @p palette's current state requires on @p uploader, given the
	 * animated pixels @p map found. Returns how many regions were marked.
	 */
	uint64_t Frame(const OverlayPalette &palette, const AnimatedRegionMap &map, OverlayUploader &uploader)
	{
		++this->frames;
		const uint64_t revision = palette.Revision();
		if (revision == this->last_revision) return 0;
		this->last_revision = revision;
		++this->palette_changes;

		if (map.IsEmpty()) return 0;
		const std::vector<OverlayRect> regions = map.Regions();
		for (const OverlayRect &region : regions) uploader.MarkDirty(region);
		this->invalidations += regions.size();
		++this->animating_frames;
		return regions.size();
	}

	/**
	 * Accepts @p palette's state without invalidating anything, for the frame
	 * that converted the whole overlay anyway.
	 */
	void Accept(const OverlayPalette &palette) { this->last_revision = palette.Revision(); }

	uint64_t Frames() const { return this->frames; }
	uint64_t PaletteChanges() const { return this->palette_changes; }
	uint64_t AnimatingFrames() const { return this->animating_frames; }
	uint64_t Invalidations() const { return this->invalidations; }

	/** One line for a support dump. */
	std::string Describe() const
	{
		return fmt::format("{} frames, {} palette changes, {} of them animating, {} regions invalidated", this->frames, this->palette_changes, this->animating_frames, this->invalidations);
	}

private:
	uint64_t last_revision = 0;
	uint64_t frames = 0;
	uint64_t palette_changes = 0;
	uint64_t animating_frames = 0;
	uint64_t invalidations = 0;
};

}

#endif /* WORLD3D_BACKEND_PALETTE_ANIMATION_H */
