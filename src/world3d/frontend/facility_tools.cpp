/* OpenTTD-3D, GNU GPL version 2. */
#include "../../stdafx.h"
#include "facility_tools.h"
#include "construction_commands.h"
#include "../../command_func.h"
#include "../../station_cmd.h"
#include "../../waypoint_cmd.h"
#include "../../rail_cmd.h"
#include "../../road_cmd.h"
#include "../../water_cmd.h"
#include "../../landscape_cmd.h"
#include "../../newgrf_airport.h"
#include "../../slope_func.h"
#include "../../tile_map.h"
#include <set>
namespace World3D::Frontend {
std::vector<Picking::PickTile> ReadNativeFacilityFootprint(const FacilityIntent &a)
{
	if(a.start.x>=Map::SizeX() || a.start.y>=Map::SizeY())return {};
	if(!ValidFacilityIntent(a) || a.end.x>=Map::SizeX() || a.end.y>=Map::SizeY())return {a.start};
	std::set<Picking::PickTile> cells;
	const auto add=[&](int64_t x,int64_t y){if(x>=0 && y>=0 && x<Map::SizeX() && y<Map::SizeY())cells.insert({uint32_t(x),uint32_t(y)});};
	const auto rectangle=[&](unsigned w,unsigned h){for(unsigned x=0;x<w;++x)for(unsigned y=0;y<h;++y)add(int64_t(a.start.x)+x,int64_t(a.start.y)+y);};
	switch(a.operation) {
		case FacilityOperation::RailStation:rectangle(a.axis?a.width:a.height,a.axis?a.height:a.width);break;
		case FacilityOperation::RoadStop:case FacilityOperation::RemoveRoadStop:case FacilityOperation::RailWaypoint:case FacilityOperation::RoadWaypoint:rectangle(a.width,a.height);break;
		case FacilityOperation::RemoveRailStation:case FacilityOperation::RemoveRailWaypoint:case FacilityOperation::RemoveRoadWaypoint:
			for(unsigned x=std::min(a.start.x,a.end.x);x<=std::max(a.start.x,a.end.x);++x)for(unsigned y=std::min(a.start.y,a.end.y);y<=std::max(a.start.y,a.end.y);++y)add(x,y);break;
		case FacilityOperation::Airport:
			if(a.type<NUM_AIRPORTS){const auto *spec=AirportSpec::Get(a.type);if(a.layout<spec->layouts.size())for(const auto &part:spec->layouts[a.layout].tiles)add(int64_t(a.start.x)+part.ti.x,int64_t(a.start.y)+part.ti.y);}break;
		case FacilityOperation::ShipDepot:add(a.start.x,a.start.y);add(int64_t(a.start.x)+(a.axis==0),int64_t(a.start.y)+(a.axis==1));break;
		case FacilityOperation::Dock:case FacilityOperation::Lock: {
			add(a.start.x,a.start.y);auto direction=GetInclinedSlopeDirection(GetTileSlope(TileXY(a.start.x,a.start.y)));if(direction==DiagDirection::Invalid)break;
			if(a.operation==FacilityOperation::Dock)direction=ReverseDiagDir(direction);const auto offset=TileIndexDiffCByDiagDir(direction);add(int64_t(a.start.x)+offset.x,int64_t(a.start.y)+offset.y);
			if(a.operation==FacilityOperation::Lock)add(int64_t(a.start.x)-offset.x,int64_t(a.start.y)-offset.y);break;
		}
		default:add(a.start.x,a.start.y);break;
	}
	if(cells.empty())cells.insert(a.start);return {cells.begin(),cells.end()};
}
bool ValidFacilityIntent(const FacilityIntent &a)
{
	if(a.operation>FacilityOperation::Demolish)return false;
	const bool rectangle=a.operation==FacilityOperation::RemoveRailStation || a.operation==FacilityOperation::RemoveRailWaypoint || a.operation==FacilityOperation::RemoveRoadWaypoint;
	if(!rectangle && a.start!=a.end)return false;
	if((a.operation==FacilityOperation::RailStation || a.operation==FacilityOperation::RailWaypoint || a.operation==FacilityOperation::RoadWaypoint || a.operation==FacilityOperation::ShipDepot) && a.axis>=2)return false;
	if((a.operation==FacilityOperation::RailDepot || a.operation==FacilityOperation::RoadDepot || a.operation==FacilityOperation::RoadStop) && a.direction>=4)return false;
	if((a.operation==FacilityOperation::RailStation || a.operation==FacilityOperation::RailDepot) && a.type>=64)return false;
	if((a.operation==FacilityOperation::RoadStop || a.operation==FacilityOperation::RoadDepot) && a.type>=63)return false;
	return (a.operation!=FacilityOperation::RoadStop && a.operation!=FacilityOperation::RemoveRoadStop) || a.stop_type<2;
}
ConstructionResult ConstructionCommands::DispatchFacility(const FacilityIntent &a,bool estimate) const
{
	const auto start=TileXY(a.start.x,a.start.y),end=TileXY(a.end.x,a.end.y);const auto axis=static_cast<Axis>(a.axis);const auto join=StationID{a.station};ConstructionResult out;
	switch(a.operation) {
		case FacilityOperation::RailStation:out.cost=Command<Commands::BuildRailStation>::PostFromFrontend(estimate,start,static_cast<RailType>(a.type),axis,a.width,a.height,StationClassID{a.spec_class},a.spec_index,join,a.adjacent);break;
		case FacilityOperation::RemoveRailStation:out.cost=Command<Commands::RemoveFromRailStation>::PostFromFrontend(estimate,end,start,a.keep_rail);break;
		case FacilityOperation::RailWaypoint:out.cost=Command<Commands::BuildRailWaypoint>::PostFromFrontend(estimate,start,axis,a.width,a.height,StationClassID{a.spec_class},a.spec_index,join,a.adjacent);break;
		case FacilityOperation::RemoveRailWaypoint:out.cost=Command<Commands::RemoveFromRailWaypoint>::PostFromFrontend(estimate,end,start,a.keep_rail);break;
		case FacilityOperation::RailDepot:out.cost=Command<Commands::BuildRailDepot>::PostFromFrontend(estimate,start,static_cast<RailType>(a.type),static_cast<DiagDirection>(a.direction));break;
		case FacilityOperation::RoadStop:out.cost=Command<Commands::BuildRoadStop>::PostFromFrontend(estimate,start,a.width,a.height,static_cast<RoadStopType>(a.stop_type),a.drive_through,static_cast<DiagDirection>(a.direction),static_cast<RoadType>(a.type),RoadStopClassID{a.spec_class},a.spec_index,join,a.adjacent);break;
		case FacilityOperation::RemoveRoadStop:out.cost=Command<Commands::RemoveRoadStop>::PostFromFrontend(estimate,start,a.width,a.height,static_cast<RoadStopType>(a.stop_type),a.remove_road);break;
		case FacilityOperation::RoadWaypoint:out.cost=Command<Commands::BuildRoadWaypoint>::PostFromFrontend(estimate,start,axis,a.width,a.height,RoadStopClassID{a.spec_class},a.spec_index,join,a.adjacent);break;
		case FacilityOperation::RemoveRoadWaypoint:out.cost=Command<Commands::RemoveFromRoadWaypoint>::PostFromFrontend(estimate,end,start);break;
		case FacilityOperation::RoadDepot:out.cost=Command<Commands::BuildRoadDepot>::PostFromFrontend(estimate,start,static_cast<RoadType>(a.type),static_cast<DiagDirection>(a.direction));break;
		case FacilityOperation::Dock:out.cost=Command<Commands::BuildDock>::PostFromFrontend(estimate,start,join,a.adjacent);break;
		case FacilityOperation::Buoy:out.cost=Command<Commands::BuildBuoy>::PostFromFrontend(estimate,start);break;
		case FacilityOperation::ShipDepot:out.cost=Command<Commands::BuildShipDepot>::PostFromFrontend(estimate,start,axis);break;
		case FacilityOperation::Airport:out.cost=Command<Commands::BuildAirport>::PostFromFrontend(estimate,start,a.type,a.layout,join,a.adjacent);break;
		case FacilityOperation::Lock:out.cost=Command<Commands::BuildLock>::PostFromFrontend(estimate,start);break;
		case FacilityOperation::Demolish:out.cost=Command<Commands::LandscapeClear>::PostFromFrontend(estimate,start);break;
	}
	return out;
}
}
