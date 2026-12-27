/* OpenTTD-3D, GNU GPL version 2. */
#include "../../stdafx.h"
#include "bridge_tools.h"
#include "construction_commands.h"
#include "../../command_func.h"
#include "../../tunnelbridge_cmd.h"
#include "../../tunnelbridge.h"
#include "../../landscape_cmd.h"
#include "../../core/backup_type.hpp"
namespace World3D::Frontend {
bool ValidBridgeIntent(const BridgeIntent &a)
{
	if(a.operation>BridgeOperation::Remove || a.transport>1)return false;
	if(a.operation!=BridgeOperation::Build && a.start!=a.end)return false;
	if(a.operation==BridgeOperation::Remove)return true;
	return (a.operation!=BridgeOperation::Build || a.type<13) && (a.transport==0?a.rail_type<64:a.road_type<63);
}
ConstructionResult ConstructionCommands::DispatchBridge(const BridgeIntent &a,bool estimate) const
{
	const auto start=TileXY(a.start.x,a.start.y),end=TileXY(a.end.x,a.end.y);ConstructionResult out;
	if(a.operation==BridgeOperation::Build)out.cost=Command<Commands::BuildBridge>::PostFromFrontend(estimate,end,start,static_cast<TransportType>(a.transport),a.type,static_cast<RailType>(a.rail_type),static_cast<RoadType>(a.road_type));
	else if(a.operation==BridgeOperation::Remove)out.cost=Command<Commands::LandscapeClear>::PostFromFrontend(estimate,start);
	else {
		// Keep the native hidden GUI return owned by this result, not as a query side effect.
		AutoRestoreBackup scratch(_build_tunnel_endtile,INVALID_TILE);
		out.cost=Command<Commands::BuildTunnel>::PostFromFrontend(estimate,start,static_cast<TransportType>(a.transport),static_cast<RailType>(a.rail_type),static_cast<RoadType>(a.road_type));
		if(_build_tunnel_endtile!=INVALID_TILE){out.route_end=Picking::PickTile{TileX(_build_tunnel_endtile),TileY(_build_tunnel_endtile)};if(out.cost.Failed())out.error_tile=out.route_end;}
	}
	return out;
}
}
