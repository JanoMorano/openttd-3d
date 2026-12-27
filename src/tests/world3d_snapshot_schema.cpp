/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it under the GNU General
 * Public License, version 2. See https://www.gnu.org/licenses/old-licenses/gpl-2.0.
 */

/** @file world3d_snapshot_schema.cpp Owned neutral domains without map initialization. */

/* Keep first: public schemas must compile without the simulation precompiled header. */
#include "../world3d/snapshot/schema.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"

#include <type_traits>
#include <limits>

using namespace World3D;
using namespace World3D::Snapshot;

namespace {

/** Every record member must be an owned scalar or one of the audited neutral values. */
constexpr bool NeutralFields(const auto &...fields)
{
	return ((std::is_integral_v<std::remove_cvref_t<decltype(fields)>> ||
		std::is_same_v<std::remove_cvref_t<decltype(fields)>, RenderObjectKey> ||
		std::is_same_v<std::remove_cvref_t<decltype(fields)>, SourcePosition> ||
		std::is_same_v<std::remove_cvref_t<decltype(fields)>, RouteSpan> ||
		std::is_same_v<std::remove_cvref_t<decltype(fields)>, TileClass> ||
		std::is_same_v<std::remove_cvref_t<decltype(fields)>, GroundClass> ||
		std::is_same_v<std::remove_cvref_t<decltype(fields)>, TreeGroundClass> ||
		std::is_same_v<std::remove_cvref_t<decltype(fields)>, WaterClass> ||
		std::is_same_v<std::remove_cvref_t<decltype(fields)>, StructureClass> ||
		std::is_same_v<std::remove_cvref_t<decltype(fields)>, VehicleClass> ||
		std::is_same_v<std::remove_cvref_t<decltype(fields)>, Facing> ||
		std::is_same_v<std::remove_cvref_t<decltype(fields)>, EffectClass>) && ...);
}

/* Structured bindings deliberately require review when any field is added. */
static_assert([] {
	TerrainRecord value;
	const auto &[key, x, y, height, slope, tile, ground, density, snow, tree_ground, tree_density, water, coast, field, fences, variant, desert] = value;
	return NeutralFields(key, x, y, height, slope, tile, ground, density, snow, tree_ground, tree_density, water, coast, field, fences, variant, desert);
}());
static_assert([] {
	InfrastructureRecord value;
	const auto &[key, x, y, road, rail, road_type, tram_type, rail_type, foundation, height, slope, bridge, ramp, axis, bridge_height, transport, fence, road_connections, tram_connections, road_disallowed, roadworks, roadside, snow_or_desert, portal, overhead] = value;
	return NeutralFields(key, x, y, road, rail, road_type, tram_type, rail_type, foundation, height, slope, bridge, ramp, axis, bridge_height, transport, fence, road_connections, tram_connections, road_disallowed, roadworks, roadside, snow_or_desert, portal, overhead);
}());
static_assert([] {
	RouteSpan value;const auto &[start,end,height,type,direction,transport,rail,road,tram,pillars,tunnel,flat] = value;
	return NeutralFields(start,end,height,type,direction,transport,rail,road,tram,pillars,tunnel,flat);
}());
static_assert([] {
	StructureRecord value;
	const auto &[key, x, y, kind, type, orientation, width, height, construction, industry_gfx, animation_frame, random_colour, owner] = value;
	return NeutralFields(key, x, y, kind, type, orientation, width, height, construction, industry_gfx, animation_frame, random_colour, owner);
}());
static_assert([] {
	VegetationRecord value;
	const auto &[key, x, y, count, type, growth] = value;
	return NeutralFields(key, x, y, count, type, growth);
}());
static_assert([] {
	DeviceRecord value;
	const auto &[key, x, y, signals, states, crossing, barred, types, variants, reservations, owner] = value;
	return NeutralFields(key, x, y, signals, states, crossing, barred, types, variants, reservations, owner);
}());
static_assert([] {
	VehicleRecord value;
	const auto &[key, kind, subtype, position, direction, engine, owner, status, loaded, reversed, incline, free_end, picture] = value;
	return NeutralFields(key, kind, subtype, position, direction, engine, owner, status, loaded, reversed, incline, free_end, picture);
}());
static_assert([] {
	EffectRecord value;
	const auto &[key, kind, position, direction, animation, substate, status, picture, progress] = value;
	return NeutralFields(key, kind, position, direction, animation, substate, status, picture);
}());
static_assert(std::is_same_v<decltype(SourcePosition::x), int32_t> &&
	std::is_same_v<decltype(SourcePosition::y), int32_t> && std::is_same_v<decltype(SourcePosition::z), int32_t>);
static_assert(SchemaVersion == 1);
static_assert(!NeutralFields(static_cast<void *>(nullptr)));

} // namespace

