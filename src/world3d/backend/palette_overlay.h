/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file palette_overlay.h Paletted GUI pixels to premultiplied RGBA overlay (W05-005). */

#ifndef WORLD3D_BACKEND_PALETTE_OVERLAY_H
#define WORLD3D_BACKEND_PALETTE_OVERLAY_H

#include "overlay_buffer.h"
#include "result.h"

#include "../../core/format.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace World3D::Backend {

/** How many entries a GUI palette has. */
inline constexpr size_t OVERLAY_PALETTE_ENTRIES = 256;

/* The animated region, mirroring PALETTE_ANIM_START and PALETTE_ANIM_SIZE.
 * They are repeated rather than included because this header knows nothing of
 * OpenTTD's types; the adapter that feeds it asserts the two agree. */
inline constexpr uint8_t PALETTE_ANIMATION_FIRST = 227;
inline constexpr uint8_t PALETTE_ANIMATION_COUNT = 28;

/** One palette entry: a colour with no alpha of its own. */
struct OverlayColour {
	uint8_t r = 0;
	uint8_t g = 0;
	uint8_t b = 0;

	constexpr bool operator==(const OverlayColour &) const = default;
};

/**
 * The 256 colours the paletted GUI is drawn in.
 *
 * The palette is held by value and carries a revision that advances only when
 * an entry actually changes. That distinction is the whole point: palette
 * animation rewrites 28 entries every tick, but a tick that happens to write
 * the colours already there must not make the uploader believe the overlay
 * changed.
 */
class OverlayPalette {
public:
	/** The colour of @p index. */
	const OverlayColour &Entry(uint8_t index) const { return this->entries[index]; }

	/** How often the palette has changed. */
	uint64_t Revision() const { return this->revision; }

	/** Sets one entry; a write of the colour already there is not a change. */
	void SetEntry(uint8_t index, OverlayColour colour)
	{
		if (this->entries[index] == colour) return;
		this->entries[index] = colour;
		++this->revision;
	}

	/**
	 * Sets @p colours at @p first, as OpenTTD's dirty range does. Returns
	 * whether the range fits; a range that runs past the end is a defect in
	 * the caller, not a reason to write somewhere else.
	 */
	Status SetRange(size_t first, std::span<const OverlayColour> colours)
	{
		if (first + colours.size() > OVERLAY_PALETTE_ENTRIES) {
			return Failure(ErrorCategory::InvalidData, fmt::format("a palette range of {} entries at {} runs past the {} a palette has", colours.size(), first, OVERLAY_PALETTE_ENTRIES));
		}
		bool changed = false;
		for (size_t offset = 0; offset < colours.size(); ++offset) {
			OverlayColour &entry = this->entries[first + offset];
			if (entry == colours[offset]) continue;
			entry = colours[offset];
			changed = true;
		}
		if (changed) ++this->revision;
		return Status::Ok();
	}

	/** Whether @p index is one the game animates. */
	static constexpr bool IsAnimated(uint8_t index)
	{
		return index >= PALETTE_ANIMATION_FIRST && index < PALETTE_ANIMATION_FIRST + PALETTE_ANIMATION_COUNT;
	}

	/** The entries, for a comparison or a dump. */
	std::span<const OverlayColour> Entries() const { return this->entries; }

private:
	std::array<OverlayColour, OVERLAY_PALETTE_ENTRIES> entries{};
	uint64_t revision = 0;
};

/**
 * A rectangle of the overlay, half-open: a pixel belongs to it when
 * left <= x < left + width and top <= y < top + height.
 */
struct OverlayRect {
	int32_t left = 0;
	int32_t top = 0;
	int32_t width = 0;
	int32_t height = 0;

	constexpr bool IsEmpty() const { return this->width <= 0 || this->height <= 0; }

	constexpr bool Contains(int32_t x, int32_t y) const
	{
		return !this->IsEmpty() && x >= this->left && x < this->left + this->width && y >= this->top && y < this->top + this->height;
	}
};

/** The paletted pixels OpenTTD drew: one byte per pixel, rows @p pitch apart. */
struct PalettedSource {
	const uint8_t *pixels = nullptr;
	uint32_t width = 0;
	uint32_t height = 0;
	size_t pitch = 0; ///< Bytes between rows; at least @a width.

	bool IsValid() const
	{
		return this->pixels != nullptr && this->width > 0 && this->height > 0 && this->pitch >= this->width;
	}
};

