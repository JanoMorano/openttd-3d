/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file snapshot_builder.h Complete owned immutable world publications. */

#ifndef WORLD3D_SNAPSHOT_SNAPSHOT_BUILDER_H
#define WORLD3D_SNAPSHOT_SNAPSHOT_BUILDER_H

#include "world_source.h"
#include "entity_dirty_events.h"
#include "presentation_events.h"
#include "snapshot_timing.h"
#include <memory>
#include <span>
#include <thread>

namespace World3D::Snapshot {

template <typename Record> using ImmutableRecords = std::shared_ptr<const std::vector<Record>>;

struct ChunkDomains {
	ImmutableRecords<TerrainRecord> terrain;
	ImmutableRecords<InfrastructureRecord> infrastructure;
	ImmutableRecords<StructureRecord> structures;
	ImmutableRecords<VegetationRecord> vegetation;
	ImmutableRecords<DeviceRecord> devices;
	bool operator==(const ChunkDomains &) const = default;
};

using ChunkDomainsMap = std::map<ChunkAddress, ChunkDomains>;

struct WorldSnapshot {
	uint32_t schema_version = SchemaVersion;
	uint64_t revision = 0;
	uint64_t source_revision = 0;
	uint64_t world_epoch = 0;
	uint32_t width = 0, height = 0;
	SnapshotTiming timing;
	uint64_t build_ns = 0; ///< Builder-only duration,not native observer/settings capture or process CPU time.
	std::shared_ptr<const ChunkDomainsMap> chunks;
	ImmutableRecords<VehicleRecord> vehicles;
	ImmutableRecords<EffectRecord> effects;
	std::shared_ptr<const PresentationState> presentation;
	std::vector<WorldDirtyEvent> dirty_events;
	std::vector<EntityDirtyEvent> entity_events;
	uint64_t indexed_source_epoch = 0;
	std::shared_ptr<const GrassSpriteSource> grass_source;
};

/** Sole source owner calls after a settled authoritative tick; no frame captures. */
class SnapshotBuilder {
public:
	SnapshotBuilder() : source_thread(std::this_thread::get_id()) {}
	std::shared_ptr<const WorldSnapshot> BuildAfterTick(const WorldSource &source,
		std::span<const WorldDirtyEvent> dirty, std::span<const EntityDirtyEvent> entities,
		PresentationState presentation, uint64_t world_epoch, TickTiming timing = {}, uint64_t indexed_source_epoch = 0);

private:
	const std::thread::id source_thread;
	std::shared_ptr<const WorldSnapshot> current;
};

} // namespace World3D::Snapshot

#endif /* WORLD3D_SNAPSHOT_SNAPSHOT_BUILDER_H */
