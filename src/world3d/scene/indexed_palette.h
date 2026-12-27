/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file indexed_palette.h Pure ordinary indexed-part lookup from owned native inputs. */
#ifndef WORLD3D_SCENE_INDEXED_PALETTE_H
#define WORLD3D_SCENE_INDEXED_PALETTE_H

#include "../snapshot/schema.h"
#include "../backend/result.h"
#include <array>
#include <cstddef>
#include <cstdint>

namespace World3D::Scene {
struct IndexedPaletteLut {
	std::array<uint8_t, 1024> rgba{};
	uint64_t source_epoch = 0, palette_revision = 0, remap_revision = 0;
};

inline Backend::Result<IndexedPaletteLut> ResolveIndexedPalette(const Snapshot::PaletteSample &sample, const Snapshot::PartPaletteContext &context)
{
	switch (context.draw_mode) {
		case Snapshot::IndexedDrawMode::Normal:
		case Snapshot::IndexedDrawMode::ColourRemap: break;
		default: return Backend::Error(Backend::ErrorCategory::Unsupported, "unsupported indexed native draw mode");
	}
	if (sample.source_epoch == 0 || context.source_epoch == 0 || sample.source_epoch != context.source_epoch) {
		return Backend::Error(Backend::ErrorCategory::InvalidData, "unresolved or mismatched indexed palette source epoch");
	}
	IndexedPaletteLut lut;
	lut.source_epoch = sample.source_epoch;
	lut.palette_revision = sample.palette_revision;
	lut.remap_revision = context.remap_revision;
	for (std::size_t index = 0; index < 256; ++index) {
		const std::size_t remapped = context.draw_mode == Snapshot::IndexedDrawMode::Normal ? index : context.remap[index];
		if (index == 0 || remapped == 0) continue;
		for (std::size_t channel = 0; channel < 4; ++channel) lut.rgba[index * 4 + channel] = sample.rgba[remapped * 4 + channel];
	}
	return lut;
}
}
#endif /* WORLD3D_SCENE_INDEXED_PALETTE_H */
