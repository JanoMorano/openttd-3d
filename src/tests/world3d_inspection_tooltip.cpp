/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/inspection_tooltip.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../world3d/world3d.h"
#include "../saveload/saveload_func.h"
#include "../settings_func.h"
#include "../strings_func.h"
#include "../fileio_func.h"
#include "../base_media_graphics.h"
#include "../base_media_sounds.h"
#include "../base_media_music.h"
#include "../video/video_driver.hpp"
#include "../openttd.h"
#include "../core/backup_type.hpp"
#include "../company_base.h"
#include "../company_func.h"
#include "../town.h"
#include "../industry.h"
#include "../station_base.h"
#include "../vehicle_base.h"
#include "../vehicle_cmd.h"
#include "../train.h"
#include "../landscape.h"
#include "../tile_cmd.h"
#include "../tile_map.h"
#include "../window_func.h"
#include "../table/strings.h"
#include "../table/sprites.h"
#include "mock_environment.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
extern EnumIndexArray<std::string,Searchpath,Searchpath::End> _searchpaths;
TEST_CASE("W10-014 tooltip delay is exactly 250ms and text updates only on change") {
	InspectionTooltipController tooltip;PickResult hit{{RenderObjectCategory::Vehicle,3,104},PickLayer::Vehicle,1,{1,1,1},{0,1,0},{1,1}};
	std::string name="Native fixture name";unsigned queries=0;const auto resolve=[&](RenderObjectKey key)->std::optional<std::string>{CHECK(key==hit.key);++queries;return name;};
	CHECK_FALSE(tooltip.Update(0,hit,false,resolve));CHECK_FALSE(tooltip.Current());CHECK(queries==0);
	CHECK_FALSE(tooltip.Update(249999999,hit,false,resolve));CHECK(queries==0);
	REQUIRE(tooltip.Update(250000000,hit,false,resolve));REQUIRE(tooltip.Current());CHECK(tooltip.Current()->key==hit.key);CHECK(tooltip.Current()->text==name);CHECK(queries==1);
	CHECK_FALSE(tooltip.Update(250000001,hit,false,resolve));CHECK(queries==2);
	name="Renamed native fixture";CHECK(tooltip.Update(250000002,hit,false,resolve));REQUIRE(tooltip.Current());CHECK(tooltip.Current()->text==name);
	CHECK(tooltip.Update(250000003,hit,true,resolve));CHECK_FALSE(tooltip.Current());CHECK(queries==3);
	CHECK_FALSE(tooltip.Update(500000003,hit,true,resolve));CHECK_FALSE(tooltip.Update(600000000,hit,false,resolve));CHECK_FALSE(tooltip.Update(849999999,hit,false,resolve));REQUIRE(tooltip.Update(850000000,hit,false,resolve));
	++hit.key.generation;CHECK(tooltip.Update(850000001,hit,false,resolve));CHECK_FALSE(tooltip.Current());CHECK_FALSE(tooltip.Update(1100000000,hit,false,resolve));REQUIRE(tooltip.Update(1100000001,hit,false,resolve));
}
TEST_CASE("W10-014 missing malformed rollback GUI and deleted tooltip clear without a fake label") {
	InspectionTooltipController tooltip;PickResult hit{{RenderObjectCategory::Town,2,101},PickLayer::Structure,1,{1,1,1},{0,1,0},{1,1}};
	const auto name=[](RenderObjectKey)->std::optional<std::string>{return "Town";};
	CHECK_FALSE(tooltip.Update(100,hit,false,name));REQUIRE(tooltip.Update(250000100,hit,false,name));
	CHECK(tooltip.Update(250000101,{},false,name));CHECK_FALSE(tooltip.Current());
	CHECK_FALSE(tooltip.Update(250000102,hit,false,name));REQUIRE(tooltip.Update(500000102,hit,false,name));
	CHECK(tooltip.Update(500000103,hit,false,[](RenderObjectKey)->std::optional<std::string>{return {};}));CHECK_FALSE(tooltip.Current());
	CHECK_FALSE(tooltip.Update(500000104,hit,false,[](RenderObjectKey)->std::optional<std::string>{return std::string{};}));
	CHECK_FALSE(tooltip.Update(50,hit,false,name));CHECK_FALSE(tooltip.Current());CHECK_FALSE(tooltip.Update(250000049,hit,false,name));REQUIRE(tooltip.Update(250000050,hit,false,name));
	auto invalid=hit;invalid.distance=NAN;CHECK(tooltip.Update(250000051,invalid,false,name));CHECK_FALSE(tooltip.Current());
	CHECK_FALSE(tooltip.Update(250000052,hit,true,name));CHECK_FALSE(tooltip.Current());
}
TEST_CASE("native W10-014 original localized names and vehicle status text","[.world3d-native]") {
	const char *save=std::getenv("WORLD3D_INSPECTION_SAVE"),*binary=std::getenv("WORLD3D_INSPECTION_BINARY_DIR");REQUIRE(save);REQUIRE(binary);
	AutoRestoreBackup paths(_searchpaths);AutoRestoreBackup valid_paths(_valid_searchpaths);
	_searchpaths={};_searchpaths[Searchpath::BinaryDir]=binary;AppendPathSeparator(_searchpaths[Searchpath::BinaryDir]);_valid_searchpaths={Searchpath::BinaryDir};InitializeLanguagePacks();
	MockEnvironment::Instance();SetMouseCursor(SPR_CURSOR_MOUSE,PAL_NONE);LoadFromConfig(false);
	BaseGraphics::FindSets();REQUIRE(BaseGraphics::SetSetByName("OpenGFX"));BaseSounds::FindSets();REQUIRE(BaseSounds::SetSetByName("NoSound"));BaseMusic::FindSets();REQUIRE(BaseMusic::SetSetByName("NoMusic"));
	DriverFactoryBase::SelectDriver("null",Driver::Type::Video);DriverFactoryBase::SelectDriver("null",Driver::Type::Sound);DriverFactoryBase::SelectDriver("null",Driver::Type::Music);
	AutoRestoreBackup mode(_game_mode,GameMode::Normal);Snapshot::StopTickSnapshotSource();
	struct Cleanup {~Cleanup(){UnInitWindowSystem();Snapshot::StopTickSnapshotSource();World3D::Invalidate();}} cleanup;
	REQUIRE(SaveOrLoad(save,SaveLoadOperation::Load,DetailedFileType::GameFile,Subdirectory::None,false)==SaveLoadResult::Ok);
	REQUIRE(Company::GetNumItems()>0);const auto company=(*Company::Iterate().begin())->index;AutoRestoreBackup current(_current_company,company);AutoRestoreBackup local(_local_company,company);
	World3D::Invalidate();const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);
	REQUIRE(Town::GetNumItems()>0);REQUIRE(Industry::GetNumItems()>0);REQUIRE(BaseStation::GetNumItems()>0);
	const auto town=(*Town::Iterate().begin())->index;const auto industry=(*Industry::Iterate().begin())->index;const auto station=(*BaseStation::Iterate().begin())->index;
	for(const auto &[category,id,text]:std::array{
		std::tuple{RenderObjectCategory::Town,uint32_t(town.base()),GetString(STR_TOWN_NAME,town)},
		std::tuple{RenderObjectCategory::Industry,uint32_t(industry.base()),GetString(STR_INDUSTRY_NAME,industry)},
		std::tuple{RenderObjectCategory::Station,uint32_t(station.base()),GetString(STR_STATION_NAME,station)}}) {
		const auto key=Snapshot::CurrentSourceKey(category,id);const auto label=ReadInspectionTooltip(key,root->world_epoch);REQUIRE(label);CHECK(*label==text);
		auto stale=key;++stale.generation;CHECK_FALSE(ReadInspectionTooltip(stale,root->world_epoch));CHECK_FALSE(ReadInspectionTooltip(key,root->world_epoch+1));
	}
	TileIndex tile=INVALID_TILE;for(auto candidate:Map::Iterate())if(IsValidTile(candidate) && IsTileType(candidate,TileType::Clear)) {tile=candidate;break;}REQUIRE(tile!=INVALID_TILE);
	TileDesc desc;GetTileDesc(tile,desc);CHECK(ReadInspectionTooltip(Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,tile.base()),root->world_epoch)==GetString(desc.str,desc.dparam));
	std::map<VehicleType,Vehicle*> vehicles;for(auto *v:Vehicle::Iterate())if(v->type<VehicleType::CompanyEnd && v->IsPrimaryVehicle())vehicles[v->type]=v;REQUIRE(vehicles.size()==4);
	for(const auto &[type,v]:vehicles) {
		const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Vehicle,v->index.base());const std::string name=fmt::format("Tooltip {}",v->index.base());REQUIRE(CmdRenameVehicle(DoCommandFlag::Execute,v->index,name).Succeeded());
		AutoRestoreBackup status(v->vehstatus);AutoRestoreBackup speed(v->cur_speed);AutoRestoreBackup breakdown(v->breakdown_ctr);AutoRestoreBackup order(v->current_order);
		v->vehstatus.Reset(VehState::Crashed);v->vehstatus.Set(VehState::Stopped);v->cur_speed=0;v->breakdown_ctr=0;
		const auto stopped=type==VehicleType::Train && Train::From(v)->gcache.cached_power==0?STR_VEHICLE_STATUS_TRAIN_NO_POWER:STR_VEHICLE_STATUS_STOPPED;
		CHECK(ReadInspectionTooltip(key,root->world_epoch)==GetString(STR_VEHICLE_NAME,v->index)+"\n"+GetString(stopped));
		v->vehstatus.Set(VehState::Crashed);CHECK(ReadInspectionTooltip(key,root->world_epoch)==GetString(STR_VEHICLE_NAME,v->index)+"\n"+GetString(STR_VEHICLE_STATUS_CRASHED));
		v->vehstatus.Reset({VehState::Crashed,VehState::Stopped});v->current_order.MakeLoading(true);CHECK(ReadInspectionTooltip(key,root->world_epoch)==GetString(STR_VEHICLE_NAME,v->index)+"\n"+GetString(STR_VEHICLE_STATUS_LOADING_UNLOADING));
		auto stale=key;++stale.generation;CHECK_FALSE(ReadInspectionTooltip(stale,root->world_epoch));
	}
	const auto removed=vehicles.rbegin()->second->index;const auto removed_key=Snapshot::CurrentSourceKey(RenderObjectCategory::Vehicle,removed.base());
	REQUIRE(CmdSellVehicle(DoCommandFlag::Execute,removed,true,false,ClientID::Invalid).Succeeded());CHECK_FALSE(ReadInspectionTooltip(removed_key,root->world_epoch));
}
