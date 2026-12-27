/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "inspection_tooltip.h"
#include "object_inspection.h"
#include "vehicle_inspection.h"
#include "../snapshot/openttd_snapshot_runtime.h"
#include "../../vehicle_base.h"
#include "../../vehicle_gui.h"
#include "../../strings_func.h"
#include "../../landscape.h"
#include "../../tile_cmd.h"
#include "../../tile_map.h"
#include "../../table/strings.h"
#include "../../safeguards.h"
namespace World3D::Picking {
std::optional<std::string> ReadInspectionTooltip(RenderObjectKey key,uint64_t epoch) {
	if(!key.IsValid() || !epoch || Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation!=epoch || Snapshot::CurrentSourceKey(key.category,key.authoritative_id)!=key)return {};
	if(key.category==RenderObjectCategory::Vehicle) {
		const auto primary=ResolveVehiclePrimaryKey(key,epoch);if(!primary)return {};
		const auto *vehicle=Vehicle::Get(VehicleID{primary->authoritative_id});
		auto text=GetString(STR_VEHICLE_NAME,vehicle->index);ExtendedTextColour colour;
		const auto status=GetVehicleStatusText(vehicle,colour,false);if(!status.empty())text+="\n"+status;return text;
	}
	if(key.category==RenderObjectCategory::Tile) {
		const TileIndex tile{key.authoritative_id};if(tile.base()>=Map::Size() || !IsValidTile(tile))return {};
		TileDesc desc;GetTileDesc(tile,desc);return GetString(desc.str,desc.dparam);
	}
	const auto target=ResolveObjectInspectionKey(key,epoch);if(!target)return {};
	switch(target->window) {
		case InspectionWindow::Town:return GetString(STR_TOWN_NAME,target->id);
		case InspectionWindow::Industry:return GetString(STR_INDUSTRY_NAME,target->id);
		case InspectionWindow::Station:return GetString(STR_STATION_NAME,target->id);
		case InspectionWindow::Waypoint:return GetString(STR_WAYPOINT_NAME,target->id);
		case InspectionWindow::Company:return GetString(STR_COMPANY_NAME,target->id);
		case InspectionWindow::Land:
		case InspectionWindow::Depot: {TileDesc desc;GetTileDesc(TileXY(target->tile.x,target->tile.y),desc);return GetString(desc.str,desc.dparam);}
	}return {};
}
}
