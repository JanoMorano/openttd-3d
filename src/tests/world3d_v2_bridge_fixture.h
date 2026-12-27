/* OpenTTD-3D, GNU GPL version 2. Command-authored NI/GPU bridge fixture. */
#ifndef WORLD3D_V2_BRIDGE_FIXTURE_H
#define WORLD3D_V2_BRIDGE_FIXTURE_H
#include "../command_func.h"
#include "../landscape_cmd.h"
#include "../terraform_cmd.h"
#include "../tunnelbridge_cmd.h"
#include "../bridge_map.h"
#include "../core/backup_type.hpp"
#include "../company_type.h"
#include "../company_base.h"
#include "../settings_type.h"
namespace {
template <typename Need> std::vector<TileIndex> PrepareBridgeSites(Need need)
{
	need(Company::GetNumItems()>0,"bridge fixture company missing");auto *owner=*Company::Iterate().begin();AutoRestoreBackup company(_current_company,owner->index);
	AutoRestoreBackup year(TimerGameCalendar::year,TimerGameCalendar::Year{2050});
	AutoRestoreBackup railtypes(owner->avail_railtypes,RailTypes{RAILTYPE_RAIL,RAILTYPE_ELECTRIC,RAILTYPE_MONO,RAILTYPE_MAGLEV});
	AutoRestoreBackup roadtypes(owner->avail_roadtypes,RoadTypes{ROADTYPE_ROAD,ROADTYPE_TRAM});
	{
		AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup editor_company(_current_company,CompanyID{OWNER_NONE});
		need(ExtractCommandCost(Command<Commands::ClearArea>::Do(DoCommandFlag::Execute,TileXY(58,57),TileXY(21,22),false)).Succeeded(),"native bridge fixture clear failed");
		need(ExtractCommandCost(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute,TileXY(58,57),TileXY(21,22),false,LevelMode::Level)).Succeeded(),"native bridge fixture level failed");
	}
	std::vector<TileIndex> heads;
	for(unsigned type=0;type<13;++type) {
		const unsigned x=24+10*(type%3),y=25+4*(type/3),length=type==1 || type==9?2:3,mode=type%6;
		const auto start=TileXY(x,y),end=TileXY(x+length+1,y);
		const auto result=Command<Commands::BuildBridge>::Do(DoCommandFlag::Execute,end,start,mode>=4?TransportType::Road:TransportType::Rail,BridgeType(type),mode>=4?INVALID_RAILTYPE:RailType(mode),mode==4?ROADTYPE_ROAD:mode==5?ROADTYPE_TRAM:INVALID_ROADTYPE);
		need(result.Succeeded(),"native bridge fixture build failed type"+std::to_string(type));heads.push_back(start);
	}
	// Original terraform commands make a one-level plateau, not illegal cliffs.
	{
		AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup editor_company(_current_company,CompanyID{OWNER_NONE});
		for(unsigned x=28;x<33;++x)for(unsigned y=50;y<53;++y)
			need(ExtractCommandCost(Command<Commands::TerraformLand>::Do(DoCommandFlag::Execute,TileXY(x,y),SLOPE_N,true)).Succeeded(),"native tunnel fixture terraform failed");
	}
	const auto start=TileXY(27,50);
	need(GetInclinedSlopeDirection(GetTileSlope(start))==DiagDirection::SW,"native tunnel fixture has wrong entrance slope");
	need(ExtractCommandCost(Command<Commands::BuildTunnel>::Do(DoCommandFlag::Execute,start,TransportType::Rail,RAILTYPE_RAIL,INVALID_ROADTYPE)).Succeeded(),"native tunnel fixture build failed");heads.push_back(start);
	return heads;
}
}
#endif
