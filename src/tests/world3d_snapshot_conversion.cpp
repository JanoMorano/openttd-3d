/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it under the GNU General
 * Public License, version 2. See https://www.gnu.org/licenses/old-licenses/gpl-2.0.
 */

/** @file world3d_snapshot_conversion.cpp Exhaustive source-code classification and scalar boundary tests. */

#include "../world3d/snapshot/conversion.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/coordinate.h"
#include "../world3d/model.h"
#include "../clear_map.h"
#include "../tree_map.h"
#include "../vehicle_type.h"
#include "../effectvehicle_func.h"

#include <array>
#include <limits>

using namespace World3D::Snapshot;

static_assert(static_cast<uint8_t>(TileType::Object) == 10);
static_assert(static_cast<uint8_t>(ClearGround::Desert) == 5);
static_assert(static_cast<uint8_t>(TreeGround::RoughSnow) == 4);
static_assert(static_cast<uint8_t>(::WaterClass::Invalid) == 3);
static_assert(static_cast<uint8_t>(World3D::StructureKind::TunnelPortal) == 8);
static_assert(static_cast<uint8_t>(VehicleType::Effect) == 4 && static_cast<uint8_t>(VehicleType::Disaster) == 5);
static_assert(static_cast<uint8_t>(Direction::NW) == 7);
static_assert(EV_COPPER_MINE_SMOKE == 11);

TEST_CASE("W07-003 tile classification maps all byte codes including sentinels")
{
	constexpr std::array expected{TileClass::Clear, TileClass::Railway, TileClass::Road, TileClass::House,
		TileClass::Trees, TileClass::Station, TileClass::Water, TileClass::Void, TileClass::Industry,
		TileClass::TunnelBridge, TileClass::Object};
	for (unsigned code = 0; code < 256; ++code) {
		CAPTURE(code);
		CHECK(FromTileType(code) == (code < expected.size() ? expected[code] : TileClass::Unknown));
	}
}

TEST_CASE("W07-003 ground classification preserves the reserved source code four")
{
	constexpr std::array expected{GroundClass::Grass, GroundClass::Rough, GroundClass::Rocks,
		GroundClass::Fields, GroundClass::Unknown, GroundClass::Desert};
	for (unsigned code = 0; code < 256; ++code) {
		CAPTURE(code);
		CHECK(FromClearGround(code) == (code < expected.size() ? expected[code] : GroundClass::Unknown));
	}
}

TEST_CASE("W07-003 tree ground classification maps all byte codes")
{
	constexpr std::array expected{TreeGroundClass::Grass, TreeGroundClass::Rough,
		TreeGroundClass::SnowOrDesert, TreeGroundClass::Shore, TreeGroundClass::RoughSnow};
	for (unsigned code = 0; code < 256; ++code) {
		CAPTURE(code);
		CHECK(FromTreeGround(code) == (code < expected.size() ? expected[code] : TreeGroundClass::Unknown));
	}
}

TEST_CASE("W07-003 water classification maps source invalid to typed unknown")
{
	constexpr std::array expected{World3D::Snapshot::WaterClass::Sea, World3D::Snapshot::WaterClass::Canal,
		World3D::Snapshot::WaterClass::River};
	for (unsigned code = 0; code < 256; ++code) {
		CAPTURE(code);
		CHECK(FromWaterClass(code) == (code < expected.size() ? expected[code] : World3D::Snapshot::WaterClass::Unknown));
	}
}

TEST_CASE("W07-003 legacy structure classification maps all byte codes")
{
	constexpr std::array expected{StructureClass::None, StructureClass::Station, StructureClass::Airport,
		StructureClass::House, StructureClass::Industry, StructureClass::Object, StructureClass::RailDepot,
		StructureClass::RoadDepot, StructureClass::TunnelPortal};
	for (unsigned code = 0; code < 256; ++code) {
		CAPTURE(code);
		CHECK(FromStructureKind(code) == (code < expected.size() ? expected[code] : StructureClass::Unknown));
	}
}

TEST_CASE("W07-003 vehicle classification excludes effects and maps disaster source five")
{
	constexpr std::array expected{VehicleClass::Train, VehicleClass::Road, VehicleClass::Ship,
		VehicleClass::Aircraft, VehicleClass::Unknown, VehicleClass::Disaster};
	for (unsigned code = 0; code < 256; ++code) {
		CAPTURE(code);
		CHECK(FromVehicleType(code) == (code < expected.size() ? expected[code] : VehicleClass::Unknown));
	}
}

TEST_CASE("W07-003 facing maps all directions and rejects source end and invalid")
{
	constexpr std::array expected{Facing::N, Facing::NE, Facing::E, Facing::SE,
		Facing::S, Facing::SW, Facing::W, Facing::NW};
	for (unsigned code = 0; code < 256; ++code) {
		CAPTURE(code);
		CHECK(FromDirection(code) == (code < expected.size() ? expected[code] : Facing::Unknown));
	}
}

TEST_CASE("W07-003 effect classification maps all twelve source effect types")
{
	constexpr std::array expected{EffectClass::ChimneySmoke, EffectClass::SteamSmoke, EffectClass::DieselSmoke,
		EffectClass::ElectricSpark, EffectClass::CrashSmoke, EffectClass::ExplosionLarge, EffectClass::BreakdownSmoke,
		EffectClass::ExplosionSmall, EffectClass::Bulldozer, EffectClass::Bubble,
		EffectClass::BreakdownSmokeAircraft, EffectClass::CopperMineSmoke};
	for (unsigned code = 0; code < 256; ++code) {
		CAPTURE(code);
		CHECK(FromEffectType(code) == (code < expected.size() ? expected[code] : EffectClass::Unknown));
	}
}

TEST_CASE("W07-003 integer source positions retain precision until existing world boundary")
{
	struct Fixture { SourcePosition source; World3D::Vec3 world; };
	constexpr std::array fixtures{
		Fixture{{0, 0, 0}, {0, 0, 0}}, Fixture{{16, 32, 8}, {1, 0.25f, 2}},
		Fixture{{-16, -32, -8}, {-1, -0.25f, -2}},
		Fixture{{65536, 65536, 2040}, {4096, 63.75f, 4096}},
		Fixture{{16777217, -16777217, 8}, {1048576, 0.25f, -1048576}},
		Fixture{{std::numeric_limits<int32_t>::min(), std::numeric_limits<int32_t>::max(), 0},
			{-134217728, 0, 134217728}}};
	for (const auto &fixture : fixtures) {
		VehicleRecord source;
		source.position = fixture.source;
		const auto copy = source;
		source = {};
		CHECK(copy.position.x == fixture.source.x);
		CHECK(copy.position.y == fixture.source.y);
		CHECK(copy.position.z == fixture.source.z);
		const auto world = World3D::Coordinate::WorldPosition(copy.position.x, copy.position.y, copy.position.z);
		CHECK(world.x == fixture.world.x);
		CHECK(world.y == fixture.world.y);
		CHECK(world.z == fixture.world.z);
	}
}
