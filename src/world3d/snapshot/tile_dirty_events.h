/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file tile_dirty_events.h Owned static invalidation batches for the tick-bound consumer. */

#ifndef WORLD3D_SNAPSHOT_TILE_DIRTY_EVENTS_H
#define WORLD3D_SNAPSHOT_TILE_DIRTY_EVENTS_H

#include "dirty_event.h"
#include "world_source.h"
#include <set>

namespace World3D::Snapshot {

/** Caller-thread collector; runtime access is serialized by the world mutex. */
class TileDirtyEvents {
public:
	void Mark(TileDirtyRectangle rectangle, uint32_t map_width, uint32_t map_height);
	/** Consume one batch in chunk x/y/category order. W07-010 calls this after a tick. */
	std::vector<WorldDirtyEvent> Drain();
	void Clear();

private:
	uint32_t width = 0;
	uint32_t height = 0;
	std::set<ChunkAddress> pending;
};

} // namespace World3D::Snapshot

namespace World3D {

/** Source-side owned batch; consuming this does not clear the legacy renderer cache. */
std::vector<Snapshot::WorldDirtyEvent> DrainTileDirtyEvents();

} // namespace World3D

#endif /* WORLD3D_SNAPSHOT_TILE_DIRTY_EVENTS_H */
