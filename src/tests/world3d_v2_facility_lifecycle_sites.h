/* OpenTTD-3D, GNU GPL version 2. Shared original-command lifecycle authoring. */
#ifndef WORLD3D_V2_FACILITY_LIFECYCLE_SITES_H
#define WORLD3D_V2_FACILITY_LIFECYCLE_SITES_H
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../station_cmd.h"
#include "../station_map.h"
#include "../rail_cmd.h"
#include "../road_cmd.h"
#include "../water_cmd.h"
#include "../waypoint_cmd.h"
#include "../landscape_cmd.h"
#include "../newgrf_station.h"
#include "../newgrf_roadstop.h"
#include "../timer/timer_game_calendar.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include <stdexcept>
namespace World3D::TestFixture {
enum class LifecycleKind { RailStation, BusStop, Airport, Dock, RailDepot, RoadDepot, ShipDepot, Buoy, Lock };
struct LifecycleSite {TileIndex tile;RenderObjectKey key;LifecycleKind kind;const char *name;};
inline CommandCost BuildLifecycleFacility(LifecycleKind kind,DoCommandFlags flags,TileIndex tile) {
	switch(kind) {
		case LifecycleKind::RailStation:return Command<Commands::BuildRailStation>::Do(flags,tile,RAILTYPE_RAIL,Axis::X,1,1,STAT_CLASS_DFLT,0,NEW_STATION,true);
		case LifecycleKind::BusStop:return Command<Commands::BuildRoadStop>::Do(flags,tile,1,1,RoadStopType::Bus,false,DiagDirection::NW,ROADTYPE_ROAD,ROADSTOP_CLASS_DFLT,0,NEW_STATION,true);
		case LifecycleKind::Airport:return Command<Commands::BuildAirport>::Do(flags,tile,0,0,NEW_STATION,true);
		case LifecycleKind::Dock:return Command<Commands::BuildDock>::Do(flags,tile,NEW_STATION,true);
		case LifecycleKind::RailDepot:return Command<Commands::BuildRailDepot>::Do(flags,tile,RAILTYPE_RAIL,DiagDirection::NW);
		case LifecycleKind::RoadDepot:return Command<Commands::BuildRoadDepot>::Do(flags,tile,ROADTYPE_ROAD,DiagDirection::NW);
		case LifecycleKind::ShipDepot:return Command<Commands::BuildShipDepot>::Do(flags,tile,Axis::X);
		case LifecycleKind::Buoy:return Command<Commands::BuildBuoy>::Do(flags,tile);
		case LifecycleKind::Lock:return Command<Commands::BuildLock>::Do(flags,tile);
	}return CMD_ERROR;
}
inline std::vector<LifecycleSite> CreateNativeLifecycleSites() {
	if(!Company::IsValidID(_current_company))throw std::runtime_error("facility lifecycle needs native company");
	AutoRestoreBackup funds(Company::Get(_current_company)->money,Money{1'000'000'000});
	AutoRestoreBackup expire(_settings_game.station.never_expire_airports,true);
	constexpr std::array names{"rail-station","bus-stop","airport","dock","rail-depot","road-depot","ship-depot","buoy","lock"};
	std::vector<LifecycleSite> sites;
	for(unsigned kind=0;kind<names.size();++kind) {
		TileIndex selected=INVALID_TILE;
		for(auto tile:Map::Iterate())if(TileX(tile)>7 && TileY(tile)>7 && TileX(tile)+8<Map::MaxX() && TileY(tile)+8<Map::MaxY() &&
			std::ranges::none_of(sites,[&](const auto &old){return std::abs(int(TileX(tile))-int(TileX(old.tile)))<12 && std::abs(int(TileY(tile))-int(TileY(old.tile)))<12;}) && BuildLifecycleFacility(static_cast<LifecycleKind>(kind),{},tile).Succeeded()){selected=tile;break;}
		if(selected==INVALID_TILE)throw std::runtime_error(std::string("no native lifecycle site: ")+names[kind]);
		if(BuildLifecycleFacility(static_cast<LifecycleKind>(kind),DoCommandFlag::Execute,selected).Failed())throw std::runtime_error(std::string("native lifecycle query/execute mismatch: ")+names[kind]);
		RenderObjectKey key;if(IsTileType(selected,TileType::Station))key=Snapshot::CurrentSourceKey(RenderObjectCategory::Station,GetStationIndex(selected).base());
		else key=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,(kind==6?GetShipDepotNorthTile(selected):selected).base());
		sites.push_back({selected,key,static_cast<LifecycleKind>(kind),names[kind]});
	}
	return sites;
}
}
#endif
