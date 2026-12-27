/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it under the GNU General
 * Public License, version 2. See https://www.gnu.org/licenses/old-licenses/gpl-2.0.
 */

/** @file schema.h Owned renderer-neutral domain values; no simulation or backend includes. */

#ifndef WORLD3D_SNAPSHOT_SCHEMA_H
#define WORLD3D_SNAPSHOT_SCHEMA_H

#include "object_key.h"
#include <array>
#include <string>
#include <memory>
#include <vector>
#include <tuple>

namespace World3D::Snapshot {

inline constexpr uint32_t SchemaVersion = 1;

/* Neutral names, not a promise that their ordinals match simulation enums. */
enum class TileClass : uint8_t {
	Clear, Railway, Road, House, Trees, Station, Water, Void, Industry, TunnelBridge, Object, Unknown = 255,
};
enum class GroundClass : uint8_t { Grass, Rough, Rocks, Fields, Desert, Unknown = 255 };
enum class TreeGroundClass : uint8_t { Grass, Rough, SnowOrDesert, Shore, RoughSnow, Unknown = 255 };
enum class WaterClass : uint8_t { Sea, Canal, River, Unknown = 255 };
enum class StructureClass : uint8_t {
	None, Station, Airport, House, Industry, Object, RailDepot, RoadDepot, TunnelPortal, ShipDepot, Lock, Unknown = 255,
};
enum class VehicleClass : uint8_t { Train, Road, Ship, Aircraft, Disaster, Unknown = 255 };
enum class Facing : uint8_t { N, NE, E, SE, S, SW, W, NW, Unknown = 255 };
enum class EffectClass : uint8_t {
	ChimneySmoke, SteamSmoke, DieselSmoke, ElectricSpark, CrashSmoke, ExplosionLarge,
	BreakdownSmoke, ExplosionSmall, Bulldozer, Bubble, BreakdownSmokeAircraft, CopperMineSmoke, Unknown = 255,
};

/** Complete owned native palette. Epoch0 means no resolved source sample. */
struct PaletteSample {
	std::array<uint8_t, 1024> rgba{};
	uint64_t source_epoch = 0, palette_revision = 0;
};

enum class IndexedDrawMode : uint8_t { Normal, ColourRemap, Unsupported };

/** Native owner resolves the mode and copies all remap bytes before publication. */
struct PartPaletteContext {
	RenderObjectKey key;
	uint32_t part_ordinal = 0, palette_id = 0;
	IndexedDrawMode draw_mode = IndexedDrawMode::Unsupported;
	std::array<uint8_t, 256> remap{};
	uint64_t source_epoch = 0, remap_revision = 0;
};

/** Shared native selection for flat full grass, not proof of pinned atlas compatibility. */
struct GrassSpriteSource {
	uint64_t source_epoch = 0, graphics_epoch = 0;
	uint32_t image = 0, local_id = 0, palette_id = 0;
	uint8_t climate = 0;
	IndexedDrawMode draw_mode = IndexedDrawMode::Unsupported;
	std::string origin_file;
	bool palette_remap = false;
	std::shared_ptr<const std::vector<uint8_t>> origin_bytes = {};
	bool operator==(const GrassSpriteSource &other) const
	{
		return std::tie(source_epoch, graphics_epoch, image, local_id, palette_id, climate, draw_mode, origin_file, palette_remap) ==
			std::tie(other.source_epoch, other.graphics_epoch, other.image, other.local_id, other.palette_id, other.climate, other.draw_mode, other.origin_file, other.palette_remap) &&
			(origin_bytes == other.origin_bytes || (origin_bytes && other.origin_bytes && *origin_bytes == *other.origin_bytes));
	}
};

/** Exact Vehicle x_pos/y_pos/z_pos source values; world conversion belongs to the adapter. */
struct SourcePosition {
	int32_t x = 0;
	int32_t y = 0;
	int32_t z = 0;
};

/** Tile topology and ground/water surface state. Irrelevant classifications stay Unknown. */
struct TerrainRecord {
	RenderObjectKey key;
	uint32_t x = 0;
	uint32_t y = 0;
	uint8_t base_height = 0;
	uint8_t slope = 0;
	TileClass tile_class = TileClass::Unknown;
	GroundClass ground = GroundClass::Unknown;
	uint8_t density = 0;
	bool snow = false;
	TreeGroundClass tree_ground = TreeGroundClass::Unknown;
	uint8_t tree_density = 0;
	WaterClass water = WaterClass::Unknown;
	bool coast = false;
	uint8_t field_type = 0; ///< Existing TileSample convention: 0 absent, source field type + 1 otherwise.
	uint16_t fence_styles = 0; ///< Three native bits per NE/SE/SW/NW field edge.
	uint8_t clear_variant = 0; ///< Copied native rough/rock drawing variant.
	bool desert_zone = false;
};

/** Owned native route endpoints/levels; portal and overhead layers are independent. */
struct RouteSpan {
	uint32_t start = UINT32_MAX, end = UINT32_MAX;
	uint16_t height = 0;
	uint8_t type = 255, direction = 255, transport = 255;
	uint8_t rail_type = 255, road_type = 63, tram_type = 63;
	uint8_t pillars = 0;
	bool tunnel = false, flat_ramp = false;
	auto operator<=>(const RouteSpan &) const = default;
};

struct InfrastructureRecord {
	RenderObjectKey key;
	uint32_t x = 0;
	uint32_t y = 0;
	uint8_t road_bits = 0;
	uint8_t rail_bits = 0;
	uint8_t road_type = 63; ///< OpenTTD invalid road type; valid ID0 is not an absence marker.
	uint8_t tram_type = 63;
	uint8_t rail_type = 255;
	bool has_foundation = false;
	uint8_t surface_base_height = 0;
	uint8_t surface_slope = 0;
	bool has_bridge = false;
	bool bridge_ramp = false;
	uint8_t bridge_axis = 255;
	uint16_t bridge_height = 0; ///< A bridge above terrain level255 is at source height256.
	uint8_t bridge_transport = 255;
	uint8_t fence_edges = 0;
	uint8_t road_connections = 0; ///< Independent native bits; road_bits remains the union for legacy consumers.
	uint8_t tram_connections = 0;
	uint8_t road_disallowed = 0;
	bool roadworks = false;
	uint8_t roadside = 0; ///< Native Roadside of a normal road tile; crossings keep it too.
	bool snow_or_desert = false; ///< Native ground of a road tile.
	RouteSpan portal, overhead;
};

/** Key refers to the authoritative root; adapters provide normalization and generation. */
struct StructureRecord {
	RenderObjectKey key;
	uint32_t x = 0;
	uint32_t y = 0;
	StructureClass kind = StructureClass::Unknown;
	uint32_t type_id = 0;
	uint8_t orientation = 255;
	uint8_t footprint_x = 1;
	uint8_t footprint_y = 1;
	uint8_t construction_state = 0;
	uint16_t industry_gfx = UINT16_MAX; ///< Native industry tile gfx, not industry type or orientation.
	uint8_t animation_frame = 0, random_colour = 0;
	uint8_t owner = 255; ///< Copied native tile owner; company palette comes from presentation.
};

struct VegetationRecord {
	RenderObjectKey key;
	uint32_t x = 0;
	uint32_t y = 0;
	uint8_t tree_count = 0;
	uint8_t tree_type = 255;
	uint8_t growth = 255;
};

struct DeviceRecord {
	RenderObjectKey key;
	uint32_t x = 0;
	uint32_t y = 0;
	uint8_t signal_bits = 0;
	uint8_t signal_states = 0;
	bool crossing = false;
	bool crossing_barred = false;
	uint32_t signal_types = 0; ///< Six native types, three bits per track.
	uint8_t signal_variants = 0; ///< One native variant bit per track.
	uint8_t reservations = 0; ///< Native TrackBits, not inferred occupancy.
	uint8_t owner = 255;
};

/** Rendering-relevant source state, not a Vehicle reference or a simulation authority. */
struct VehicleRecord {
	RenderObjectKey key;
	VehicleClass kind = VehicleClass::Unknown;
	uint8_t subtype = 0;
	SourcePosition position;
	Facing direction = Facing::Unknown;
	uint16_t engine_type = 65535;
	uint8_t owner = 255;
	uint8_t status = 0; ///< Copied VehState bitfield; interpretation belongs to the adapter.
	bool loaded = false; ///< Native choice of the loaded picture: at least half of the capacity is taken.
	bool reversed = false; ///< The body is drawn against its direction: a flipped vehicle or the rear head of a set.
	int8_t incline = 0; ///< 1 while climbing and -1 while descending in the direction of travel.
	int8_t free_end = 0; ///< Engine at an end of its train: 1 when nothing is coupled to the nose of its body, -1 when only its tail is free.
	uint16_t picture = 0; ///< Native sprite of rotors and disasters, whose state is nowhere else.
};

struct EffectRecord {
	RenderObjectKey key;
	EffectClass kind = EffectClass::Unknown;
	SourcePosition position;
	Facing direction = Facing::Unknown;
	uint16_t animation_state = 0;
	uint8_t animation_substate = 0;
	uint8_t status = 0;
	uint16_t picture = 0; ///< Native sprite; an effect has no other record of its animation frame.
	uint8_t progress = 0; ///< The game's clock between two pictures.
};

} // namespace World3D::Snapshot

#endif /* WORLD3D_SNAPSHOT_SCHEMA_H */
