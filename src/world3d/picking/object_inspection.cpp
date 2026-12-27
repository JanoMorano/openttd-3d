/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "object_inspection.h"
#include "../snapshot/openttd_snapshot_runtime.h"
#include "../../company_base.h"
#include "../../company_gui.h"
#include "../../depot_base.h"
#include "../../depot_map.h"
#include "../../depot_func.h"
#include "../../industry.h"
#include "../../object_base.h"
#include "../../object_map.h"
#include "../../station_base.h"
#include "../../station_func.h"
#include "../../station_map.h"
#include "../../waypoint_base.h"
#include "../../waypoint_func.h"
#include "../../town.h"
#include "../../town_map.h"
#include "../../tile_map.h"
#include "../../gui.h"
#include "../../debug.h"
#include <limits>
#include "../../safeguards.h"
void ShowIndustryViewWindow(IndustryID industry);
namespace World3D::Picking {
std::optional<ObjectInspectionTarget> ResolveObjectInspectionKey(RenderObjectKey key,uint64_t epoch) {
	if(!key.IsValid() ||
		!epoch || Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation!=epoch ||
		Snapshot::CurrentSourceKey(key.category,key.authoritative_id)!=key)return {};
	const auto target=[](InspectionWindow window,uint32_t id,TileIndex tile,uint8_t vehicle=255)->std::optional<ObjectInspectionTarget> {
		if(tile.base()>=Map::Size() || !IsValidTile(tile))return {};
		return ObjectInspectionTarget{window,id,{TileX(tile),TileY(tile)},vehicle};
	};
	const auto id=key.authoritative_id;
	/* Neutral IDs are wider than these native pools; never truncate a key. */
	if((key.category==RenderObjectCategory::Town || key.category==RenderObjectCategory::Industry || key.category==RenderObjectCategory::Station) && id>std::numeric_limits<uint16_t>::max())return {};
	switch(key.category) {
		case RenderObjectCategory::Town: {
			const auto *town=Town::GetIfValid(TownID{static_cast<uint16_t>(id)});return town?target(InspectionWindow::Town,id,town->xy):std::nullopt;
		}
		case RenderObjectCategory::House: {
			const TileIndex tile{id};if(id>=Map::Size() || !IsTileType(tile,TileType::House))return {};
			const auto town=GetTownIndex(tile);return Town::IsValidID(town)?target(InspectionWindow::Town,town.base(),tile):std::nullopt;
		}
		case RenderObjectCategory::Industry: {
			const auto *industry=Industry::GetIfValid(IndustryID{static_cast<uint16_t>(id)});return industry?target(InspectionWindow::Industry,id,industry->location.tile):std::nullopt;
		}
		case RenderObjectCategory::Station: {
			const auto *station=BaseStation::GetIfValid(StationID{static_cast<uint16_t>(id)});return station?target(Station::IsExpected(station)?InspectionWindow::Station:InspectionWindow::Waypoint,id,station->xy):std::nullopt;
		}
		case RenderObjectCategory::Object: {
			const auto *object=Object::GetIfValid(ObjectID{id});if(!object)return {};const auto tile=object->location.tile;
			if(tile.base()>=Map::Size() || !IsTileType(tile,TileType::Object) || GetObjectIndex(tile).base()!=id)return {};
			if(object->type==OBJECT_HQ) {const auto owner=GetTileOwner(tile);return Company::IsValidID(owner)?target(InspectionWindow::Company,owner.base(),tile):std::nullopt;}
			return target(InspectionWindow::Land,0,tile);
		}
		case RenderObjectCategory::Tile: {
			TileIndex tile{id};if(id>=Map::Size() || !IsDepotTile(tile))return {};const auto type=GetDepotVehicleType(tile);
			if(IsHangarTile(tile)) {const auto *station=Station::GetByTile(tile);tile=station->airport.GetHangarTile(station->airport.GetHangarNum(tile));}
			else {const auto *depot=Depot::GetIfValid(GetDepotIndex(tile));if(!depot)return {};tile=depot->xy;}
			return target(InspectionWindow::Depot,tile.base(),tile,to_underlying(type));
		}
		default:return {};
	}
}
std::optional<ObjectInspectionTarget> ResolveObjectInspection(const PickResult &hit,uint64_t epoch) {
	if(!ValidPick(hit) || (hit.layer!=PickLayer::Structure && hit.layer!=PickLayer::Infrastructure))return {};
	return ResolveObjectInspectionKey(hit.key,epoch);
}
bool OpenObjectInspection(const PickResult &hit,uint64_t epoch) {
	if(!ResolveObjectInspection(hit,epoch)) {Debug(Facility::Misc, Severity::Warning,"World3D inspection rejected stale/missing category={} id={} generation={}",to_underlying(hit.key.category),hit.key.authoritative_id,hit.key.generation);return false;}
	return OpenObjectInspectionKey(hit.key,epoch);
}
bool OpenObjectInspectionKey(RenderObjectKey key,uint64_t epoch) {
	const auto target=ResolveObjectInspectionKey(key,epoch);if(!target)return false;
	switch(target->window) {
		case InspectionWindow::Town:ShowTownViewWindow(TownID{static_cast<uint16_t>(target->id)});break;
		case InspectionWindow::Industry:ShowIndustryViewWindow(IndustryID{static_cast<uint16_t>(target->id)});break;
		case InspectionWindow::Station:ShowStationViewWindow(StationID{static_cast<uint16_t>(target->id)});break;
		case InspectionWindow::Waypoint:ShowWaypointWindow(Waypoint::Get(StationID{static_cast<uint16_t>(target->id)}));break;
		case InspectionWindow::Depot:ShowDepotWindow(TileXY(target->tile.x,target->tile.y),VehicleType(target->vehicle_type));break;
		case InspectionWindow::Company:ShowCompany(CompanyID{static_cast<uint8_t>(target->id)});break;
		case InspectionWindow::Land:ShowLandInfo(TileXY(target->tile.x,target->tile.y));break;
	}return true;
}
}
