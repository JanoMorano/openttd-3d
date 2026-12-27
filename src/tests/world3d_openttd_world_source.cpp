/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_openttd_world_source.cpp Live source ownership and admission fixtures. */

#include "../world3d/snapshot/openttd_world_source.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/snapshot/content_hash.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../tree_map.h"
#include "../water_map.h"
#include "../road.h"
#include "../road_map.h"
#include "../bridge_map.h"
#include "../bridge.h"
#include "../tunnelbridge_map.h"
#include "../station_map.h"
#include "../train.h"
#include "../effectvehicle_base.h"
#include "../effectvehicle_func.h"
#include <limits>

using namespace World3D::Snapshot;
using World3D::RenderObjectCategory;
using World3D::RenderObjectKey;

static_assert(std::is_same_v<decltype(std::declval<const OpenTTDWorldSource &>().ReadChunk({})), ChunkSnapshot>);
static_assert(std::is_same_v<decltype(std::declval<const OpenTTDWorldSource &>().ReadEntities()), EntitySnapshot>);

static SourceCaptureContext PrepareSourceMap()
{
	Map::Allocate(64, 64);
	ResetRoadTypes();
	SourceCaptureContext context;
	context.revision = 91;
	for (auto tile : Map::Iterate()) {
		if (IsInnerTile(tile)) { MakeClear(tile, ClearGround::Grass, 3); } else { MakeVoid(tile); }
		SetTileHeight(tile, 0);
		context.generations[{RenderObjectCategory::Tile, static_cast<TileIndex>(tile).base()}] = 13;
	}
	return context;
}

TEST_CASE("Native compact tile generations preserve complete snapshot content")
{
	auto context = PrepareSourceMap();
	OpenTTDWorldSource explicit_source(context);
	context.generations.clear();
	OpenTTDWorldSource compact_source(context, 13);
	SnapshotBuilder explicit_builder, compact_builder;
	const auto expected = explicit_builder.BuildAfterTick(explicit_source, {}, {}, {}, 13);
	const auto actual = compact_builder.BuildAfterTick(compact_source, {}, {}, {}, 13);
	REQUIRE(expected); REQUIRE(actual);
	CHECK(HashContent(*actual) == HashContent(*expected));
	for (const auto &[key, chunk] : *actual->chunks) for (const auto &tile : *chunk.terrain)
		CHECK(tile.key.generation == 13);
}

template <typename Record>
static const Record &At(const std::vector<Record> &records, uint32_t x, uint32_t y)
{
	const auto found = std::ranges::find_if(records, [=](const Record &record) { return record.x == x && record.y == y; });
	REQUIRE(found != records.end());
	return *found;
}

