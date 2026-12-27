/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/vehicle_inspection.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/picking/terrain_inspection.h"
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
#include "../company_base.h"
#include "../company_func.h"
#include "../openttd.h"
#include "../core/backup_type.hpp"
#include "../road_cmd.h"
#include "../rail_cmd.h"
#include "../train_cmd.h"
#include "../water_cmd.h"
#include "../station_cmd.h"
#include "../station_base.h"
#include "../vehicle_cmd.h"
#include "../vehicle_base.h"
#include "../vehicle_func.h"
#include "../depot_map.h"
#include "../tile_map.h"
#include "../water_map.h"
#include "../engine_base.h"
#include "../engine_func.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../timer/timer_game_tick.h"
#include "../table/sprites.h"
#include "mock_environment.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
extern EnumIndexArray<std::string,Searchpath,Searchpath::End> _searchpaths;
TEST_CASE("native W10-017 desktop fixture retains primary vehicles without coplanar extra train","[.world3d-native]") {
	const char *save=std::getenv("WORLD3D_INSPECTION_SAVE"),*binary=std::getenv("WORLD3D_INSPECTION_BINARY_DIR"),*output=std::getenv("WORLD3D_INSPECTION_OUTPUT");REQUIRE(save);REQUIRE(binary);REQUIRE(output);
	AutoRestoreBackup paths(_searchpaths);AutoRestoreBackup valid_paths(_valid_searchpaths);
	_searchpaths={};_searchpaths[Searchpath::BinaryDir]=binary;AppendPathSeparator(_searchpaths[Searchpath::BinaryDir]);_valid_searchpaths={Searchpath::BinaryDir};InitializeLanguagePacks();
	MockEnvironment::Instance();LoadFromConfig(false);
	BaseGraphics::FindSets();REQUIRE(BaseGraphics::SetSetByName("OpenGFX"));BaseSounds::FindSets();REQUIRE(BaseSounds::SetSetByName("NoSound"));BaseMusic::FindSets();REQUIRE(BaseMusic::SetSetByName("NoMusic"));
	DriverFactoryBase::SelectDriver("null",Driver::Type::Video);DriverFactoryBase::SelectDriver("null",Driver::Type::Sound);DriverFactoryBase::SelectDriver("null",Driver::Type::Music);
	AutoRestoreBackup mode(_game_mode,GameMode::Normal);Snapshot::StopTickSnapshotSource();
	struct Cleanup {~Cleanup(){Snapshot::StopTickSnapshotSource();World3D::Invalidate();}} cleanup;
	REQUIRE(SaveOrLoad(save,SaveLoadOperation::Load,DetailedFileType::GameFile,Subdirectory::None,false)==SaveLoadResult::Ok);
	std::array<VehicleID,4> ids;ids.fill(VehicleID::Invalid());
	for(const auto *v:Vehicle::Iterate())if(IsCompanyBuildableVehicleType(v) && v->IsPrimaryVehicle())ids[to_underlying(v->type)]=v->index;
	for(const auto id:ids)REQUIRE(id!=VehicleID::Invalid());
	const auto *train=Vehicle::Get(ids[0]);const auto *child=train->Next();REQUIRE(child);
	CAPTURE(train->x_pos,train->y_pos,train->z_pos,child->x_pos,child->y_pos,child->z_pos);
	CHECK(train->x_pos==child->x_pos);CHECK(train->y_pos==child->y_pos);CHECK(train->z_pos==child->z_pos);
	AutoRestoreBackup company(_current_company,train->owner);const auto child_id=child->index;
	REQUIRE(CmdSellVehicle({},child_id,true,false,ClientID::Invalid).Succeeded());
	REQUIRE(CmdSellVehicle(DoCommandFlag::Execute,child_id,true,false,ClientID::Invalid).Succeeded());
	REQUIRE(Vehicle::Get(ids[0])->Next()==nullptr);CHECK_FALSE(Vehicle::IsValidID(child_id));
	for(const auto id:ids)CHECK(Vehicle::Get(id)->IsPrimaryVehicle());
	REQUIRE(SaveOrLoad(output,SaveLoadOperation::Save,DetailedFileType::GameFile,Subdirectory::None,false)==SaveLoadResult::Ok);
}
TEST_CASE("W10-011 presented vehicle selection refreshes movement and clears deleted or reused identity") {
	auto root=std::make_shared<Snapshot::WorldSnapshot>();root->world_epoch=77;
	TerrainInspection inspection;TerrainInspectionFrame frame;frame.source=root;inspection.Present(frame);
	PickBound actor{{RenderObjectCategory::Vehicle,3,104},PickLayer::Vehicle,{{1,1,1},{2,2,2}},{1,1}};
	const PickResult hit{actor.key,actor.layer,1,{1,2,1},{0,1,0},actor.tile};
	REQUIRE(inspection.SelectPresentedBound(77,hit,actor));
	actor.bounds={{4,1,5},{5,2,6}};actor.tile={4,5};
	REQUIRE(inspection.RefreshSelection(77,[&](RenderObjectKey key)->std::optional<PickBound>{CHECK(key==actor.key);return actor;}));
	REQUIRE(inspection.Selected());CHECK(inspection.Selected()->tile==actor.tile);CHECK(inspection.Selected()->bounds.min.x==4);
	CHECK_FALSE(inspection.RefreshSelection(77,[](RenderObjectKey)->std::optional<PickBound>{return {};}));CHECK_FALSE(inspection.Selected());
	REQUIRE(inspection.SelectPresentedBound(77,hit,actor));++actor.key.generation;
	CHECK_FALSE(inspection.RefreshSelection(77,[&](RenderObjectKey)->std::optional<PickBound>{return actor;}));CHECK_FALSE(inspection.Selected());
}
TEST_CASE("native W10-011 four original vehicle windows and live follow","[.world3d-native]") {
	const char *save=std::getenv("WORLD3D_INSPECTION_SAVE"),*binary=std::getenv("WORLD3D_INSPECTION_BINARY_DIR");REQUIRE(save);REQUIRE(binary);
	AutoRestoreBackup paths(_searchpaths);AutoRestoreBackup valid_paths(_valid_searchpaths);
	_searchpaths={};_searchpaths[Searchpath::BinaryDir]=binary;AppendPathSeparator(_searchpaths[Searchpath::BinaryDir]);_valid_searchpaths={Searchpath::BinaryDir};InitializeLanguagePacks();
	MockEnvironment::Instance();SetMouseCursor(SPR_CURSOR_MOUSE,PAL_NONE);LoadFromConfig(false);
	BaseGraphics::FindSets();REQUIRE(BaseGraphics::SetSetByName("OpenGFX"));BaseSounds::FindSets();REQUIRE(BaseSounds::SetSetByName("NoSound"));BaseMusic::FindSets();REQUIRE(BaseMusic::SetSetByName("NoMusic"));
	DriverFactoryBase::SelectDriver("null",Driver::Type::Video);DriverFactoryBase::SelectDriver("null",Driver::Type::Sound);DriverFactoryBase::SelectDriver("null",Driver::Type::Music);
	AutoRestoreBackup mode(_game_mode,GameMode::Normal);Snapshot::StopTickSnapshotSource();
	struct Cleanup {~Cleanup(){UnInitWindowSystem();Snapshot::StopTickSnapshotSource();SetRendererAvailable(false);World3D::Invalidate();}} cleanup;
	REQUIRE(SaveOrLoad(save,SaveLoadOperation::Load,DetailedFileType::GameFile,Subdirectory::None,false)==SaveLoadResult::Ok);
	CompanyID company=CompanyID::Invalid();for(auto *c:Company::Iterate()) {company=c->index;break;}REQUIRE(company!=CompanyID::Invalid());
	AutoRestoreBackup current(_current_company,company);AutoRestoreBackup local(_local_company,company);
	_settings_game.game_creation.world_presentation=WorldPresentation::Voxel;UpdateGUIZoom();InitWindowSystem();World3D::Invalidate();REQUIRE(Snapshot::PublishAfterGameTick());
	const auto place=[&](auto command,TileType allowed=TileType::Clear) {
		for(TileIndex tile:Map::Iterate())if(IsValidTile(tile) && IsTileType(tile,allowed) && command(DoCommandFlags{},tile).Succeeded()) {
			REQUIRE(command(DoCommandFlag::Execute,tile).Succeeded());return tile;
		}FAIL("no command-valid native vehicle fixture site");return INVALID_TILE;
	};
	const auto airport=place([](DoCommandFlags flags,TileIndex tile){return CmdBuildAirport(flags,tile,0,0,StationID::Invalid(),true);});
	const auto rail=place([](DoCommandFlags flags,TileIndex tile){return CmdBuildTrainDepot(flags,tile,RAILTYPE_RAIL,DiagDirection::NW);});
	const auto road=place([](DoCommandFlags flags,TileIndex tile){return CmdBuildRoadDepot(flags,tile,ROADTYPE_ROAD,DiagDirection::NW);});
	const auto ship=place([](DoCommandFlags flags,TileIndex tile){return CmdBuildShipDepot(flags,tile,Axis::X);},TileType::Water);
	const auto hangar=Station::GetByTile(airport)->airport.GetHangarTile(0);
	std::vector<VehicleID> ids;
	for(auto [type,tile]:{std::pair{VehicleType::Train,rail},std::pair{VehicleType::Road,road},std::pair{VehicleType::Ship,ship},std::pair{VehicleType::Aircraft,hangar}}) {
		INFO("vehicle class "<<unsigned(to_underlying(type))<<" depot tile "<<tile.base());REQUIRE(IsDepotTile(tile));REQUIRE(GetDepotVehicleType(tile)==type);
		EngineID engine=EngineID::Invalid();for(const auto *e:Engine::IterateType(type))if(IsEngineBuildable(e->index,type,company) && std::get<0>(CmdBuildVehicle({},tile,e->index,false,INVALID_CARGO,ClientID::Invalid)).Succeeded()) {engine=e->index;break;}
		REQUIRE(engine!=EngineID::Invalid());
		const auto built=CmdBuildVehicle(DoCommandFlag::Execute,tile,engine,false,INVALID_CARGO,ClientID::Invalid);REQUIRE(std::get<0>(built).Succeeded());ids.push_back(std::get<1>(built));
	}
	const auto train=ids.front();const auto train_engine=Vehicle::Get(train)->engine_type;
	const auto extra=CmdBuildVehicle(DoCommandFlag::Execute,rail,train_engine,false,INVALID_CARGO,ClientID::Invalid);REQUIRE(std::get<0>(extra).Succeeded());
	REQUIRE(CmdMoveRailVehicle(DoCommandFlag::Execute,std::get<1>(extra),train,true).Succeeded());REQUIRE(Vehicle::Get(train)->Next());
	++TimerGameTick::counter;const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);const auto actors=BuildInspectionProxyActors(*root);REQUIRE(actors);
	if(const char *output=std::getenv("WORLD3D_INSPECTION_OUTPUT"))REQUIRE(SaveOrLoad(output,SaveLoadOperation::Save,DetailedFileType::GameFile,Subdirectory::None,false)==SaveLoadResult::Ok);
	SetRendererAvailable(true);REQUIRE(HandleKeypress(WKC_CTRL|WKC_F3));
	const StrategyViewport viewport{{400,400,400,400},{0,0,400,400},1};
	for(const auto id:ids) {
		const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Vehicle,id.base());const auto actor=std::find_if(actors->begin(),actors->end(),[&](const auto &item){return item.key==key;});REQUIRE(actor!=actors->end());
		const auto &box=actor->pick.bounds;const auto hit=CastPickBound({{(box.min.x+box.max.x)*.5f,box.max.y+1,(box.min.z+box.max.z)*.5f},{0,-1,0}},actor->pick);REQUIRE(hit);
		REQUIRE(ResolveVehicleInspection(hit->hit,root->world_epoch)==id.base());
		REQUIRE(OpenVehicleInspection(hit->hit,root->world_epoch));REQUIRE(FindWindowById(WindowClass::VehicleView,id));
		for(const auto *child=Vehicle::Get(id)->Next();child;child=child->Next()) {
			auto part=hit->hit;part.key=Snapshot::CurrentSourceKey(RenderObjectCategory::Vehicle,child->index.base());
			REQUIRE(ResolveVehicleInspection(part,root->world_epoch)==id.base());REQUIRE(OpenVehicleInspection(part,root->world_epoch));CHECK_FALSE(FindWindowById(WindowClass::VehicleView,child->index));
			REQUIRE(FollowVehicle(child->index.base()));CHECK(FollowedVehicle()==key);
		}
		REQUIRE(OpenVehicleInspection(hit->hit,root->world_epoch));unsigned count=0;for(const auto *w:Window::Iterate())count+=w->window_class==WindowClass::VehicleView && w->window_number==id.base();CHECK(count==1);
		CloseWindowById(WindowClass::VehicleView,id);auto stale=hit->hit;++stale.key.generation;CHECK_FALSE(OpenVehicleInspection(stale,root->world_epoch));CHECK_FALSE(FindWindowById(WindowClass::VehicleView,id));CHECK_FALSE(OpenVehicleInspection(hit->hit,root->world_epoch+1));
		/* W10-022 activation is key-only and still rejects stale map/lifetime. */
		CHECK_FALSE(OpenVehicleInspectionKey(stale.key,root->world_epoch));CHECK_FALSE(OpenVehicleInspectionKey(key,root->world_epoch+1));
		REQUIRE(OpenVehicleInspectionKey(key,root->world_epoch));CHECK(FindWindowById(WindowClass::VehicleView,id));CloseWindowById(WindowClass::VehicleView,id);
		REQUIRE(FollowVehicle(id.base()));CHECK(FollowedVehicle()==key);
		const auto before=GetStrategyCameraState(1);REQUIRE(before);
		auto *vehicle=Vehicle::Get(id);const int old_x=vehicle->x_pos,old_y=vehicle->y_pos,old_z=vehicle->z_pos;
		for(int phase:{0,1}) {
			vehicle->x_pos=160+phase*16;vehicle->y_pos=320+phase*16;vehicle->z_pos=32;
			++TimerGameTick::counter;REQUIRE(Snapshot::PublishAfterGameTick());
			REQUIRE(AdvanceStrategyNavigation(.016,false,{false,false,true},viewport)>0);
			const auto after=GetStrategyCameraState(1);REQUIRE(after);CHECK(after->target.x==10+phase);CHECK(after->target.z==20+phase);CHECK(after->target.y==1);
			CHECK(after->yaw==before->yaw);CHECK(after->pitch==before->pitch);CHECK(after->distance==before->distance);
		}
		vehicle->x_pos=old_x;vehicle->y_pos=old_y;vehicle->z_pos=old_z;
		REQUIRE(HandleStrategyPointer(StrategyPointerAction::PanBegin,{200,200},viewport,{Backend::PointerConsumer::World}));CHECK_FALSE(FollowedVehicle());
		HandleStrategyPointer(StrategyPointerAction::End,{200,200},viewport,{Backend::PointerConsumer::World});
		REQUIRE(FollowVehicle(UINT32_MAX));CHECK_FALSE(FollowedVehicle());
		const auto engine=vehicle->engine_type;const auto depot=vehicle->tile;
		REQUIRE(FollowVehicle(id.base()));REQUIRE(CmdSellVehicle(DoCommandFlag::Execute,id,true,false,ClientID::Invalid).Succeeded());
		++TimerGameTick::counter;REQUIRE(Snapshot::PublishAfterGameTick());REQUIRE(AdvanceStrategyNavigation(.016,false,{false,false,true},viewport)>0);
		CHECK_FALSE(FollowedVehicle());CHECK_FALSE(OpenVehicleInspection(hit->hit,root->world_epoch));
		const auto reused=CmdBuildVehicle(DoCommandFlag::Execute,depot,engine,false,INVALID_CARGO,ClientID::Invalid);REQUIRE(std::get<0>(reused).Succeeded());REQUIRE(std::get<1>(reused)==id);
		++TimerGameTick::counter;REQUIRE(Snapshot::PublishAfterGameTick());CHECK(Snapshot::CurrentSourceKey(RenderObjectCategory::Vehicle,id.base()).generation>key.generation);
		CHECK_FALSE(OpenVehicleInspection(hit->hit,root->world_epoch));CHECK_FALSE(FollowedVehicle());
	}
	World3D::Invalidate();CHECK_FALSE(FollowedVehicle());
}