TEST_CASE("W07-002 defaults do not impersonate valid objects or classifications")
{
	CHECK_FALSE(TerrainRecord{}.key.IsValid());
	CHECK_FALSE(InfrastructureRecord{}.key.IsValid());
	CHECK_FALSE(StructureRecord{}.key.IsValid());
	CHECK_FALSE(VegetationRecord{}.key.IsValid());
	CHECK_FALSE(DeviceRecord{}.key.IsValid());
	CHECK_FALSE(VehicleRecord{}.key.IsValid());
	CHECK_FALSE(EffectRecord{}.key.IsValid());
	CHECK(TerrainRecord{}.tile_class == TileClass::Unknown);
	CHECK(TerrainRecord{}.ground == GroundClass::Unknown);
	CHECK(TerrainRecord{}.tree_ground == TreeGroundClass::Unknown);
	CHECK(TerrainRecord{}.water == WaterClass::Unknown);
	CHECK(StructureRecord{}.kind == StructureClass::Unknown);
	CHECK(VehicleRecord{}.kind == VehicleClass::Unknown);
	CHECK(VehicleRecord{}.direction == Facing::Unknown);
	CHECK(EffectRecord{}.kind == EffectClass::Unknown);
	CHECK(EffectRecord{}.direction == Facing::Unknown);
	CHECK(InfrastructureRecord{}.road_type == 63);
	CHECK(InfrastructureRecord{}.tram_type == 63);
	CHECK(InfrastructureRecord{}.rail_type == 255);
	CHECK(VehicleRecord{}.engine_type == 65535);
}

TEST_CASE("W07-021 bridge height stores the source level above maximum terrain")
{
	using Height = decltype(InfrastructureRecord::bridge_height);
	CHECK((std::is_same_v<Height, uint16_t>));
	CHECK(std::numeric_limits<Height>::max() >= 256);
}

TEST_CASE("W07-021 bridge height copy retains absent zero and levels 255 and 256")
{
	for (const uint16_t height : {0, 255, 256}) {
		InfrastructureRecord source;
		source.has_bridge = height != 0;
		source.bridge_height = static_cast<decltype(source.bridge_height)>(height);
		const auto copy = source;
		source = {};
		CHECK(copy.bridge_height == height);
		CHECK(copy.has_bridge == (height != 0));
		CHECK(source.bridge_height == 0);
	}
}

TEST_CASE("W07-002 terrain copy retains owned topology and surface values")
{
	TerrainRecord source{{RenderObjectCategory::Tile, 0, 1}, 0, 7, 255, 23,
		TileClass::Trees, GroundClass::Fields, 3, true, TreeGroundClass::Shore, 2, WaterClass::Sea, true, 9};
	const auto copy = source;
	source = {};
	CHECK(copy.key == RenderObjectKey{RenderObjectCategory::Tile, 0, 1});
	CHECK(copy.x == 0); CHECK(copy.y == 7);
	CHECK(copy.base_height == 255); CHECK(copy.slope == 23);
	CHECK(copy.tile_class == TileClass::Trees); CHECK(copy.ground == GroundClass::Fields);
	CHECK(copy.density == 3); CHECK(copy.snow);
	CHECK(copy.tree_ground == TreeGroundClass::Shore); CHECK(copy.tree_density == 2);
	CHECK(copy.water == WaterClass::Sea); CHECK(copy.coast); CHECK(copy.field_type == 9);
}

