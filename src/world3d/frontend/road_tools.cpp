/* OpenTTD-3D, GNU GPL version 2. */
#include "../../stdafx.h"
#include "road_tools.h"
#include "construction_commands.h"
#include "../../command_func.h"
#include "../../road_cmd.h"
namespace World3D::Frontend {
bool ValidRoadIntent(const RoadIntent &a)
{
	if(a.operation>RoadOperation::Convert || a.type>=63 || a.directions>3)return false;
	if(a.operation==RoadOperation::BuildTile)return a.start==a.end && a.bits>0 && a.bits<=15;
	return a.operation==RoadOperation::Convert || a.axis<2;
}
ConstructionResult ConstructionCommands::DispatchRoad(const RoadIntent &a,bool estimate) const
{
	const auto start=TileXY(a.start.x,a.start.y),end=TileXY(a.end.x,a.end.y);
	ConstructionResult out;
	switch(a.operation) {
		case RoadOperation::BuildTile:
			out.cost=Command<Commands::BuildRoad>::PostFromFrontend(estimate,end,static_cast<RoadBits>(a.bits),static_cast<RoadType>(a.type),static_cast<DisallowedRoadDirections>(a.directions),TownID::Invalid());break;
		case RoadOperation::Build:
			out.cost=Command<Commands::BuildRoadLong>::PostFromFrontend(estimate,end,start,static_cast<RoadType>(a.type),static_cast<Axis>(a.axis),static_cast<DisallowedRoadDirections>(a.directions),a.start_half,a.end_half,false);break;
		case RoadOperation::Remove: {
			const auto result=Command<Commands::RemoveRoadLong>::PostFromFrontend(estimate,end,start,static_cast<RoadType>(a.type),static_cast<Axis>(a.axis),a.start_half,a.end_half);
			out.cost=std::get<0>(result);out.additional_cash=std::get<1>(result);break;
		}
		case RoadOperation::Convert:
			out.cost=Command<Commands::ConvertRoad>::PostFromFrontend(estimate,end,start,static_cast<RoadType>(a.type),a.diagonal);break;
	}
	return out;
}
}