TEST_CASE("W43-010 native blocked pillar masks retain original all-or-nothing visibility")
{
	PrepareSourceMap();ResetBridges();const auto tile=TileXY(5,8),north=TileXY(2,8),south=TileXY(8,8);
	constexpr BridgePillarFlags corners{BridgePillarFlag::CornerW,BridgePillarFlag::CornerS,BridgePillarFlag::CornerE,BridgePillarFlag::CornerN};
	MakeRailBridgeRamp(north,OWNER_NONE,0,DiagDirection::SW,RAILTYPE_RAIL);MakeRailBridgeRamp(south,OWNER_NONE,0,DiagDirection::NE,RAILTYPE_RAIL);
	const auto check=[&](BridgePillarFlags blocked){
		SetBridgeMiddle(tile,Axis::X);CHECK(GetBridgeBlockedPillars(tile)==blocked);
		CHECK(GetBridgeTilePillarFlags(tile,north,south,0,TransportType::Rail)==corners);
		CHECK(GetEffectiveBridgeTilePillarFlags(tile).base()==(blocked.Any(corners)?0:15));
	};
	check({});
	for(uint8_t gfx=0;gfx<8;++gfx){
		MakeRailStation(tile,OWNER_NONE,StationID{1},static_cast<Axis>(gfx&1),gfx&~1,RAILTYPE_RAIL);
		BridgePillarFlags blocked=gfx&1?BridgePillarFlags{BridgePillarFlag::EdgeNW,BridgePillarFlag::EdgeSE}:BridgePillarFlags{BridgePillarFlag::EdgeSW,BridgePillarFlag::EdgeNE};
		if(gfx==4)blocked|=BridgePillarFlags{BridgePillarFlag::EdgeSE,BridgePillarFlag::CornerE,BridgePillarFlag::CornerS};
		if(gfx==5)blocked|=BridgePillarFlags{BridgePillarFlag::EdgeSW,BridgePillarFlag::CornerS,BridgePillarFlag::CornerW};
		if(gfx==6)blocked|=BridgePillarFlags{BridgePillarFlag::EdgeNW,BridgePillarFlag::CornerN,BridgePillarFlag::CornerW};
		if(gfx==7)blocked|=BridgePillarFlags{BridgePillarFlag::EdgeNE,BridgePillarFlag::CornerN,BridgePillarFlag::CornerE};
		check(blocked);
	}
	for(uint8_t direction=0;direction<4;++direction){
		MakeRailDepot(tile,OWNER_NONE,DepotID{2},static_cast<DiagDirection>(direction),RAILTYPE_RAIL);check(BRIDGEPILLARFLAGS_ALL);
		for(auto road:{ROADTYPE_ROAD,RoadType{1}}){MakeRoadDepot(tile,OWNER_NONE,DepotID{2},static_cast<DiagDirection>(direction),road);check(BRIDGEPILLARFLAGS_ALL);}
	}
	for(auto axis:{Axis::X,Axis::Y})for(auto part:{DepotPart::North,DepotPart::South}){MakeShipDepot(tile,OWNER_NONE,DepotID{2},part,axis,::WaterClass::Canal);check(BRIDGEPILLARFLAGS_ALL);}
	MakeRoadNormal(tile,ROAD_X,ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid(),OWNER_NONE,OWNER_NONE);check({BridgePillarFlag::EdgeNE,BridgePillarFlag::EdgeSW});
	MakeRoadCrossing(tile,OWNER_NONE,OWNER_NONE,OWNER_NONE,Axis::X,RAILTYPE_RAIL,ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid());check({BridgePillarFlag::EdgeNE,BridgePillarFlag::EdgeSE,BridgePillarFlag::EdgeSW,BridgePillarFlag::EdgeNW});
	MakeBuoy(tile,StationID{1},::WaterClass::Canal);check({});
	// One blocked corner suppresses all four, not just that corner.
	MakeRailDepot(tile,OWNER_NONE,DepotID{2},DiagDirection::NE,RAILTYPE_RAIL);SetBridgeMiddle(tile,Axis::X);CHECK(GetEffectiveBridgeTilePillarFlags(tile).None());
}

TEST_CASE("W07-005 live chunks copy exact metadata and clip the one tile apron")
{
	auto context = PrepareSourceMap();
	OpenTTDWorldSource source(context);
	const WorldSource &view = source;
	CHECK(source.IsSourceThread());
	CHECK(view.Width() == 64);
	CHECK(view.Height() == 64);
	CHECK(view.Revision() == 91);
	const auto corner = view.ReadChunk({0, 0});
	REQUIRE(corner.terrain.size() == 17 * 17);
	CHECK(corner.infrastructure.size() == corner.terrain.size());
	CHECK(corner.devices.size() == corner.terrain.size());
	CHECK(corner.structures.empty());
	CHECK(corner.vegetation.empty());
	CHECK(corner.terrain.front().x == 0);
	CHECK(corner.terrain.front().y == 0);
	CHECK(corner.terrain.back().x == 16);
	CHECK(corner.terrain.back().y == 16);
	CHECK(corner.terrain.front().key == RenderObjectKey{RenderObjectCategory::Tile, 0, 13});
	CHECK(corner.terrain.back().tile_class == TileClass::Clear);
	const auto interior = view.ReadChunk({1, 1});
	REQUIRE(interior.terrain.size() == 18 * 18);
	for (uint32_t y = 15; y <= 32; ++y) {
		for (uint32_t x = 15; x <= 32; ++x) {
			const auto &record = interior.terrain[(y - 15) * 18 + x - 15];
			CHECK(record.x == x);
			CHECK(record.y == y);
			CHECK(record.key == RenderObjectKey{RenderObjectCategory::Tile, y * 64 + x, 13});
		}
	}
	const auto edge = view.ReadChunk({3, 3});
	REQUIRE(edge.terrain.size() == 17 * 17);
	CHECK(edge.terrain.back().x == 63);
	CHECK(edge.terrain.back().y == 63);
	CHECK(edge.terrain.back().tile_class == TileClass::Void);
	for (const ChunkAddress address : {ChunkAddress{4, 0}, {0, 4}, {UINT32_MAX, UINT32_MAX}}) {
		const auto empty = view.ReadChunk(address);
		CHECK(empty.terrain.empty()); CHECK(empty.infrastructure.empty()); CHECK(empty.structures.empty());
		CHECK(empty.vegetation.empty()); CHECK(empty.devices.empty());
	}
	context.revision = 100;
	context.generations.clear();
	CHECK(view.Revision() == 91);
	CHECK(view.ReadChunk({0, 0}).terrain.front().key.generation == 13);
}

