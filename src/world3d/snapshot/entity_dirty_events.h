/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file entity_dirty_events.h Owned lifecycle invalidation and source observations. */

#ifndef WORLD3D_SNAPSHOT_ENTITY_DIRTY_EVENTS_H
#define WORLD3D_SNAPSHOT_ENTITY_DIRTY_EVENTS_H

#include "dirty_event.h"
#include "schema.h"
#include <array>
#include <map>
#include <optional>
#include <vector>

namespace World3D::Snapshot {

/** Axis-aligned bounds in exact source units; ends use64bits,not rendered pixels. */
struct SourceBounds {
	std::array<int64_t, 3> minimum{};
	std::array<int64_t, 3> maximum{};
	auto operator<=>(const SourceBounds &) const = default;
};

using EntityBounds = std::variant<TileDirtyRectangle, SourceBounds>;
enum class EntityEventKind : uint8_t { Created, Changed, Deleted };

struct EntityDirtyEvent {
	EntityEventKind kind;
	RenderObjectKey key;
	std::optional<EntityBounds> previous;
	std::optional<EntityBounds> current;
};

/** Native static identity state; no speculative mesh/asset bounds. */
struct StaticEntityState {
	uint32_t type_id = 0;
	uint32_t state = 0;
	uint8_t owner = 255;
	uint8_t orientation = 0;
	auto operator<=>(const StaticEntityState &) const = default;
};

struct EntityObservation {
	EntityBounds bounds;
	std::variant<StaticEntityState, VehicleRecord, EffectRecord> state;
};

using EntityIdentity = std::pair<RenderObjectCategory, uint32_t>;

/** Source-thread owned collector; a drain consumes one simulation-tick batch. */
class EntityDirtyEvents {
public:
	RenderObjectKey Create(RenderObjectCategory category, uint32_t id);
	void Observe(RenderObjectKey key, EntityObservation observation);
	void Delete(RenderObjectCategory category, uint32_t id);
	RenderObjectKey Key(RenderObjectCategory category, uint32_t id) const;
	std::map<EntityIdentity, uint64_t> Generations() const;
	std::vector<EntityDirtyEvent> Drain();

private:
	struct Entry { RenderObjectKey key; std::optional<EntityObservation> observation; };
	std::map<EntityIdentity, uint64_t> counters;
	std::map<EntityIdentity, Entry> live;
	std::map<RenderObjectKey, size_t> pending_index;
	std::vector<EntityDirtyEvent> pending;
};

/** Scalar native lifetime notifications; observer serializes them, no native reads. */
void NotifyEntityCreated(RenderObjectCategory category, uint32_t id);
void NotifyEntityDeleted(RenderObjectCategory category, uint32_t id);

} // namespace World3D::Snapshot

#endif /* WORLD3D_SNAPSHOT_ENTITY_DIRTY_EVENTS_H */
