/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it under the GNU General
 * Public License, version 2. See https://www.gnu.org/licenses/old-licenses/gpl-2.0.
 */

/** @file world_source.h Read-only source seam returning owned neutral domain values. */

#ifndef WORLD3D_SNAPSHOT_WORLD_SOURCE_H
#define WORLD3D_SNAPSHOT_WORLD_SOURCE_H

#include "schema.h"
#include <vector>
#include <optional>

namespace World3D::Snapshot {

/** Chunk indices,not tile coordinates; a chunk core is16x16tiles. */
struct ChunkAddress {
	uint32_t x = 0;
	uint32_t y = 0;
	auto operator<=>(const ChunkAddress &) const = default;
};

/** Owned source values for static domains; publication makes them const in W07-011. */
struct ChunkSnapshot {
	std::vector<TerrainRecord> terrain;
	std::vector<InfrastructureRecord> infrastructure;
	std::vector<StructureRecord> structures;
	std::vector<VegetationRecord> vegetation;
	std::vector<DeviceRecord> devices;
};

struct EntitySnapshot {
	std::vector<VehicleRecord> vehicles;
	std::vector<EffectRecord> effects;
};

/**
 * Read on the source's authoritative thread; no borrowed live data escapes.
 * ReadChunk addresses a16x16core plus the normative one-tile read-only apron,
 * clipped to source dimensions. Source extraction belongs to W07-005.
 * Revision is the source's monotonic version,not a frame counter. Coherent
 * tick construction and immutable cross-thread publication belong to010/011.
 */
class WorldSource {
public:
	virtual ~WorldSource() = default;
	virtual uint32_t Width() const = 0;
	virtual uint32_t Height() const = 0;
	virtual uint64_t Revision() const = 0;
	virtual ChunkSnapshot ReadChunk(ChunkAddress address) const = 0;
	virtual EntitySnapshot ReadEntities() const = 0;
	virtual std::optional<GrassSpriteSource> ReadGrassSpriteSource() const { return {}; }
};

} // namespace World3D::Snapshot

#endif /* WORLD3D_SNAPSHOT_WORLD_SOURCE_H */