TEST_CASE("W07-005 static payloads survive native map mutation and source destruction")
{
	auto context = PrepareSourceMap();
	MakeTree(TileXY(5, 5), TREE_TEMPERATE, 3, TreeGrowthStage::Grown, TreeGround::Shore, 3);
	MakeSea(TileXY(6, 5));
	MakeRoadNormal(TileXY(7, 5), ROAD_X, ROADTYPE_ROAD, INVALID_ROADTYPE, TownID::Invalid(), OWNER_NONE, OWNER_NONE);
	MakeRoadCrossing(TileXY(8, 5), OWNER_NONE, OWNER_NONE, OWNER_NONE, Axis::X, RAILTYPE_RAIL, ROADTYPE_ROAD, INVALID_ROADTYPE, TownID::Invalid());
	SetCrossingBarred(TileXY(8, 5), true);
	MakeRoadDepot(TileXY(9, 5), OWNER_NONE, DepotID{2}, DiagDirection::SW, ROADTYPE_ROAD);
	ChunkSnapshot captured;
	{
		OpenTTDWorldSource source(context);
		captured = source.ReadChunk({0, 0});
		MakeClear(TileXY(5, 5), ClearGround::Rocks, 0);
		MakeClear(TileXY(6, 5), ClearGround::Grass, 0);
		MakeClear(TileXY(7, 5), ClearGround::Grass, 0);
		SetCrossingBarred(TileXY(8, 5), false);
		MakeClear(TileXY(9, 5), ClearGround::Grass, 0);
		CHECK(At(source.ReadChunk({0, 0}).terrain, 5, 5).ground == GroundClass::Rocks);
		CHECK(source.ReadChunk({0, 0}).structures.empty());
	}
	const auto &terrain = At(captured.terrain, 5, 5);
	CHECK(terrain.tile_class == TileClass::Trees);
	CHECK(terrain.tree_ground == TreeGroundClass::Shore);
	CHECK(terrain.tree_density == 3);
	CHECK(terrain.coast);
	CHECK(At(captured.terrain, 6, 5).water == World3D::Snapshot::WaterClass::Sea);
	const auto &road = At(captured.infrastructure, 7, 5);
	CHECK(road.road_bits == 0x0A);
	CHECK(road.road_type == 0);
	CHECK(road.tram_type == 63);
	const auto &tree = At(captured.vegetation, 5, 5);
	CHECK(tree.tree_count == 4);
	CHECK(tree.tree_type == TREE_TEMPERATE);
	CHECK(tree.growth == static_cast<uint8_t>(TreeGrowthStage::Grown));
	CHECK(At(captured.devices, 8, 5).crossing);
	CHECK(At(captured.devices, 8, 5).crossing_barred);
	const auto &depot = At(captured.structures, 9, 5);
	CHECK(depot.key == RenderObjectKey{RenderObjectCategory::Tile, 329, 13});
	CHECK(depot.kind == StructureClass::RoadDepot);
	CHECK(depot.orientation == 2);
}

TEST_CASE("W07-005 absent and zero generations produce invalid Unknown proxies")
{
	auto context = PrepareSourceMap();
	MakeTree(TileXY(5, 5), TREE_TEMPERATE, 0, TreeGrowthStage::Grown, TreeGround::Grass, 3);
	MakeRoadDepot(TileXY(6, 5), OWNER_NONE, DepotID{2}, DiagDirection::SW, ROADTYPE_ROAD);
	context.generations.erase({RenderObjectCategory::Tile, 325});
	context.generations[{RenderObjectCategory::Tile, 326}] = 0;
	const auto captured = OpenTTDWorldSource(context).ReadChunk({0, 0});
	for (uint32_t x : {5, 6}) {
		const auto &terrain = At(captured.terrain, x, 5);
		CHECK_FALSE(terrain.key.IsValid());
		CHECK(terrain.key.authoritative_id == 320 + x);
		CHECK(terrain.key.generation == 0);
		CHECK(terrain.tile_class == TileClass::Unknown);
		CHECK(At(captured.infrastructure, x, 5).road_type == 63);
		CHECK_FALSE(At(captured.devices, x, 5).key.IsValid());
	}
	CHECK(At(captured.vegetation, 5, 5).tree_type == 255);
	CHECK(At(captured.structures, 6, 5).kind == StructureClass::Unknown);
}

