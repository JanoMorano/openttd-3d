/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "m1_road_example.h"
#include "../../command_func.h"
#include "../../company_func.h"
#include "../../road_cmd.h"
#include "../../terraform_cmd.h"
#include "../../map_func.h"
#include "../../openttd.h"
#include "../../strings_func.h"
#include "../../core/backup_type.hpp"
namespace World3D::Frontend {
Backend::Result<int64_t> BuildM1RoadExample()
{
	if(_game_mode!=GameMode::Editor || (Map::SizeX()!=64 && Map::SizeX()!=128) || (Map::SizeY()!=64 && Map::SizeY()!=128))
		return Backend::Error(Backend::ErrorCategory::Unsupported,"M1 road example requires an original Editor64/128 map");
	AutoRestoreBackup company(_current_company,CompanyID{OWNER_NONE});
	const uint32_t x=Map::SizeX()/2-2,y=Map::SizeY()/2-2;const auto start=TileXY(x,y),end=TileXY(x+3,y+3);
	const auto failed=[](const CommandCost &cost) {return Backend::Error(Backend::ErrorCategory::InvalidData,GetString(cost.GetErrorMessage()));};
	const auto query=Command<Commands::LevelLand>::Do({DoCommandFlag::Auto},end,start,false,LevelMode::Raise);
	if(std::get<0>(query).Failed()) return failed(std::get<0>(query));
	const auto level=Command<Commands::LevelLand>::Do({DoCommandFlag::Auto,DoCommandFlag::Execute},end,start,false,LevelMode::Raise);
	if(std::get<0>(level).Failed()) return failed(std::get<0>(level));Money total=std::get<0>(level).GetCost();
	constexpr std::array<std::array<uint8_t,3>,6> roads{{{0,1,10},{1,0,5},{1,1,15},{2,1,12},{1,2,3},{2,2,9}}};
	for(const auto &r:roads) {
		const auto cost=Command<Commands::BuildRoad>::Do({DoCommandFlag::Auto,DoCommandFlag::NoWater},TileXY(x+r[0],y+r[1]),RoadBits{r[2]},ROADTYPE_ROAD,{},TownID::Invalid());
		if(cost.Failed())return failed(cost);
	}
	for(const auto &r:roads) {
		const auto cost=Command<Commands::BuildRoad>::Do({DoCommandFlag::Auto,DoCommandFlag::NoWater,DoCommandFlag::Execute},TileXY(x+r[0],y+r[1]),RoadBits{r[2]},ROADTYPE_ROAD,{},TownID::Invalid());
		if(cost.Failed())return failed(cost);total+=cost.GetCost();
	}
	return total.base();
}
}
