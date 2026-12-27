/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_snapshot_tiles.cpp Native factories versus independently specified snapshot values. */
#include "../world3d/snapshot/openttd_world_source.h"
#include "../world3d/snapshot/content_hash.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../clear_map.h"
#include "../void_map.h"
#include "../tree_map.h"
#include "../water_map.h"
#include "../road.h"
#include "../road_map.h"
#include "../rail_map.h"
#include "../bridge_map.h"
#include "../bridge.h"
#include "../tunnel_map.h"
#include "../station_base.h"
#include "../waypoint_base.h"
#include "../town.h"
#include "../town_map.h"
#include "../industry.h"
#include "../industry_map.h"
#include "../object_base.h"
#include "../object_map.h"
#include "../newgrf_object.h"
#include "../newgrf.h"
#include "../core/backup_type.hpp"
#include "../settings_type.h"

using namespace World3D::Snapshot;
using World3D::RenderObjectCategory;
using World3D::RenderObjectKey;
extern GrfMiscBits _misc_grf_features;

struct TileContractCleanup {
	~TileContractCleanup() { _station_pool.CleanPool(); _industry_pool.CleanPool(); _object_pool.CleanPool(); _town_pool.CleanPool(); }
};

template <typename Record>
static void CheckTileRecords(const std::vector<Record> &actual, const std::vector<Record> &expected)
{
	for (const auto &want : expected) {
		CAPTURE(want.x, want.y);
		const auto found = std::ranges::find_if(actual, [&](const Record &r) { return r.x == want.x && r.y == want.y; });
		REQUIRE(found != actual.end());
		size_t field = 0;
		std::apply([&](const auto &...value) {
			std::apply([&](const auto &...wanted) { (([&] { CAPTURE(field); CHECK(value == wanted); ++field; }()), ...); }, ContentFields(want));
		}, ContentFields(*found));
		CHECK(ContentFields(*found) == ContentFields(want));
	}
}