TEST_CASE("W07-005 native bridge height256 is not copied through the legacy byte")
{
	const auto context = PrepareSourceMap();
	for (auto tile : Map::Iterate()) SetTileHeight(tile, 255);
	MakeRailBridgeRamp(TileXY(5, 5), OWNER_NONE, 0, DiagDirection::NE, RAILTYPE_RAIL);
	MakeRailBridgeRamp(TileXY(3, 5), OWNER_NONE, 0, DiagDirection::SW, RAILTYPE_RAIL);
	SetBridgeMiddle(TileXY(4, 5), Axis::X); // Complete route for the richer W42 source.
	const auto chunk = OpenTTDWorldSource(context).ReadChunk({0, 0});
	const auto &bridge = At(chunk.infrastructure, 5, 5);
	CHECK(bridge.has_bridge);
	CHECK(bridge.bridge_ramp);
	CHECK(bridge.bridge_height == 256);
	CHECK(bridge.bridge_axis == 0);
	CHECK(bridge.bridge_transport == 0);
}

TEST_CASE("W07-022 crossed bridges keep the lower ramp height with its axis and transport")
{
	const auto context = PrepareSourceMap();
	MakeRailBridgeRamp(TileXY(5, 5), OWNER_NONE, 0, DiagDirection::SW, RAILTYPE_RAIL);
	SetBridgeMiddle(TileXY(6, 5), Axis::X);
	MakeRailBridgeRamp(TileXY(7, 5), OWNER_NONE, 0, DiagDirection::NE, RAILTYPE_RAIL);
	for (uint32_t y = 0; y < 64; ++y) {
		const uint32_t height = std::min<uint32_t>(3, y < 5 ? 5 - y : y > 6 ? y - 6 : 0);
		for (uint32_t x = 0; x < 64; ++x) SetTileHeight(TileXY(x, y), height);
	}
	MakeRoadBridgeRamp(TileXY(5, 1), OWNER_NONE, OWNER_NONE, OWNER_NONE, 0, DiagDirection::SE, ROADTYPE_ROAD, INVALID_ROADTYPE);
	MakeRoadBridgeRamp(TileXY(5, 9), OWNER_NONE, OWNER_NONE, OWNER_NONE, 0, DiagDirection::NW, ROADTYPE_ROAD, INVALID_ROADTYPE);
	for (uint32_t y = 2; y < 9; ++y) SetBridgeMiddle(TileXY(5, y), Axis::Y);
	REQUIRE(GetBridgeHeight(TileXY(5, 5)) == 1);
	REQUIRE(GetBridgeHeight(TileXY(5, 1)) == 4);
	const auto captured = OpenTTDWorldSource(context).ReadChunk({0, 0});
	const auto &lower = At(captured.infrastructure, 5, 5);
	CHECK(lower.has_bridge);
	CHECK(lower.bridge_ramp);
	CHECK(lower.bridge_axis == 0);
	CHECK(lower.bridge_transport == 0);
	CHECK(lower.bridge_height == 1);
	const auto &upper = At(captured.infrastructure, 5, 4);
	CHECK(upper.has_bridge);
	CHECK_FALSE(upper.bridge_ramp);
	CHECK(upper.bridge_axis == 1);
	CHECK(upper.bridge_transport == 1);
	CHECK(upper.bridge_height == 4);
	for (auto tile : Map::Iterate()) if (IsInnerTile(tile)) {
		ClearBridgeMiddle(tile);
		MakeClear(tile, ClearGround::Grass, 0);
	}
	CHECK_FALSE(At(OpenTTDWorldSource(context).ReadChunk({0, 0}).infrastructure, 5, 5).has_bridge);
	CHECK(lower.bridge_height == 1);
	CHECK(upper.bridge_height == 4);
}

struct SourceVehicleCleanup {
	~SourceVehicleCleanup() { _vehicle_pool.CleanPool(); }
};

