/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file model.h Renderer-neutral voxel-world data structures. */

#ifndef WORLD3D_MODEL_H
#define WORLD3D_MODEL_H

#include "math/types.h"
#include <chrono>

namespace World3D {

enum class TileKind : uint8_t { Clear, Water, Road, Railway, Other };

enum class StructureKind : uint8_t {
	None,
	Station,
	Airport,
	House,
	Industry,
	Object,
	RailDepot,
	RoadDepot,
	TunnelPortal,
};

/** Values use the OpenTTD Slope bit layout, but do not expose simulation types. */
struct TileSample {
	uint32_t x = 0;
	uint32_t y = 0;
	uint8_t base_height = 0;
	uint8_t slope = 0;
	TileKind kind = TileKind::Other;
	uint8_t road_bits = 0;
	uint8_t rail_bits = 0;
	bool has_foundation = false;
	uint8_t surface_base_height = 0;
	uint8_t surface_slope = 0;
	bool has_bridge = false;
	bool bridge_ramp = false;
	uint8_t bridge_axis = 0;
	uint8_t bridge_height = 0;
	uint8_t bridge_transport = 0;
	StructureKind structure = StructureKind::None;
	uint32_t logical_id = 0;
	uint32_t type_id = 0;
	uint8_t orientation = 0;
	uint8_t footprint_x = 1;
	uint8_t footprint_y = 1;
	uint8_t construction_state = 0;
	uint8_t tree_count = 0;
	uint8_t field_type = 0;
	uint8_t fence_edges = 0;
	bool coast = false;
	uint8_t signal_bits = 0;
	uint8_t signal_states = 0;
	bool crossing = false;
	bool crossing_barred = false;
	uint16_t industry_gfx = UINT16_MAX;
	uint8_t animation_frame = 0, random_colour = 0;
	uint8_t owner = 255;
};

struct Vertex { Vec3 position; Vec3 colour; };
struct Mesh { std::vector<Vertex> vertices; };

struct Instance {
	Vec3 position;
	Vec3 scale{1.0f, 1.0f, 1.0f};
	Vec3 colour;
};

struct MovingObjectSample {
	uint32_t id = 0;
	Vec3 position;
	uint8_t direction = 0;
};

struct ChunkPosition {
	int x = 0;
	int y = 0;
	auto operator<=>(const ChunkPosition &) const = default;
};

struct ChunkMesh {
	ChunkPosition position;
	uint64_t content_hash = 0;
	Mesh mesh;
	std::vector<Instance> instances;
};
struct SceneSnapshot {
	uint64_t revision = 0;
	std::vector<ChunkMesh> chunks;
	std::vector<MovingObjectSample> previous_moving;
	std::vector<MovingObjectSample> current_moving;
	std::chrono::steady_clock::time_point motion_tick_time{};
};

} // namespace World3D

#endif /* WORLD3D_MODEL_H */
