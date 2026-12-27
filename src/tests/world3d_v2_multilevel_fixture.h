/* OpenTTD-3D, GNU GPL version 2. Native-legal stacked route fixture. */
#ifndef WORLD3D_V2_MULTILEVEL_FIXTURE_H
#define WORLD3D_V2_MULTILEVEL_FIXTURE_H
#include "world3d_v2_bridge_fixture.h"
#include "../tunnelbridge_map.h"
#include "../signal_func.h"
#include "../table/strings.h"
namespace {
template<typename Need> TileIndex PrepareStackedTunnelSite(Need need)
{
	const auto lower=TileXY(27,50),start=TileXY(27,45),end=TileXY(27,57);
	need(IsTunnelTile(lower),"stacked fixture needs existing native tunnel");
	{
		AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup actor(_current_company,CompanyID{OWNER_NONE});
		for(const auto &zone:std::array{std::pair{TileXY(24,42),TileXY(30,49)},std::pair{TileXY(24,54),TileXY(30,61)}}) {
			need(ExtractCommandCost(Command<Commands::ClearArea>::Do(DoCommandFlag::Execute,zone.second,zone.first,false)).Succeeded(),"stacked endpoint clear failed");
			const auto level=ExtractCommandCost(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute,zone.second,zone.first,false,LevelMode::Level));
			need(level.Succeeded() || level.GetErrorMessage()==STR_ERROR_ALREADY_LEVELLED,"stacked endpoint level failed");
		}
		for(unsigned i=0;i<3;++i)for(auto tile:{start,end})need(ExtractCommandCost(Command<Commands::TerraformLand>::Do(DoCommandFlag::Execute,tile,SLOPE_ELEVATED,true)).Succeeded(),"stacked bridge endpoint raise failed");
	}
	need(Command<Commands::BuildBridge>::Do(DoCommandFlag::Execute,end,start,TransportType::Rail,BridgeType{0},RAILTYPE_RAIL,INVALID_ROADTYPE).Succeeded(),"native bridge above tunnel denied");
	need(IsTunnelTile(lower) && IsBridgeAbove(lower),"native stacked tile not retained");UpdateSignalsInBuffer();return start;
}
}
#endif
