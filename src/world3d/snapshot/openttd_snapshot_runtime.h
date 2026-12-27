/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file openttd_snapshot_runtime.h Native tick/map/house lifetime boundary. */

#ifndef WORLD3D_SNAPSHOT_OPENTTD_SNAPSHOT_RUNTIME_H
#define WORLD3D_SNAPSHOT_OPENTTD_SNAPSHOT_RUNTIME_H

#include "snapshot_builder.h"
#include <optional>

namespace World3D::Snapshot {

struct IndexedSourceStamp {
	uint64_t world_epoch = 0, graphics_epoch = 0, source_epoch = 0;
	bool graphics_ready = false;
	bool operator==(const IndexedSourceStamp &) const = default;
};
IndexedSourceStamp CurrentIndexedSourceStamp();
uint64_t BeginIndexedGraphicsReload();
bool CompleteIndexedGraphicsReload(uint64_t expected_graphics_epoch);
bool PublishIndexedPalette(IndexedSourceStamp expected, const std::array<uint8_t, 1024> &rgba);
std::optional<PaletteSample> ReadIndexedPalette(uint64_t expected_source_epoch);

/** Scalar notifications only; native source remains authoritative. */
void NotifySnapshotMapAllocated();
void NotifySnapshotHouseCreated(uint32_t tile);
void NotifySnapshotHouseDeleted(uint32_t tile);
void NotifySnapshotDepotCreated(uint32_t id);
void NotifySnapshotDepotDeleted(uint32_t id);
uint64_t CurrentDepotIncarnation(uint32_t id);
/** Current copied source lifetime; never reads native map/pool fields. */
RenderObjectKey CurrentSourceKey(RenderObjectCategory category,uint32_t id);

/** Called after state settles; modal publication is allowed only in post-generation scene preparation. */
std::shared_ptr<const WorldSnapshot> PublishAfterGameTick();
/** Owned const root; access serialized,old map roots rejected immediately on allocation. */
std::shared_ptr<const WorldSnapshot> LatestTickSnapshot();
/** Stop source observer before application shutdown cleans native pools. */
void StopTickSnapshotSource();

} // namespace World3D::Snapshot

#endif /* WORLD3D_SNAPSHOT_OPENTTD_SNAPSHOT_RUNTIME_H */