TEST_CASE("W07-002 infrastructure copy retains connection and foundation bridge values")
{
	InfrastructureRecord source{{RenderObjectCategory::Tile, 42, 3}, 4, 5, 15, 63, 0, 1, 2,
		true, 21, 7, true, true, 1, 255, 0, 10};
	const auto copy = source;
	source = {};
	CHECK(copy.key == RenderObjectKey{RenderObjectCategory::Tile, 42, 3});
	CHECK(copy.x == 4); CHECK(copy.y == 5);
	CHECK(copy.road_bits == 15); CHECK(copy.rail_bits == 63);
	CHECK(copy.road_type == 0); CHECK(copy.tram_type == 1); CHECK(copy.rail_type == 2);
	CHECK(copy.has_foundation); CHECK(copy.surface_base_height == 21); CHECK(copy.surface_slope == 7);
	CHECK(copy.has_bridge); CHECK(copy.bridge_ramp); CHECK(copy.bridge_axis == 1);
	CHECK(copy.bridge_height == 255); CHECK(copy.bridge_transport == 0); CHECK(copy.fence_edges == 10);
}

TEST_CASE("W07-002 structure copy retains authoritative identity and construction values")
{
	StructureRecord source{{RenderObjectCategory::House, 100, 2}, 8, 9, StructureClass::House, 70000, 3, 2, 1, 2};
	const auto copy = source;
	source = {};
	CHECK(copy.key == RenderObjectKey{RenderObjectCategory::House, 100, 2});
	CHECK(copy.x == 8); CHECK(copy.y == 9); CHECK(copy.kind == StructureClass::House);
	CHECK(copy.type_id == 70000); CHECK(copy.orientation == 3);
	CHECK(copy.footprint_x == 2); CHECK(copy.footprint_y == 1); CHECK(copy.construction_state == 2);
}

TEST_CASE("W07-002 vegetation copy retains species count and growth")
{
	VegetationRecord source{{RenderObjectCategory::Tile, 200, 4}, 10, 11, 4, 25, 6};
	const auto copy = source;
	source = {};
	CHECK(copy.key == RenderObjectKey{RenderObjectCategory::Tile, 200, 4});
	CHECK(copy.x == 10); CHECK(copy.y == 11);
	CHECK(copy.tree_count == 4); CHECK(copy.tree_type == 25); CHECK(copy.growth == 6);
}

TEST_CASE("W07-002 device copy retains signals and crossing state")
{
	DeviceRecord source{{RenderObjectCategory::Tile, 300, 5}, 12, 13, 12, 8, true, true};
	const auto copy = source;
	source = {};
	CHECK(copy.key == RenderObjectKey{RenderObjectCategory::Tile, 300, 5});
	CHECK(copy.x == 12); CHECK(copy.y == 13);
	CHECK(copy.signal_bits == 12); CHECK(copy.signal_states == 8); CHECK(copy.crossing); CHECK(copy.crossing_barred);
}

TEST_CASE("W07-002 vehicle copy retains exact signed source transform and visual identity")
{
	VehicleRecord source{{RenderObjectCategory::Vehicle, 400, 6}, VehicleClass::Train, 2,
		{-17, 16777217, -8}, Facing::NW, 64000, 7, 129};
	const auto copy = source;
	source = {};
	CHECK(copy.key == RenderObjectKey{RenderObjectCategory::Vehicle, 400, 6});
	CHECK(copy.kind == VehicleClass::Train); CHECK(copy.subtype == 2);
	CHECK(copy.position.x == -17); CHECK(copy.position.y == 16777217); CHECK(copy.position.z == -8);
	CHECK(copy.direction == Facing::NW); CHECK(copy.engine_type == 64000); CHECK(copy.owner == 7); CHECK(copy.status == 129);
}

TEST_CASE("W07-002 effect copy retains transform and animation independently of vehicles")
{
	EffectRecord source{{RenderObjectCategory::Effect, 400, 6}, EffectClass::Bubble,
		{31, -42, 257}, Facing::SE, 65535, 255, 1};
	const auto copy = source;
	source = {};
	CHECK(copy.key == RenderObjectKey{RenderObjectCategory::Effect, 400, 6});
	CHECK(copy.kind == EffectClass::Bubble);
	CHECK(copy.position.x == 31); CHECK(copy.position.y == -42); CHECK(copy.position.z == 257);
	CHECK(copy.direction == Facing::SE); CHECK(copy.animation_state == 65535);
	CHECK(copy.animation_substate == 255); CHECK(copy.status == 1);
}
