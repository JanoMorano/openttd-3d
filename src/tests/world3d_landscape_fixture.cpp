/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/snapshot/openttd_world_source.h"
#include "../map_func.h"
#include "../3rdparty/nlohmann/json.hpp"
#include "../clear_map.h"
#include "../bridge_map.h"
#include "../void_map.h"
#include "../water_map.h"
#include "../water.h"
#include "../road.h"
#include "../road_map.h"
#include "../engine_base.h"
#include "../tree_map.h"
#include "../town.h"
#include "../industry.h"
#include "../station_base.h"
#include "../object_base.h"
#include "../vehicle_base.h"
#include "../landscape.h"
#include "../tile_cmd.h"
#include "../settings_type.h"
#include "../settings_func.h"
#include "../saveload/saveload_func.h"
#include "../fileio_func.h"
#include "../core/random_func.hpp"
#include "../timer/timer_game_calendar.h"
#include "../timer/timer_game_economy.h"
#include "../gfx_func.h"
#include "../table/sprites.h"
#include "mock_environment.h"
#include <filesystem>
#include <fstream>
#include <set>
#include "../safeguards.h"
using nlohmann::json;
using namespace World3D;
namespace FS=std::filesystem;
namespace {
constexpr std::array<uint8_t,19> FixtureSlopes{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30};
constexpr std::array<std::array<int,4>,19> FixtureCorners{{{0,0,0,0},{1,0,0,0},{0,1,0,0},{1,1,0,0},{0,0,1,0},{1,0,1,0},{0,1,1,0},{1,1,1,0},{0,0,0,1},{1,0,0,1},{0,1,0,1},{1,1,0,1},{0,0,1,1},{1,0,1,1},{0,1,1,1},{1,2,1,0},{2,1,0,1},{1,0,1,2},{0,1,2,1}}};
constexpr std::array<std::pair<int,int>,4> Corners{{{1,0},{1,1},{0,1},{0,0}}};
void Stamp(int x,int y,size_t slope,bool coast)
{
	std::vector<std::array<int,3>> anchors;
	for (size_t c=0;c<4;++c) anchors.push_back({x+Corners[c].first,y+Corners[c].second,(coast?0:8)+FixtureCorners[slope][c]});
	if (coast) {
		bool edge=false;
		for (size_t c=0;c<4 && !edge;++c) if (!FixtureCorners[slope][c] && !FixtureCorners[slope][(c+1)%4]) {
			const std::array<std::pair<int,int>,4> neighbors{{{1,0},{0,1},{-1,0},{0,-1}}}; const auto [dx,dy]=neighbors[c]; for (auto [cx,cy]:Corners) anchors.push_back({x+dx+cx,y+dy+cy,0}); edge=true;
		}
		if (!edge) for (size_t c=0;c<4;++c) if (!FixtureCorners[slope][c]) { const std::array<std::pair<int,int>,4> neighbors{{{1,-1},{1,1},{-1,1},{-1,-1}}}; const auto [dx,dy]=neighbors[c]; for (auto [cx,cy]:Corners) anchors.push_back({x+dx+cx,y+dy+cy,0}); break; }
	}
	const int radius=coast?10:4;
	for (int py=y-radius;py<=y+radius;++py) for (int px=x-radius;px<=x+radius;++px) {
		int h=TileHeight(TileXY(px,py)); for (auto a:anchors) { const int distance=std::abs(px-a[0])+std::abs(py-a[1]); h=coast?std::min(h,a[2]+distance):std::max(h,a[2]-distance); } SetTileHeight(TileXY(px,py),h);
	}
}
json BuildNativeLandscapeFixture()
{
	MockEnvironment::Instance(); SetMouseCursor(SPR_CURSOR_MOUSE,PAL_NONE);
	LoadFromConfig(false); _settings_game=_settings_newgame; _game_mode=GameMode::Editor;
	_settings_game.game_creation.map_x=_settings_game.game_creation.map_y=9; _settings_game.game_creation.generation_seed=202512; _settings_game.game_creation.landscape=LandscapeType::Temperate; _settings_game.game_creation.world_presentation=WorldPresentation::Voxel; _settings_game.construction.freeform_edges=true;
	SetRandomSeed(202512); TimerGameCalendar::SetDate(TimerGameCalendar::ConvertYMDToDate(TimerGameCalendar::Year{1950},0,1),0); TimerGameEconomy::SetDate(TimerGameEconomy::ConvertYMDToDate(TimerGameEconomy::Year{1950},0,1),0);
	Map::Allocate(512,512); ResetRoadTypes(); _engine_mngr.ResetToDefaultMapping();
	for (auto tile:Map::Iterate()) { const int x=TileX(tile),y=TileY(tile); if (IsInnerTile(tile)) MakeClear(tile,ClearGround::Grass,3); else MakeVoid(tile); const int distance=std::max({96-x,x-128,240-y,y-272,0}); SetTileHeight(tile,std::min(8,distance)); }
	json samples=json::array(); size_t coast_index=0;
	for (size_t i=0;i<FixtureSlopes.size();++i) {
		const int x=240+6*(i%8),y=320+6*(i/8); Stamp(x,y,i,false); samples.push_back({{"kind","terrain"},{"x",x},{"y",y},{"slope",FixtureSlopes[i]}});
		if (FixtureSlopes[i] && FixtureSlopes[i]!=5 && FixtureSlopes[i]!=10) { const int cx=64+24*(coast_index%8),cy=96+24*(coast_index/8); Stamp(cx,cy,i,true); samples.push_back({{"kind","coast"},{"x",cx},{"y",cy},{"slope",FixtureSlopes[i]}}); ++coast_index; }
	}
	Stamp(255,352,1,false);
	for (int x:{256,272,288}) Stamp(x,304,1,false);
	ConvertGroundTilesIntoWaterTiles();
	for (uint8_t bits=1;bits<16;++bits) MakeRoadNormal(TileXY(208+4*(bits%8),288+4*(bits/8)),static_cast<RoadBits>(bits),ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid(),OWNER_NONE,OWNER_NONE);
	for (int x=224;x<=320;++x) MakeRoadNormal(TileXY(x,264),ROAD_X,ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid(),OWNER_NONE,OWNER_NONE);
	/* On SLOPE_W, NW+SW stays on a leveled foundation; straight X/Y require inclined foundations. */
	MakeRoadNormal(TileXY(256,304),RoadBits{RoadBit::NW,RoadBit::SW},ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid(),OWNER_NONE,OWNER_NONE);
	MakeRoadNormal(TileXY(272,304),ROAD_X,ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid(),OWNER_NONE,OWNER_NONE);
	MakeRoadNormal(TileXY(288,304),ROAD_Y,ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid(),OWNER_NONE,OWNER_NONE);
	for (uint count=1;count<=4;++count) for (uint8_t growth=0;growth<7;++growth) MakeTree(TileXY(240+3*growth,240+3*(count-1)),TREE_TEMPERATE,count-1,TreeGrowthStage(growth),TreeGround::Grass,3);
	for (uint x=254;x<=258;++x) MakeTree(TileXY(x,256),TREE_TEMPERATE,3,TreeGrowthStage::Grown,TreeGround::Grass,3);
	MakeTree(TileXY(264,256),TREE_TEMPERATE,0,TreeGrowthStage::Grown,TreeGround::Grass,3);
	return samples;
}
Snapshot::TileClass FixtureClass(TileType type)
{
	switch (type) { case TileType::Clear:return Snapshot::TileClass::Clear; case TileType::Road:return Snapshot::TileClass::Road; case TileType::Trees:return Snapshot::TileClass::Trees; case TileType::Water:return Snapshot::TileClass::Water; case TileType::Void:return Snapshot::TileClass::Void; default:return Snapshot::TileClass::Unknown; }
}
}
TEST_CASE("W09-022 generate rail free native landscape and independently enumerate every source case","[.world3d-native]")
{
	const char *destination=std::getenv("WORLD3D_LANDSCAPE_FIXTURE_OUTPUT"); REQUIRE(destination); const FS::path output(destination); REQUIRE(output.is_absolute()); REQUIRE(FS::is_directory(output));
	const auto samples=BuildNativeLandscapeFixture();
	REQUIRE(Map::SizeX()==512);
	REQUIRE(Map::SizeY()==512);
	REQUIRE(Town::GetNumItems()==0); REQUIRE(Industry::GetNumItems()==0); REQUIRE(BaseStation::GetNumItems()==0); REQUIRE(Object::GetNumItems()==0); REQUIRE(Vehicle::GetNumItems()==0);
	std::map<uint8_t,uint32_t> slopes,coasts,roads,counts,growth; std::map<std::string,uint32_t> foundations; json native=json::array(),runs=json::array(); json previous; uint32_t run=0;
	for (auto tile:Map::Iterate()) {
		const auto type=GetTileType(tile); REQUIRE(FixtureClass(type)!=Snapshot::TileClass::Unknown); const auto [slope,base]=GetTileSlopeZ(tile); const auto [surface,height]=GetFoundationSlope(tile); const bool road=type==TileType::Road,tree=type==TileType::Trees;
		REQUIRE_FALSE(IsBridgeAbove(tile)); if (road) { REQUIRE(IsNormalRoad(tile)); REQUIRE(GetRoadTypeRoad(tile)==ROADTYPE_ROAD); REQUIRE(GetRoadTypeTram(tile)==INVALID_ROADTYPE); }
		if (type==TileType::Water) REQUIRE(GetWaterClass(tile)==WaterClass::Sea);
		if (type==TileType::Clear) REQUIRE(GetClearGround(tile)!=ClearGround::Fields);
		const uint8_t bits=road?GetRoadBits(tile,RoadTramType::Road).base():0,trees=tree?GetTreeCount(tile):0,stage=tree?to_underlying(GetTreeGrowth(tile)):255;
		if (type!=TileType::Void) ++slopes[uint8_t(slope)]; if (IsCoastTile(tile)) ++coasts[uint8_t(slope)]; if (road) ++roads[bits]; else if (type==TileType::Clear) ++roads[0]; ++counts[trees]; if (tree) ++growth[stage];
		if (road) { const auto foundation=_tile_type_procs[type]->get_foundation_proc(tile,slope); const auto name=foundation==Foundation::None?"none":foundation==Foundation::Leveled?"leveled":foundation==Foundation::InclinedX?"inclined_x":foundation==Foundation::InclinedY?"inclined_y":"invalid"; REQUIRE(std::string_view(name)!="invalid"); ++foundations[name]; }
		json record=json::array({uint8_t(FixtureClass(type)),base,uint8_t(slope),IsCoastTile(tile),bits,trees,stage,height,uint8_t(surface)}); native.push_back(record);
		if (record==previous) ++run; else { if (run) runs.push_back({run,previous}); previous=record; run=1; }
	} if (run) runs.push_back({run,previous});
	for (auto slope:FixtureSlopes) REQUIRE(slopes[slope]>0); for (auto slope:{1,2,3,4,6,7,8,9,11,12,13,14,23,27,29,30}) REQUIRE(coasts[slope]>0); REQUIRE(slopes.size()==19); REQUIRE(coasts.size()==16);
	for (uint8_t i=0;i<16;++i) REQUIRE(roads[i]>0); for (uint8_t i=0;i<=4;++i) REQUIRE(counts[i]>0); for (uint8_t i=0;i<7;++i) REQUIRE(growth[i]>0); for (const char *name:{"none","leveled","inclined_x","inclined_y"}) { CAPTURE(name); REQUIRE(foundations[name]>0); }
	for (const auto &sample:samples) { const auto tile=TileXY(sample["x"].get<uint32_t>(),sample["y"].get<uint32_t>()); CHECK(uint8_t(GetTileSlope(tile))==sample["slope"].get<uint8_t>()); if (sample["kind"]=="coast") CHECK(IsCoastTile(tile)); }
	Snapshot::SourceCaptureContext context; context.revision=1; for (auto tile:Map::Iterate()) context.generations[{RenderObjectCategory::Tile,TileIndex(tile).base()}]=1; Snapshot::OpenTTDWorldSource source(std::move(context)); uint64_t compared=0; bool equal=true;
	for (uint32_t cy=0;cy<32;++cy) for (uint32_t cx=0;cx<32;++cx) {
		const auto chunk=source.ReadChunk({cx,cy}); REQUIRE(chunk.structures.empty());
		for (const auto &v:chunk.vegetation) { const auto &n=native.at(v.y*512+v.x); equal &= v.tree_count==n[5].get<uint8_t>() && v.growth==n[6].get<uint8_t>(); }
		for (size_t i=0;i<chunk.terrain.size();++i) {
			const auto &t=chunk.terrain[i]; if (t.x/16!=cx || t.y/16!=cy) continue; const auto &n=native.at(t.y*512+t.x); const auto &f=chunk.infrastructure[i]; const auto &d=chunk.devices[i];
			equal &= uint8_t(t.tile_class)==n[0].get<uint8_t>() && t.base_height==n[1].get<uint8_t>() && t.slope==n[2].get<uint8_t>() && t.coast==n[3].get<bool>() && f.road_bits==n[4].get<uint8_t>() && f.surface_base_height==n[7].get<uint8_t>() && f.surface_slope==n[8].get<uint8_t>() && t.key.authoritative_id==t.y*512+t.x && t.key.generation==1 && f.fence_edges==0 && d.signal_bits==0 && !d.crossing; ++compared;
		}
	}
	CHECK(compared==262144); REQUIRE(equal); REQUIRE(source.ReadEntities().vehicles.empty()); REQUIRE(source.ReadEntities().effects.empty());
	json semantic{{"schema_version",1},{"id","landscape-vs1-512"},{"seed",202512},{"width",512},{"height",512},{"climate","temperate"},{"compared_tiles",compared},{"terrain_slope_counts",slopes},{"coast_slope_counts",coasts},{"road_bits_counts",roads},{"tree_count_counts",counts},{"tree_growth_counts",growth},{"road_foundation_counts",foundations},{"samples",samples},{"rle_columns",{"tile_class","base_height","slope","coast","road_bits","tree_count","tree_growth","surface_base_height","surface_slope"}},{"native_tile_runs",runs}};
	semantic["forbidden_counts"]={{"towns",0},{"industries",0},{"stations",0},{"houses",0},{"objects",0},{"vehicles",0},{"effects",0},{"rail",0},{"tram",0},{"bridges",0},{"tunnels",0},{"canals",0},{"locks",0},{"rivers",0},{"fields",0},{"fences",0},{"devices",0}};
	/* A fresh Catch process does not run the application's path initialization. */
	_valid_searchpaths={Searchpath::WorkingDir};
	{ auto probe=FioFOpenFile((output/"save-path-probe").string(),"wb",Subdirectory::None); REQUIRE(probe.has_value()); }
	_savegame_format="lzma:2"; REQUIRE(SaveOrLoad((output/"landscape-vs1-512.sav").string(),SaveLoadOperation::Save,DetailedFileType::GameFile,Subdirectory::None,false)==SaveLoadResult::Ok);
	std::ofstream file(output/"landscape-vs1-512.world3d.json"); file<<semantic.dump(2)<<'\n'; file.close(); REQUIRE(file);
}
