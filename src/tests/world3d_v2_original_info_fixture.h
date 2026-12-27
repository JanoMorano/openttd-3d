/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/* Native test helpers only; original commands author the fixture. */
#include "../world3d/picking/object_inspection.h"
#include "../station_base.h"
#include "../station_cmd.h"
#include "../station_map.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../road_cmd.h"
#include "../newgrf_roadstop.h"
#include "../depot_func.h"
#include "../object_base.h"
#include "../object_map.h"
#include "../town_map.h"
#include "../industry.h"
#include "../misc_cmd.h"
#include "../command_func.h"
#include "../core/random_func.hpp"
namespace {
struct OriginalInfoCase {
	std::string name;
	World3D::RenderObjectKey key;
	TileIndex tile;
	WindowClass window;
	uint32_t id;
};
std::vector<uint64_t> OriginalMapWords()
{
	std::vector<uint64_t> words;
	for(auto tile:Map::Iterate()) {
		words.push_back(uint64_t(tile.type())|uint64_t(tile.height())<<8|uint64_t(tile.m1())<<16|uint64_t(tile.m2())<<24|uint64_t(tile.m3())<<40|uint64_t(tile.m4())<<48|uint64_t(tile.m5())<<56);
		words.push_back(uint64_t(tile.m6())|uint64_t(tile.m7())<<8|uint64_t(tile.m8())<<16);
	}
	return words;
}
std::vector<OriginalInfoCase> OriginalInfoCases()
{
	using namespace World3D;
	OriginalNeed(Company::IsValidID(_local_company),"native loaded company missing");
	std::vector<TileIndex> reserved;
	for(TileIndex tile:Map::Iterate())if(IsTileType(tile,TileType::Station))reserved.push_back(tile);
	const auto place=[&](auto command) {
		for(TileIndex tile:Map::Iterate())if(IsValidTile(tile) && (IsTileType(tile,TileType::Clear)||IsTileType(tile,TileType::Water)) &&
			std::none_of(reserved.begin(),reserved.end(),[&](auto other){return std::abs(int(TileX(tile))-int(TileX(other)))<12 && std::abs(int(TileY(tile))-int(TileY(other)))<12;}) && command(DoCommandFlags{},tile).Succeeded()) {
			OriginalNeed(command(DoCommandFlag::Execute,tile).Succeeded(),"original fixture authoring failed");reserved.push_back(tile);return tile;
		}
		throw std::runtime_error("no native facility fixture site");
	};
	place([](auto flags,auto tile){return Command<Commands::BuildRoadStop>::Do(flags,tile,1,1,RoadStopType::Bus,false,DiagDirection::NW,ROADTYPE_ROAD,RoadStopClassID{0},0,StationID::Invalid(),true);});
	place([](auto flags,auto tile){return Command<Commands::BuildRoadStop>::Do(flags,tile,1,1,RoadStopType::Truck,false,DiagDirection::NW,ROADTYPE_ROAD,RoadStopClassID{0},0,StationID::Invalid(),true);});
	place([](auto flags,auto tile){return Command<Commands::BuildAirport>::Do(flags,tile,0,0,StationID::Invalid(),true);});
	place([](auto flags,auto tile){return Command<Commands::BuildDock>::Do(flags,tile,StationID::Invalid(),true);});
	const auto depot=place([](auto flags,auto tile){return Command<Commands::BuildRoadDepot>::Do(flags,tile,ROADTYPE_ROAD,DiagDirection::NW);});
	OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"native fixture snapshot missing");
	std::vector<OriginalInfoCase> cases;
	const auto add=[&](std::string name,RenderObjectCategory category,uint32_t id,TileIndex tile,WindowClass window,uint32_t number) {
		const auto key=Snapshot::CurrentSourceKey(category,id);OriginalNeed(key.IsValid(),"native fixture identity missing");cases.push_back({std::move(name),key,tile,window,number});
	};
	// Open flat land that no hill, tree or building hides from any side.
	const auto open=[](TileIndex tile){if(TileX(tile)<8 || TileY(tile)<8 || TileX(tile)+8>Map::SizeX() || TileY(tile)+8>Map::SizeY())return false;for(const auto near:TileArea(tile-TileDiffXY(4,4),9,9))if(!IsTileType(near,TileType::Clear) || TileHeight(near)!=TileHeight(tile) || GetTileSlope(near)!=SLOPE_FLAT)return false;return true;};
	for(TileIndex tile:Map::Iterate())if(IsValidTile(tile) && open(tile)) {add("land",RenderObjectCategory::Tile,tile.base(),tile,WindowClass::LandInfo,0);break;}
	for(const auto &[kind,name]:std::array<std::pair<StationFacility,const char *>,5>{{{StationFacility::Train,"train"},{StationFacility::BusStop,"bus"},{StationFacility::TruckStop,"truck"},{StationFacility::Airport,"airport"},{StationFacility::Dock,"dock"}}}) {
		const auto count=cases.size();
		for(const auto *station:Station::Iterate())if(station->facilities.Test(kind)) {add(name,RenderObjectCategory::Station,station->index.base(),station->xy,WindowClass::StationView,station->index.base());break;}
		OriginalNeed(cases.size()==count+1,std::string("native class missing: ")+name);
	}
	add("depot",RenderObjectCategory::Tile,depot.base(),depot,WindowClass::VehicleDepot,depot.base());
	for(TileIndex tile:Map::Iterate())if(IsValidTile(tile)&&IsHangarTile(tile)) {
		const auto *station=Station::GetByTile(tile);const auto canonical=station->airport.GetHangarTile(station->airport.GetHangarNum(tile));
		add("hangar",RenderObjectCategory::Station,station->index.base(),tile,WindowClass::VehicleDepot,canonical.base());break;
	}
	for(TileIndex tile:Map::Iterate())if(IsTileType(tile,TileType::House)) {add("house-town",RenderObjectCategory::House,tile.base(),tile,WindowClass::TownView,GetTownIndex(tile).base());break;}
	for(const auto *industry:Industry::Iterate()) {add("industry",RenderObjectCategory::Industry,industry->index.base(),industry->location.tile,WindowClass::IndustryView,industry->index.base());break;}
	for(bool hq:{false,true})for(const auto *object:Object::Iterate())if((object->type==OBJECT_HQ)==hq) {
		add(hq?"HQ":"object",RenderObjectCategory::Object,object->index.base(),object->location.tile,hq?WindowClass::Company:WindowClass::LandInfo,hq?GetTileOwner(object->location.tile).base():0);break;
	}
	OriginalNeed(cases.size()==12,"all twelve native information classes required");return cases;
}
}
