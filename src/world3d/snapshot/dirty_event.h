/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file dirty_event.h Owned invalidation values; producers and tick batching are separate. */

#ifndef WORLD3D_SNAPSHOT_DIRTY_EVENT_H
#define WORLD3D_SNAPSHOT_DIRTY_EVENT_H

#include "object_key.h"
#include <variant>

namespace World3D::Snapshot {

enum class DirtyCategory : uint8_t {
	Terrain, Surface, Infrastructure, Structure, Vegetation, Device, Vehicle, Presentation,
};

/** Origin and tile counts,not inclusive end coordinates. Expansion/clipping belongs to007. */
struct TileDirtyRectangle {
	uint32_t x = 0;
	uint32_t y = 0;
	uint32_t width = 0;
	uint32_t height = 0;
};

/** Initialize with an explicit category and target; neither alternative borrows simulation data. */
struct WorldDirtyEvent {
	DirtyCategory category;
	std::variant<TileDirtyRectangle, RenderObjectKey> target;
};

} // namespace World3D::Snapshot

#endif /* WORLD3D_SNAPSHOT_DIRTY_EVENT_H */
