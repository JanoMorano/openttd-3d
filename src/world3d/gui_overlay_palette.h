/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file gui_overlay_palette.h Feeds OpenTTD's live palette into the overlay converter (W05-005). */

#ifndef WORLD3D_GUI_OVERLAY_PALETTE_H
#define WORLD3D_GUI_OVERLAY_PALETTE_H

#include "backend/palette_overlay.h"

#include "../gfx_type.h"

namespace World3D {

/* The converter repeats the animated region rather than depending on
 * OpenTTD's headers; this is where the two are held to each other. */
static_assert(Backend::PALETTE_ANIMATION_FIRST == PALETTE_ANIM_START);
static_assert(Backend::PALETTE_ANIMATION_COUNT == PALETTE_ANIM_SIZE);
static_assert(Backend::OVERLAY_PALETTE_ENTRIES == sizeof(Palette::palette) / sizeof(Colour));

/** One OpenTTD colour as an overlay colour, dropping its alpha. */
inline Backend::OverlayColour OverlayColourOf(Colour colour)
{
	return Backend::OverlayColour{colour.r, colour.g, colour.b};
}

/** Copies all 256 entries of @p source into @p target. */
inline void LoadOverlayPalette(const Palette &source, Backend::OverlayPalette &target)
{
	for (size_t index = 0; index < Backend::OVERLAY_PALETTE_ENTRIES; ++index) {
		target.SetEntry(static_cast<uint8_t>(index), OverlayColourOf(source.palette[index]));
	}
}

/**
 * Copies only the range @p source marks dirty, which is what CopyPalette hands
 * a video driver: a tick of palette animation reports its 28 entries and
 * nothing else, so the overlay follows the animation without walking the whole
 * palette every frame.
 *
 * A palette with nothing dirty is not an error; it is the ordinary case of a
 * frame in which no colour moved.
 */
inline Backend::Status ApplyOverlayPaletteDirty(const Palette &source, Backend::OverlayPalette &target)
{
	if (source.count_dirty == 0) return Backend::Status::Ok();
	if (source.first_dirty < 0 || source.count_dirty < 0 || static_cast<size_t>(source.first_dirty) + static_cast<size_t>(source.count_dirty) > Backend::OVERLAY_PALETTE_ENTRIES) {
		return Backend::Failure(Backend::ErrorCategory::InvalidData, fmt::format("a dirty range of {} entries at {} is not inside the palette", source.count_dirty, source.first_dirty));
	}
	for (int offset = 0; offset < source.count_dirty; ++offset) {
		const size_t index = static_cast<size_t>(source.first_dirty) + static_cast<size_t>(offset);
		target.SetEntry(static_cast<uint8_t>(index), OverlayColourOf(source.palette[index]));
	}
	return Backend::Status::Ok();
}

}

#endif /* WORLD3D_GUI_OVERLAY_PALETTE_H */
