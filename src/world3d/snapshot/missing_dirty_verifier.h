/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file missing_dirty_verifier.h One-chunk diagnostic scan over settled owned content. */
#ifndef WORLD3D_SNAPSHOT_MISSING_DIRTY_VERIFIER_H
#define WORLD3D_SNAPSHOT_MISSING_DIRTY_VERIFIER_H
#include "content_hash.h"

namespace World3D::Snapshot {
class MissingDirtyVerifier {
public:
	std::vector<WorldDirtyEvent> Scan(const WorldSource &source, const WorldSnapshot &root, uint64_t tick)
	{
		if (root.width == 0 || root.height == 0 || source.Width() != root.width || source.Height() != root.height) return {};
		if (this->epoch != root.world_epoch || this->width != root.width || this->height != root.height) {
			this->epoch = root.world_epoch; this->width = root.width; this->height = root.height;
			this->cursor = 0; this->last_tick.reset();
		}
		if (this->last_tick == tick) return {};
		this->last_tick = tick;
		const uint64_t columns = (uint64_t(root.width) + 15) / 16, rows = (uint64_t(root.height) + 15) / 16;
		this->cursor %= columns * rows;
		const ChunkAddress address{static_cast<uint32_t>(this->cursor / rows), static_cast<uint32_t>(this->cursor % rows)};
		++this->cursor;
		const auto actual = HashContent(source.ReadChunk(address)), cached = HashContent(root.chunks->at(address));
		const std::array categories{DirtyCategory::Terrain, DirtyCategory::Infrastructure, DirtyCategory::Structure, DirtyCategory::Vegetation, DirtyCategory::Device};
		const TileDirtyRectangle core{address.x * 16, address.y * 16, std::min(16U, root.width - address.x * 16), std::min(16U, root.height - address.y * 16)};
		std::vector<WorldDirtyEvent> repair;
		for (size_t i = 0; i < categories.size(); ++i) if (actual[i] != cached[i]) repair.push_back({categories[i], core});
		return repair;
	}
private:
	std::optional<uint64_t> last_tick;
	uint64_t epoch = 0, cursor = 0;
	uint32_t width = 0, height = 0;
};
} // namespace World3D::Snapshot
#endif /* WORLD3D_SNAPSHOT_MISSING_DIRTY_VERIFIER_H */
