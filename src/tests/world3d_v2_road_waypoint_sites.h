/* OpenTTD-3D, GNU GPL version 2. Shared original-command road waypoint fixture. */
#ifndef WORLD3D_V2_ROAD_WAYPOINT_SITES_H
#define WORLD3D_V2_ROAD_WAYPOINT_SITES_H
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../road_cmd.h"
#include "../station_map.h"
#include "../waypoint_cmd.h"
#include "../landscape_cmd.h"
#include "../terraform_cmd.h"
#include "../newgrf_roadstop.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "table/strings.h"
namespace World3D::TestFixture {
struct RoadWaypointSite {TileIndex head,middle,last;RenderObjectKey key;uint8_t mode,axis;};
template<typename Need> std::vector<RoadWaypointSite> CreateRoadWaypointSites(Need need) {
	need(Company::IsValidID(_current_company),"road waypoint company missing");auto *owner=Company::Get(_current_company);AutoRestoreBackup funds(owner->money,Money{1'000'000'000});AutoRestoreBackup available(owner->avail_roadtypes,RoadTypes{ROADTYPE_ROAD,ROADTYPE_TRAM});
	{
		AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup actor(_current_company,CompanyID{OWNER_NONE});
		need(ExtractCommandCost(Command<Commands::ClearArea>::Do(DoCommandFlag::Execute,TileXY(206,112),TileXY(178,80),false)).Succeeded(),"road waypoint clear failed");
		const auto level=ExtractCommandCost(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute,TileXY(206,112),TileXY(178,80),false,LevelMode::Level));need(level.Succeeded() || level.GetErrorMessage()==STR_ERROR_ALREADY_LEVELLED,"road waypoint level failed");
		need(ExtractCommandCost(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute,TileXY(206,112),TileXY(178,80),false,LevelMode::Raise)).Succeeded(),"road waypoint raised land failed");
	}
	std::vector<RoadWaypointSite> sites;
	for(uint8_t axis=0;axis<2;++axis)for(uint8_t mode=0;mode<3;++mode) {
		const auto head=TileXY(180+8*mode,86+10*axis);const auto step=TileOffsByAxis(OtherAxis(static_cast<Axis>(axis)));const uint8_t width=axis?3:1,height=axis?1:3;
		for(const auto tile:TileArea(head,width,height))for(const auto type:{ROADTYPE_ROAD,ROADTYPE_TRAM})if((type==ROADTYPE_ROAD && mode!=1) || (type==ROADTYPE_TRAM && mode!=0))
			need(Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute,tile,axis?ROAD_Y:ROAD_X,type,DisallowedRoadDirections{},TownID::Invalid()).Succeeded(),"road waypoint native support failed");
		need(Command<Commands::BuildRoadWaypoint>::Do({},head,static_cast<Axis>(axis),width,height,ROADSTOP_CLASS_WAYP,0,NEW_STATION,true).Succeeded(),"road waypoint native query failed");
		need(Command<Commands::BuildRoadWaypoint>::Do(DoCommandFlag::Execute,head,static_cast<Axis>(axis),width,height,ROADSTOP_CLASS_WAYP,0,NEW_STATION,true).Succeeded(),"road waypoint native execute failed");
		sites.push_back({head,head+step,head+2*step,Snapshot::CurrentSourceKey(RenderObjectCategory::Station,GetStationIndex(head).base()),mode,axis});
	}
	return sites;
}
}
#endif