TEST_CASE("W07-017 every native tile class and subtype copies complete owned static records")
{
	// Catches omitted/misclassified fields, depot/portal direction swaps and duplicate footprint roots.
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);
	AutoRestoreBackup features(_misc_grf_features);
	_misc_grf_features.Set(GrfMiscBit::SecondRockyTileSet);
	TileContractCleanup cleanup;
	Map::Allocate(64, 64); ResetRoadTypes(); ResetHouses(); ResetObjects(); ResetBridges();
	SourceCaptureContext context;
	context.revision = 91;
	for (auto tile : Map::Iterate()) {
		if (IsInnerTile(tile)) MakeClear(tile, ClearGround::Grass, 3); else MakeVoid(tile);
		SetTileHeight(tile, 0);
		context.generations[{RenderObjectCategory::Tile, static_cast<TileIndex>(tile).base()}] = 13;
	}
	ChunkSnapshot expected;
	auto add_tile = [&](uint32_t x, uint32_t y, TileClass kind) {
		const RenderObjectKey key{RenderObjectCategory::Tile, y * 64 + x, 13};
		expected.terrain.push_back({key, x, y}); expected.terrain.back().tile_class = kind;
		expected.infrastructure.push_back({key, x, y}); expected.devices.push_back({key, x, y});
		return TileXY(x, y);
	};
	add_tile(0, 0, TileClass::Clear); expected.terrain.back().ground = GroundClass::Grass; expected.terrain.back().density = 3;
	for (uint8_t g = 0; g < 5; ++g) {
		const auto tile = add_tile(2 + g, 2, TileClass::Clear);
		MakeClear(tile, g == 4 ? ClearGround::Desert : static_cast<ClearGround>(g), 3);
		expected.terrain.back().ground = static_cast<GroundClass>(g); expected.terrain.back().density = 3;
		if (g == 1) expected.terrain.back().clear_variant = 1;
		if (g == 2) { SetTropicZone(tile, TropicZone::Desert); expected.terrain.back().clear_variant = 1; expected.terrain.back().desert_zone = true; }
		if (g == 3) {
			MakeField(tile, 4, IndustryID::Invalid()); SetFence(tile, DiagDirection::NE, 2); SetFence(tile, DiagDirection::SW, 1);
			expected.terrain.back().field_type = 5; expected.terrain.back().fence_styles = 66; expected.infrastructure.back().fence_edges = 5;
		}
	}
	MakeSnow(add_tile(8, 2, TileClass::Clear), 2);
	expected.terrain.back().ground = GroundClass::Grass; expected.terrain.back().density = 2; expected.terrain.back().snow = true;
	for (uint8_t g = 0; g < 5; ++g) {
		const auto tile = add_tile(2 + g, 3, TileClass::Trees);
		MakeTree(tile, TREE_TEMPERATE, 3, TreeGrowthStage::Grown, static_cast<TreeGround>(g), 2);
		expected.terrain.back().tree_ground = static_cast<TreeGroundClass>(g); expected.terrain.back().tree_density = 2;
		expected.terrain.back().coast = g == 3;
		if (g == 3) expected.terrain.back().water = World3D::Snapshot::WaterClass::Sea;
		expected.vegetation.push_back({expected.terrain.back().key, 2U + g, 3, 4, 0, 3});
	}
	MakeSea(add_tile(2, 4, TileClass::Water)); expected.terrain.back().water = World3D::Snapshot::WaterClass::Sea;
	MakeCanal(add_tile(3, 4, TileClass::Water), OWNER_NONE, 19); expected.terrain.back().water = World3D::Snapshot::WaterClass::Canal;
	MakeRiver(add_tile(4, 4, TileClass::Water), 23); expected.terrain.back().water = World3D::Snapshot::WaterClass::River;
	MakeShore(add_tile(5, 4, TileClass::Water)); expected.terrain.back().water = World3D::Snapshot::WaterClass::Sea; expected.terrain.back().coast = true;
	MakeRoadNormal(add_tile(2, 5, TileClass::Road), ROAD_X, ROADTYPE_ROAD, ROADTYPE_TRAM, TownID::Invalid(), OWNER_NONE, OWNER_NONE);
	SetRoadBits(TileXY(2, 5), ROAD_Y, RoadTramType::Tram);
	expected.infrastructure.back().road_bits = 15; expected.infrastructure.back().road_type = 0; expected.infrastructure.back().tram_type = 1;
	expected.infrastructure.back().road_connections = 10; expected.infrastructure.back().tram_connections = 5;
	MakeRoadCrossing(add_tile(3, 5, TileClass::Road), OWNER_NONE, OWNER_NONE, OWNER_NONE, Axis::X, RAILTYPE_RAIL, ROADTYPE_ROAD, INVALID_ROADTYPE, TownID::Invalid());
	SetCrossingBarred(TileXY(3, 5), true);
	expected.infrastructure.back().road_bits = 10; expected.infrastructure.back().rail_bits = 2;
	expected.infrastructure.back().road_type = 0; expected.infrastructure.back().rail_type = 0;
	expected.infrastructure.back().road_connections = 10;
	expected.devices.back().crossing = true; expected.devices.back().crossing_barred = true;
	expected.devices.back().owner = OWNER_NONE.base();
	MakeRoadDepot(add_tile(4, 5, TileClass::Road), OWNER_NONE, DepotID{2}, DiagDirection::SW, ROADTYPE_ROAD);
	expected.infrastructure.back().road_type = 0; expected.infrastructure.back().road_connections = 2;
	expected.structures.push_back({expected.terrain.back().key, 4, 5, StructureClass::RoadDepot, 0, 2});
	expected.structures.back().owner = OWNER_NONE.base();
	MakeRailNormal(add_tile(2, 6, TileClass::Railway), OWNER_NONE, TrackBits{Track::X}, RAILTYPE_RAIL);
	SetHasSignals(TileXY(2, 6), true); SetPresentSignals(TileXY(2, 6), 12); SetSignalStates(TileXY(2, 6), 8);
	expected.infrastructure.back().rail_bits = 1; expected.infrastructure.back().rail_type = 0;
	expected.devices.back().signal_bits = 12; expected.devices.back().signal_states = 8;
	expected.devices.back().owner = OWNER_NONE.base();
	MakeRailDepot(add_tile(3, 6, TileClass::Railway), OWNER_NONE, DepotID{3}, DiagDirection::NW, RAILTYPE_RAIL);
	expected.infrastructure.back().rail_type = 0;
	expected.structures.push_back({expected.terrain.back().key, 3, 6, StructureClass::RailDepot, 0, 3});
	expected.structures.back().owner = OWNER_NONE.base();
	for (uint8_t type = 0; type < 9; ++type) {
		const uint32_t x = 2 + (type % 5) * 2, y = 7 + (type / 5) * 2;
		const auto tile = add_tile(x, y, TileClass::Station);
		REQUIRE(BaseStation::CanAllocateItem());
		BaseStation *station = type >= 6 ? static_cast<BaseStation *>(Waypoint::Create(tile)) : static_cast<BaseStation *>(Station::Create(tile));
		context.generations[{RenderObjectCategory::Station, station->index.base()}] = 17;
		switch (type) {
			case 0: MakeRailStation(tile, OWNER_NONE, station->index, Axis::X, 0, RAILTYPE_RAIL); break;
			case 1: MakeAirport(tile, OWNER_NONE, station->index, 0, ::WaterClass::Invalid); break;
			case 2: MakeRoadStop(tile, OWNER_NONE, station->index, RoadStopType::Truck, ROADTYPE_ROAD, INVALID_ROADTYPE, DiagDirection::NE); break;
			case 3: MakeRoadStop(tile, OWNER_NONE, station->index, RoadStopType::Bus, ROADTYPE_ROAD, INVALID_ROADTYPE, DiagDirection::NE); break;
			case 4: MakeOilrig(tile, station->index, ::WaterClass::Sea); break;
			case 5: MakeDock(tile, OWNER_NONE, station->index, DiagDirection::NE, ::WaterClass::Canal); break;
			case 6: MakeBuoy(tile, station->index, ::WaterClass::River); break;
			case 7: MakeRailWaypoint(tile, OWNER_NONE, station->index, Axis::X, 0, RAILTYPE_RAIL); break;
			case 8: MakeDriveThroughRoadStop(tile, OWNER_NONE, OWNER_NONE, OWNER_NONE, station->index, StationType::RoadWaypoint, ROADTYPE_ROAD, INVALID_ROADTYPE, Axis::X); break;
		}
		expected.structures.push_back({{RenderObjectCategory::Station, station->index.base(), 17}, x, y,
			type == 1 ? StructureClass::Airport : StructureClass::Station, type, static_cast<uint8_t>(type == 8 ? 4 : 0)});
		expected.structures.back().owner = OWNER_NONE.base();
		if (type == 0 || type == 7) expected.infrastructure.back().rail_type = 0;
		if (type == 0) expected.infrastructure.back().rail_bits = 1;
		if (type == 2 || type == 3 || type == 8) expected.infrastructure.back().road_type = 0;
		if (type == 2 || type == 3) expected.infrastructure.back().road_connections = 8;
		if (type == 8) expected.infrastructure.back().road_connections = 10;
		if (type == 4) expected.terrain.back().water = World3D::Snapshot::WaterClass::Sea;
		if (type == 6) expected.terrain.back().water = World3D::Snapshot::WaterClass::River;
		if (type == 5) {
			add_tile(x - 1, y, TileClass::Station); expected.terrain.back().water = World3D::Snapshot::WaterClass::Canal;
			expected.structures.push_back({{RenderObjectCategory::Station, station->index.base(), 17}, x - 1, y, StructureClass::Station, 5, 4});
			expected.structures.back().owner = OWNER_NONE.base();
		}
	}
	REQUIRE(Town::CanAllocateItem()); const auto *town = Town::Create(TileXY(1, 10));
	for (const auto &[x, y, id] : {std::tuple{2U, 10U, 0x14U}, {2U, 11U, 0x15U}, {3U, 10U, 0x16U}, {3U, 11U, 0x17U}}) {
		MakeHouseTile(add_tile(x, y, TileClass::House), town->index, 0, 2, id, 0, false);
	}
	context.generations[{RenderObjectCategory::House, 642}] = 19;
	expected.structures.push_back({{RenderObjectCategory::House, 642, 19}, 2, 10, StructureClass::House, 0x14, 2, 2, 2, 2});
	REQUIRE(Industry::CanAllocateItem()); auto *industry = Industry::Create(TileXY(12, 10)); industry->type = 5;
	MakeIndustry(add_tile(12, 10, TileClass::Industry), industry->index, 0, 0, ::WaterClass::Invalid);
	SetIndustryConstructionStage(TileXY(12, 10), 2);
	context.generations[{RenderObjectCategory::Industry, industry->index.base()}] = 23;
	expected.structures.push_back({{RenderObjectCategory::Industry, industry->index.base(), 23}, 12, 10, StructureClass::Industry, 5, 0, 1, 1, 2});
	expected.structures.back().industry_gfx = 0;
	REQUIRE(Object::CanAllocateItem()); auto *object = Object::Create();
	object->type = OBJECT_HQ; object->location = TileArea(TileXY(8, 10), 2, 2); object->view = 3;
	for (uint32_t y = 10; y < 12; ++y) for (uint32_t x = 8; x < 10; ++x) MakeObject(add_tile(x, y, TileClass::Object), OWNER_NONE, object->index, ::WaterClass::Invalid, 0);
	context.generations[{RenderObjectCategory::Object, object->index.base()}] = 29;
	expected.structures.push_back({{RenderObjectCategory::Object, object->index.base(), 29}, 8, 10, StructureClass::Object, 4, 3, 2, 2, 0});
	expected.structures.back().owner = OWNER_NONE.base();
	MakeRoadTunnel(add_tile(2, 12, TileClass::TunnelBridge), OWNER_NONE, DiagDirection::SE, ROADTYPE_ROAD, INVALID_ROADTYPE);
	expected.infrastructure.back().road_type = 0; expected.infrastructure.back().road_bits = 5;
	expected.infrastructure.back().road_connections = 5;
	expected.structures.push_back({expected.terrain.back().key, 2, 12, StructureClass::TunnelPortal, 0, 1});
	MakeRailTunnel(add_tile(3, 12, TileClass::TunnelBridge), OWNER_NONE, DiagDirection::NE, RAILTYPE_RAIL);
	expected.infrastructure.back().rail_type = 0; expected.infrastructure.back().rail_bits = 1;
	expected.structures.push_back({expected.terrain.back().key, 3, 12, StructureClass::TunnelPortal, 0, 0});
	MakeRailBridgeRamp(add_tile(2, 13, TileClass::TunnelBridge), OWNER_NONE, 0, DiagDirection::SW, RAILTYPE_RAIL);
	expected.infrastructure.back().rail_type = 0; expected.infrastructure.back().rail_bits = 1;
	expected.infrastructure.back().has_bridge = true; expected.infrastructure.back().bridge_ramp = true;
	expected.infrastructure.back().bridge_axis = 0; expected.infrastructure.back().bridge_height = 1; expected.infrastructure.back().bridge_transport = 0;
	SetBridgeMiddle(add_tile(3, 13, TileClass::Clear), Axis::X);
	expected.terrain.back().ground = GroundClass::Grass; expected.terrain.back().density = 3;
	expected.infrastructure.back().has_bridge = true; expected.infrastructure.back().bridge_axis = 0;
	expected.infrastructure.back().bridge_height = 1; expected.infrastructure.back().bridge_transport = 0;
	MakeRailBridgeRamp(add_tile(4, 13, TileClass::TunnelBridge), OWNER_NONE, 0, DiagDirection::NE, RAILTYPE_RAIL);
	expected.infrastructure.back().rail_type = 0; expected.infrastructure.back().rail_bits = 1;
	expected.infrastructure.back().has_bridge = true; expected.infrastructure.back().bridge_ramp = true;
	expected.infrastructure.back().bridge_axis = 0; expected.infrastructure.back().bridge_height = 1; expected.infrastructure.back().bridge_transport = 0;
	MakeRoadBridgeRamp(add_tile(6, 13, TileClass::TunnelBridge), OWNER_NONE, OWNER_NONE, OWNER_NONE, 0, DiagDirection::SE, ROADTYPE_ROAD, INVALID_ROADTYPE);
	expected.infrastructure.back().road_type = 0; expected.infrastructure.back().road_bits = 5;
	expected.infrastructure.back().road_connections = 5;
	expected.infrastructure.back().has_bridge = true; expected.infrastructure.back().bridge_ramp = true;
	expected.infrastructure.back().bridge_axis = 1; expected.infrastructure.back().bridge_height = 1; expected.infrastructure.back().bridge_transport = 1;
	// Complete former single-portal fixtures for owned W42 route endpoints.
	MakeRoadTunnel(add_tile(2,15,TileClass::TunnelBridge),OWNER_NONE,DiagDirection::NW,ROADTYPE_ROAD,INVALID_ROADTYPE);
	expected.infrastructure.back().road_type=0;expected.infrastructure.back().road_bits=5;expected.infrastructure.back().road_connections=5;
	expected.structures.push_back({expected.terrain.back().key,2,15,StructureClass::TunnelPortal,0,3});
	MakeRailTunnel(add_tile(1,12,TileClass::TunnelBridge),OWNER_NONE,DiagDirection::SW,RAILTYPE_RAIL);
	expected.infrastructure.back().rail_type=0;expected.infrastructure.back().rail_bits=1;
	expected.structures.push_back({expected.terrain.back().key,1,12,StructureClass::TunnelPortal,0,2});
	SetBridgeMiddle(add_tile(6,14,TileClass::Clear),Axis::Y);
	expected.terrain.back().ground=GroundClass::Grass;expected.terrain.back().density=3;
	expected.infrastructure.back().has_bridge=true;expected.infrastructure.back().bridge_axis=1;expected.infrastructure.back().bridge_height=1;expected.infrastructure.back().bridge_transport=1;
	MakeRoadBridgeRamp(add_tile(6,15,TileClass::TunnelBridge),OWNER_NONE,OWNER_NONE,OWNER_NONE,0,DiagDirection::NW,ROADTYPE_ROAD,INVALID_ROADTYPE);
	expected.infrastructure.back().road_type=0;expected.infrastructure.back().road_bits=5;expected.infrastructure.back().road_connections=5;
	expected.infrastructure.back().has_bridge=true;expected.infrastructure.back().bridge_ramp=true;expected.infrastructure.back().bridge_axis=1;expected.infrastructure.back().bridge_height=1;expected.infrastructure.back().bridge_transport=1;
	for(auto &f:expected.infrastructure) {
		const bool road_tunnel=f.x==2 && (f.y==12 || f.y==15),rail_tunnel=f.y==12 && (f.x==1 || f.x==3);
		const bool rail_bridge=f.y==13 && f.x>=2 && f.x<=4,road_bridge=f.x==6 && f.y>=13 && f.y<=15;
		if(!road_tunnel && !rail_tunnel && !rail_bridge && !road_bridge)continue;
		const bool tunnel=road_tunnel || rail_tunnel,road=road_tunnel || road_bridge;
		RouteSpan span;span.start=f.y*64+f.x;span.height=tunnel?0:1;span.tunnel=tunnel;span.type=tunnel?255:0;span.transport=road?1:0;span.rail_type=road?255:0;span.road_type=road?0:63;
		if(road_tunnel){span.end=(f.y==12?15:12)*64+2;span.direction=f.y==12?1:3;}
		if(rail_tunnel){span.end=12*64+(f.x==1?3:1);span.direction=f.x==1?2:0;}
		if(rail_bridge){span.end=13*64+(f.x==2?4:2);span.direction=f.x==2?2:0;}
		if(road_bridge){span.end=(f.y==13?15:13)*64+6;span.direction=f.y==13?1:3;}
		if((rail_bridge && f.x==3) || (road_bridge && f.y==14)){span.start=rail_bridge?13*64+2:13*64+6;span.end=rail_bridge?13*64+4:15*64+6;span.direction=rail_bridge?2:1;span.pillars=15;f.overhead=span;}else f.portal=span;
	}
	add_tile(14, 14, TileClass::Clear); SetTileHeight(TileXY(14, 14), 1);
	expected.terrain.back().ground = GroundClass::Grass; expected.terrain.back().density = 3; expected.terrain.back().slope = 8;
	expected.infrastructure.back().surface_slope = 8;
	ChunkSnapshot captured = OpenTTDWorldSource(context).ReadChunk({0, 0});
	const auto edge = OpenTTDWorldSource(context).ReadChunk({3, 3});
	CheckTileRecords(edge.terrain, std::vector<TerrainRecord>{{{RenderObjectCategory::Tile, 4095, 13}, 63, 63, 0, 0, TileClass::Void}});
	auto check = [&] {
		CheckTileRecords(captured.terrain, expected.terrain); CheckTileRecords(captured.infrastructure, expected.infrastructure);
		CheckTileRecords(captured.devices, expected.devices); CheckTileRecords(captured.structures, expected.structures); CheckTileRecords(captured.vegetation, expected.vegetation);
		CHECK(captured.structures.size() == expected.structures.size());
		CHECK(captured.vegetation.size() == 5);
	};
	check();
	uint32_t classes = 1U << static_cast<uint8_t>(edge.terrain.back().tile_class), grounds = 0, trees = 0, waters = 0, stations = 0;
	for (const auto &r : captured.terrain) {
		REQUIRE(r.tile_class != TileClass::Unknown); classes |= 1U << static_cast<uint8_t>(r.tile_class);
		if (r.ground != GroundClass::Unknown) grounds |= 1U << static_cast<uint8_t>(r.ground);
		if (r.tree_ground != TreeGroundClass::Unknown) trees |= 1U << static_cast<uint8_t>(r.tree_ground);
		if (r.water != World3D::Snapshot::WaterClass::Unknown) waters |= 1U << static_cast<uint8_t>(r.water);
	}
	for (const auto &r : captured.structures) if (r.kind == StructureClass::Station || r.kind == StructureClass::Airport) stations |= 1U << r.type_id;
	CHECK(classes == 0x7ff); CHECK(grounds == 0x1f); CHECK(trees == 0x1f); CHECK(waters == 7); CHECK(stations == 0x1ff);
	for (auto tile : Map::Iterate()) if (IsInnerTile(tile)) MakeClear(tile, ClearGround::Grass, 0);
	_station_pool.CleanPool(); _industry_pool.CleanPool(); _object_pool.CleanPool(); _town_pool.CleanPool();
	check(); // No native pointer/lifetime can affect the captured packet.
}