/** What one conversion did. */
struct OverlayConversion {
	uint64_t drawn = 0; ///< Pixels written as opaque GUI.
	uint64_t suppressed = 0; ///< Pixels written as a transparent hole.

	constexpr uint64_t Total() const { return this->drawn + this->suppressed; }
};

/** The four bytes of one overlay pixel, or an empty span when out of range. */
inline std::span<const uint8_t> OverlayPixel(const OverlayBuffer &buffer, uint32_t x, uint32_t y)
{
	if (x >= buffer.Width() || y >= buffer.Height()) return {};
	return buffer.Pixels().subspan(static_cast<size_t>(y) * buffer.Pitch() + static_cast<size_t>(x) * OVERLAY_BYTES_PER_PIXEL, OVERLAY_BYTES_PER_PIXEL);
}

/**
 * Writes @p source through @p palette into @p target, punching @p suppressed
 * out of it.
 *
 * Every drawn pixel gets alpha 255 — including index 0. Index 0 being
 * transparent is a convention of *sprites*, decided when a sprite is blitted;
 * by the time a colour has reached the screen buffer it is a colour like any
 * other, and honouring the sprite convention here would punch holes wherever
 * the GUI legitimately drew that colour.
 *
 * The suppressed rectangles are the eligible viewport: they become zero in all
 * four channels, which is transparent black in premultiplied alpha and thus the
 * identity of the compositor's blend, so the world behind shows through
 * unattenuated and without a colour fringe.
 *
 * The channels are written one byte at a time in R, G, B, A order rather than
 * through a packed 32-bit word, so the result does not depend on the host's
 * endianness the way OpenTTD's own Colour union does.
 */
inline Result<OverlayConversion> ConvertPalettedToOverlay(const PalettedSource &source, const OverlayPalette &palette, std::span<const OverlayRect> suppressed, OverlayBuffer &target)
{
	if (!source.IsValid()) {
		return Error(ErrorCategory::InvalidData, "the paletted source needs pixels, an area and a pitch of at least its width");
	}
	if (!target.IsAllocated()) {
		return Error(ErrorCategory::Internal, "the overlay buffer has no storage to convert into");
	}
	if (target.Width() != source.width || target.Height() != source.height) {
		return Error(ErrorCategory::InvalidData, fmt::format("a {}x{} source does not fit a {}x{} overlay", source.width, source.height, target.Width(), target.Height()));
	}

	uint8_t *const base = target.Pixels().data();
	const size_t pitch = target.Pitch();

	for (uint32_t y = 0; y < source.height; ++y) {
		const uint8_t *row = source.pixels + static_cast<size_t>(y) * source.pitch;
		uint8_t *destination = base + static_cast<size_t>(y) * pitch;
		for (uint32_t x = 0; x < source.width; ++x, destination += OVERLAY_BYTES_PER_PIXEL) {
			const OverlayColour &colour = palette.Entry(row[x]);
			destination[0] = colour.r;
			destination[1] = colour.g;
			destination[2] = colour.b;
			destination[3] = 0xFF;
		}
	}

	OverlayConversion conversion;
	for (const OverlayRect &rect : suppressed) {
		if (rect.IsEmpty()) continue;
		const int64_t x0 = std::max<int64_t>(rect.left, 0);
		const int64_t y0 = std::max<int64_t>(rect.top, 0);
		const int64_t x1 = std::min<int64_t>(static_cast<int64_t>(rect.left) + rect.width, source.width);
		const int64_t y1 = std::min<int64_t>(static_cast<int64_t>(rect.top) + rect.height, source.height);
		for (int64_t y = y0; y < y1; ++y) {
			uint8_t *destination = base + static_cast<size_t>(y) * pitch + static_cast<size_t>(x0) * OVERLAY_BYTES_PER_PIXEL;
			for (int64_t x = x0; x < x1; ++x, destination += OVERLAY_BYTES_PER_PIXEL) {
				/* Overlapping rectangles must not count the same pixel twice;
				 * a pixel already suppressed still carries alpha 0. */
				if (destination[3] != 0) ++conversion.suppressed;
				destination[0] = 0;
				destination[1] = 0;
				destination[2] = 0;
				destination[3] = 0;
			}
		}
	}
	conversion.drawn = static_cast<uint64_t>(source.width) * source.height - conversion.suppressed;
	return conversion;
}

}

#endif /* WORLD3D_BACKEND_PALETTE_OVERLAY_H */
