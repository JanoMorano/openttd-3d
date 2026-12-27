/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_palette_fixture.h OpenTTD's own palette animation, for the overlay tests (W05-005, W05-008). */

#ifndef WORLD3D_TESTS_PALETTE_FIXTURE_H
#define WORLD3D_TESTS_PALETTE_FIXTURE_H

#include "../gfx_type.h"

#include "../table/palettes.h"

#include <array>

namespace World3DTestPalette {

/* The animated block is exactly the region the game animates; if a cycle table
 * ever changes length, this fails here rather than writing past the block. */
static_assert(EPV_CYCLES_FIZZY_DRINK + EPV_CYCLES_OIL_REFINERY + 2 + EPV_CYCLES_LIGHTHOUSE + EPV_CYCLES_DARK_WATER + EPV_CYCLES_GLITTER_WATER / 3 == PALETTE_ANIM_SIZE);

/**
 * The 28 animated entries, laid out exactly as DoPaletteAnimations does: fizzy
 * drinks, the oil refinery, the two radio-tower colours, the lighthouse, dark
 * water and glittery water, from OpenTTD's own animation tables.
 */
inline std::array<Colour, PALETTE_ANIM_SIZE> AnimatedBlock(int counter)
{
	const auto extr = [counter](uint p, uint q) { return static_cast<uint>((static_cast<uint16_t>(counter * p) * q) >> 16); };
	const auto extr2 = [counter](uint p, uint q) { return static_cast<uint>((static_cast<uint16_t>(~counter * p) * q) >> 16); };

	const ExtraPaletteValues &ev = _extra_palette_values;
	std::array<Colour, PALETTE_ANIM_SIZE> block{};
	size_t at = 0;

	uint j = extr2(512, EPV_CYCLES_FIZZY_DRINK);
	for (uint i = 0; i != EPV_CYCLES_FIZZY_DRINK; i++) {
		block[at++] = ev.fizzy_drink[j];
		if (++j == EPV_CYCLES_FIZZY_DRINK) j = 0;
	}

	j = extr2(512, EPV_CYCLES_OIL_REFINERY);
	for (uint i = 0; i != EPV_CYCLES_OIL_REFINERY; i++) {
		block[at++] = ev.oil_refinery[j];
		if (++j == EPV_CYCLES_OIL_REFINERY) j = 0;
	}

	{
		uint8_t i = static_cast<uint8_t>((counter >> 1) & 0x7F);
		const auto blink = [](uint8_t value) -> uint8_t {
			if (value < 0x3f) return 255;
			if (value < 0x4A || value >= 0x75) return 128;
			return 20;
		};
		block[at++] = Colour(blink(i), 0, 0);
		i ^= 0x40;
		block[at++] = Colour(blink(i), 0, 0);
	}

	j = extr(256, EPV_CYCLES_LIGHTHOUSE);
	for (uint i = 0; i != EPV_CYCLES_LIGHTHOUSE; i++) {
		block[at++] = ev.lighthouse[j];
		if (++j == EPV_CYCLES_LIGHTHOUSE) j = 0;
	}

	j = extr(320, EPV_CYCLES_DARK_WATER);
	for (uint i = 0; i != EPV_CYCLES_DARK_WATER; i++) {
		block[at++] = ev.dark_water[j];
		if (++j == EPV_CYCLES_DARK_WATER) j = 0;
	}

	j = extr(128, EPV_CYCLES_GLITTER_WATER);
	for (uint i = 0; i != EPV_CYCLES_GLITTER_WATER / 3; i++) {
		block[at++] = ev.glitter_water[j];
		j += 3;
		if (j >= EPV_CYCLES_GLITTER_WATER) j -= EPV_CYCLES_GLITTER_WATER;
	}

	return block;
}

/** The DOS palette with @p counter's animation written into it. */
inline Palette AnimatedPalette(int counter)
{
	Palette palette = _palette;
	const std::array<Colour, PALETTE_ANIM_SIZE> block = AnimatedBlock(counter);
	for (size_t offset = 0; offset < block.size(); ++offset) palette.palette[PALETTE_ANIM_START + offset] = block[offset];
	palette.first_dirty = PALETTE_ANIM_START;
	palette.count_dirty = PALETTE_ANIM_SIZE;
	return palette;
}

}

#endif /* WORLD3D_TESTS_PALETTE_FIXTURE_H */
