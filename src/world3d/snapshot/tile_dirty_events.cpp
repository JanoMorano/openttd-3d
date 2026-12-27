/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file tile_dirty_events.cpp Exact expanded and clipped chunk-union collector. */

#include "tile_dirty_events.h"
#include <algorithm>

namespace World3D::Snapshot {

void TileDirtyEvents::Mark(TileDirtyRectangle rectangle, uint32_t map_width, uint32_t map_height)
{
	if (this->width != map_width || this->height != map_height) {
		this->Clear();
		this->width = map_width;
		this->height = map_height;
	}
	if (rectangle.width == 0 || rectangle.height == 0 || rectangle.x >= map_width || rectangle.y >= map_height) return;

	const uint32_t begin_x = rectangle.x == 0 ? 0 : rectangle.x - 1;
	const uint32_t begin_y = rectangle.y == 0 ? 0 : rectangle.y - 1;
	const uint32_t end_x = std::min<uint64_t>(map_width, uint64_t{rectangle.x} + rectangle.width + 1);
	const uint32_t end_y = std::min<uint64_t>(map_height, uint64_t{rectangle.y} + rectangle.height + 1);
	for (uint32_t x = begin_x / 16; x <= (end_x - 1) / 16; ++x) {
		for (uint32_t y = begin_y / 16; y <= (end_y - 1) / 16; ++y) this->pending.insert({x, y});
	}
}

std::vector<WorldDirtyEvent> TileDirtyEvents::Drain()
{
	std::vector<WorldDirtyEvent> result;
	const DirtyCategory categories[] = {DirtyCategory::Terrain, DirtyCategory::Surface,
		DirtyCategory::Infrastructure, DirtyCategory::Structure, DirtyCategory::Vegetation, DirtyCategory::Device};
	result.reserve(this->pending.size() * 6);
	for (const auto &chunk : this->pending) {
		const uint32_t x = chunk.x * 16;
		const uint32_t y = chunk.y * 16;
		const TileDirtyRectangle rectangle{x, y, std::min<uint32_t>(16, this->width - x), std::min<uint32_t>(16, this->height - y)};
		for (const auto category : categories) result.push_back({category, rectangle});
	}
	this->pending.clear();
	return result;
}

void TileDirtyEvents::Clear()
{
	this->pending.clear();
	this->width = this->height = 0;
}

} // namespace World3D::Snapshot
