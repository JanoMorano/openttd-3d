/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../../stdafx.h"
#include "land_info.h"
#include "facility_info.h"
#include "structure_info.h"
#include "../../../strings_func.h"
#include "../../../company_func.h"
#include "../../../timer/timer_game_economy.h"
#include "../../../table/strings.h"
namespace World3D::UI {
namespace {
std::string OwnerRow(uint8_t owner,Picking::PickTile tile)
{
	if (owner==OWNER_NONE.base() || owner==OWNER_WATER.base()) return GetString(STR_LAND_AREA_INFORMATION_OWNER,STR_LAND_AREA_INFORMATION_OWNER_N_A,std::monostate{});
	auto params=GetParamsForOwnedBy(Owner{owner},TileXY(tile.x,tile.y)); return GetStringWithArgs(STR_LAND_AREA_INFORMATION_OWNER,params);
}
}
std::optional<InspectionPresentation> ReadInspectionPresentation(const NativeInfoQueries &queries,RenderObjectKey key,uint64_t epoch)
{
	if (const auto facility=ReadFacilityInfo(queries,key,epoch)) {
		InspectionPresentation out; out.identity=std::pair(facility->key,facility->lifetime);
		out.rows.push_back(OwnerRow(facility->owner,facility->tile));
		if(facility->kind==FacilityKind::Depot) {
			const auto land=queries.ReadLandInfo(facility->key,epoch); if(!land) return {};
			out.title=GetString(land->description.str,land->description.dparam);
		} else out.title=GetString(STR_STATION_NAME,facility->native_id);
		for(const auto &cargo:facility->cargo) if(cargo.amount) out.rows.push_back(GetString(STR_STATION_VIEW_WAITING_CARGO,cargo.type,cargo.amount));
		if(out.rows.size()==1 && facility->kind!=FacilityKind::Depot) out.rows.push_back(GetString(STR_JUST_NOTHING));
		const auto land=queries.ReadLandInfo(Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,facility->tile.y*Map::SizeX()+facility->tile.x),epoch);
		if(land) out.rows.push_back(GetString(STR_LAND_AREA_INFORMATION_LANDINFO_COORDS,facility->tile.x,facility->tile.y,land->elevation));
		return out;
	}
	if(const auto structure=ReadStructureInfo(queries,key,epoch)) {
		InspectionPresentation out; out.identity=std::pair(structure->key,structure->key.generation);
		out.rows.push_back(OwnerRow(structure->owner,structure->tile));
		switch(structure->kind) {
			case StructureInfoKind::Town:
				out.title=GetString(STR_TOWN_NAME,structure->native_id);
				out.rows.push_back(GetString(STR_TOWN_VIEW_POPULATION_HOUSES,structure->population,structure->houses)); break;
			case StructureInfoKind::Industry:
				out.title=GetString(STR_INDUSTRY_NAME,structure->native_id);
				out.rows.push_back(GetString(TimerGameEconomy::UsingWallclockUnits()?STR_INDUSTRY_VIEW_PRODUCTION_LAST_MINUTE_TITLE:STR_INDUSTRY_VIEW_PRODUCTION_LAST_MONTH_TITLE));
				for(const auto &cargo:structure->production) if(cargo.type<NUM_CARGO) out.rows.push_back(GetString(STR_STATION_VIEW_WAITING_CARGO,cargo.type,cargo.amount)); break;
			case StructureInfoKind::Headquarters: out.title=GetString(STR_COMPANY_NAME,structure->native_id); break;
			case StructureInfoKind::Object: out.title=GetString(structure->description.str,structure->description.dparam); break;
		}
		const auto land=queries.ReadLandInfo(Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,structure->tile.y*Map::SizeX()+structure->tile.x),epoch);
		if(land) out.rows.push_back(GetString(STR_LAND_AREA_INFORMATION_LANDINFO_COORDS,structure->tile.x,structure->tile.y,land->elevation));
		return out;
	}
	const auto land=queries.ReadLandInfo(key,epoch); if(!land) return {};
	const auto &d=land->description;
	InspectionPresentation out{{},GetString(STR_LAND_AREA_INFORMATION_CAPTION),{GetString(d.str,d.dparam),GetString(STR_LAND_AREA_INFORMATION_LANDINFO_COORDS,land->tile.x,land->tile.y,land->elevation)}};
	for(size_t i=0;i<d.owner.size();++i) {
		if(d.owner_type[i]==STR_NULL) continue;
		if(d.owner[i]==OWNER_NONE || d.owner[i]==OWNER_WATER) out.rows.push_back(GetString(d.owner_type[i],STR_LAND_AREA_INFORMATION_OWNER_N_A,std::monostate{}));
		else { auto params=GetParamsForOwnedBy(d.owner[i],TileXY(land->tile.x,land->tile.y)); out.rows.push_back(GetStringWithArgs(d.owner_type[i],params)); }
	}
	return out;
}
std::optional<LandInfo> NativeInfoQueries::ReadLandInfo(RenderObjectKey key, uint64_t epoch) const
{
	if (!this->IsOwner() || !epoch || key.category != RenderObjectCategory::Tile || !key.IsValid() ||
		Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 0).generation != epoch ||
		Snapshot::CurrentSourceKey(key.category, key.authoritative_id) != key || key.authoritative_id >= Map::Size()) return {};
	const TileIndex tile{key.authoritative_id}; if (!IsValidTile(tile)) return {};
	LandInfo out{key, epoch, {TileX(tile), TileY(tile)}, TileHeight(tile), GetTileZ(tile), {}};
	out.description.owner_type[0] = STR_LAND_AREA_INFORMATION_OWNER;
	GetTileDesc(tile, out.description); return out;
}
}