TEST_CASE("W07-005 vehicle and effect values survive native pool destruction")
{
	REQUIRE(Vehicle::GetNumItems() == 0);
	SourceVehicleCleanup cleanup;
	REQUIRE(Vehicle::CanAllocateItem(2));
	Train *train = Vehicle::Create<Train>();
	EffectVehicle *effect = Vehicle::Create<EffectVehicle>();
	train->x_pos = 16777217; train->y_pos = -2; train->z_pos = 32;
	train->direction = Direction::NW; train->engine_type = EngineID{23}; train->owner = Owner{4};
	train->vehstatus.Set(VehState::Hidden);
	effect->x_pos = 128; effect->y_pos = 256; effect->z_pos = -1;
	effect->direction = Direction::SE; effect->subtype = EV_BUBBLE;
	effect->animation_state = 513; effect->animation_substate = 7;
	const auto train_id = train->index.base();
	const auto effect_id = effect->index.base();
	SourceCaptureContext context;
	context.revision = 500;
	context.generations[{RenderObjectCategory::Vehicle, train_id}] = 8;
	context.generations[{RenderObjectCategory::Effect, effect_id}] = 9;
	EntitySnapshot captured;
	{
		OpenTTDWorldSource source(context);
		captured = source.ReadEntities();
		REQUIRE(captured.vehicles.size() == 1);
		REQUIRE(captured.effects.size() == 1);
		train->x_pos = 0; effect->animation_state = 0;
		const auto changed = source.ReadEntities();
		REQUIRE(changed.vehicles.size() == 1);
		REQUIRE(changed.effects.size() == 1);
		CHECK(changed.vehicles.front().position.x == 0);
		CHECK(changed.effects.front().animation_state == 0);
		context.generations.clear();
		const auto unknown = OpenTTDWorldSource(context).ReadEntities();
		REQUIRE(unknown.vehicles.size() == 1);
		REQUIRE(unknown.effects.size() == 1);
		CHECK_FALSE(unknown.vehicles.front().key.IsValid());
		CHECK(unknown.vehicles.front().kind == VehicleClass::Unknown);
		CHECK_FALSE(unknown.effects.front().key.IsValid());
		CHECK(unknown.effects.front().kind == EffectClass::Unknown);
		_vehicle_pool.CleanPool();
		CHECK(source.ReadEntities().vehicles.empty());
		CHECK(source.ReadEntities().effects.empty());
	}
	REQUIRE(captured.vehicles.size() == 1);
	REQUIRE(captured.effects.size() == 1);
	const auto &vehicle = captured.vehicles.front();
	CHECK(vehicle.key == RenderObjectKey{RenderObjectCategory::Vehicle, train_id, 8});
	CHECK(vehicle.kind == VehicleClass::Train);
	CHECK(vehicle.position.x == 16777217); CHECK(vehicle.position.y == -2); CHECK(vehicle.position.z == 32);
	CHECK(vehicle.direction == Facing::NW);
	CHECK(vehicle.engine_type == 23); CHECK(vehicle.owner == 4); CHECK(vehicle.status == 1);
	const auto &smoke = captured.effects.front();
	CHECK(smoke.key == RenderObjectKey{RenderObjectCategory::Effect, effect_id, 9});
	CHECK(smoke.kind == EffectClass::Bubble);
	CHECK(smoke.position.x == 128); CHECK(smoke.position.y == 256); CHECK(smoke.position.z == -1);
	CHECK(smoke.direction == Facing::SE);
	CHECK(smoke.animation_state == 513); CHECK(smoke.animation_substate == 7);
}

TEST_CASE("W07-005 another thread is rejected before all simulation reads")
{
	OpenTTDWorldSource source(PrepareSourceMap());
	bool admitted = true;
	uint32_t width = 1, height = 1;
	uint64_t revision = 1;
	ChunkSnapshot chunk;
	EntitySnapshot entities;
	std::thread worker([&] {
		admitted = source.IsSourceThread();
		width = source.Width(); height = source.Height(); revision = source.Revision();
		chunk = source.ReadChunk({0, 0}); entities = source.ReadEntities();
	});
	worker.join();
	CHECK_FALSE(admitted);
	CHECK(width == 0); CHECK(height == 0); CHECK(revision == 0);
	CHECK(chunk.terrain.empty()); CHECK(chunk.infrastructure.empty()); CHECK(chunk.structures.empty());
	CHECK(chunk.vegetation.empty()); CHECK(chunk.devices.empty());
	CHECK(entities.vehicles.empty()); CHECK(entities.effects.empty());
	CHECK(source.Width() == 64);
	CHECK(source.Revision() == 91);
}
