/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/object_inspection.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../world3d/snapshot/openttd_entity_events.h"
#include "../world3d/world3d.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../openttd.h"
#include "../core/backup_type.hpp"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/landscape/landscape_build.h"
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
#include "../town.h"
#include "../town_map.h"
#include "../industry.h"
#include "../station_base.h"
#include "../station_map.h"
#include "../station_cmd.h"
#include "../newgrf_station.h"
#include "../road_cmd.h"
#include "../object_cmd.h"
#include "../object_map.h"
#include "../object_base.h"
#include "../industry_cmd.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../widget_type.h"
#include "../timer/timer_game_tick.h"
#include "../table/sprites.h"
#include "mock_environment.h"
#include <thread>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
TEST_CASE("W10-010 input owner reads exact live generation metadata without native pointer or source-thread capture") {
	AutoRestoreBackup mode(_game_mode,GameMode::Editor);Snapshot::StopTickSnapshotSource();
	struct Cleanup {~Cleanup(){Snapshot::StopTickSnapshotSource();World3D::Invalidate();}} cleanup;
	Map::Allocate(64,64);for(auto tile:Map::Iterate()) {if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,4);}
	World3D::Invalidate();const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);
	const auto tile=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,65);REQUIRE(tile.IsValid());CHECK(tile.generation==root->world_epoch);CHECK(tile.authoritative_id==65);
	Snapshot::NotifyEntityCreated(RenderObjectCategory::Industry,12345);const auto first=Snapshot::CurrentSourceKey(RenderObjectCategory::Industry,12345);REQUIRE(first.IsValid());
	RenderObjectKey from_input;std::thread input([&]{from_input=Snapshot::CurrentSourceKey(RenderObjectCategory::Industry,12345);});input.join();CHECK(from_input==first);
	Snapshot::NotifyEntityDeleted(RenderObjectCategory::Industry,12345);CHECK_FALSE(Snapshot::CurrentSourceKey(RenderObjectCategory::Industry,12345).IsValid());
	Snapshot::NotifyEntityCreated(RenderObjectCategory::Industry,12345);const auto reused=Snapshot::CurrentSourceKey(RenderObjectCategory::Industry,12345);CHECK(reused.generation>first.generation);
	/* No native Industry12345 exists: metadata alone cannot open a fake window. */
	PickResult hit{reused,PickLayer::Structure,1,{1,1,1},{0,1,0},{1,1}};
	CHECK_FALSE(ResolveObjectInspection(hit,root->world_epoch));CHECK_FALSE(OpenObjectInspection(hit,root->world_epoch));Snapshot::NotifyEntityDeleted(RenderObjectCategory::Industry,12345);
	Snapshot::NotifySnapshotHouseCreated(65);const auto house=Snapshot::CurrentSourceKey(RenderObjectCategory::House,65);REQUIRE(house.IsValid());Snapshot::NotifySnapshotHouseDeleted(65);CHECK_FALSE(Snapshot::CurrentSourceKey(RenderObjectCategory::House,65).IsValid());
	Snapshot::NotifySnapshotHouseCreated(65);CHECK(Snapshot::CurrentSourceKey(RenderObjectCategory::House,65).generation>house.generation);Snapshot::NotifySnapshotHouseDeleted(65);
	CHECK_FALSE(OpenObjectInspection({tile,PickLayer::Infrastructure,1,{1,1,1},{0,1,0},{1,1}},root->world_epoch+1));
}
extern EnumIndexArray<std::string,Searchpath,Searchpath::End> _searchpaths;
TEST_CASE("native W10-023 mixed inspection map builds every landscape component","[.world3d-native]") {
	const char *save=std::getenv("WORLD3D_INSPECTION_SAVE"),*binary=std::getenv("WORLD3D_INSPECTION_BINARY_DIR");REQUIRE(save);REQUIRE(binary);
	AutoRestoreBackup paths(_searchpaths);AutoRestoreBackup valid_paths(_valid_searchpaths);
	_searchpaths={};_searchpaths[Searchpath::BinaryDir]=binary;AppendPathSeparator(_searchpaths[Searchpath::BinaryDir]);_valid_searchpaths={Searchpath::BinaryDir};InitializeLanguagePacks();
	MockEnvironment::Instance();LoadFromConfig(false);
	BaseGraphics::FindSets();REQUIRE(BaseGraphics::SetSetByName("OpenGFX"));BaseSounds::FindSets();REQUIRE(BaseSounds::SetSetByName("NoSound"));BaseMusic::FindSets();REQUIRE(BaseMusic::SetSetByName("NoMusic"));
	DriverFactoryBase::SelectDriver("null",Driver::Type::Video);DriverFactoryBase::SelectDriver("null",Driver::Type::Sound);DriverFactoryBase::SelectDriver("null",Driver::Type::Music);
	AutoRestoreBackup mode(_game_mode,GameMode::Normal);Snapshot::StopTickSnapshotSource();
	struct Cleanup {~Cleanup(){Snapshot::StopTickSnapshotSource();World3D::Invalidate();}} cleanup;
	REQUIRE(SaveOrLoad(save,SaveLoadOperation::Load,DetailedFileType::GameFile,Subdirectory::None,false)==SaveLoadResult::Ok);
	World3D::Invalidate();const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);
	const std::atomic<uint64_t> epoch{root->world_epoch};
	std::set<std::tuple<uint8_t,bool,uint8_t>> water_shapes;
	for(const auto &[key,domains]:*root->chunks) {
		CAPTURE(key.x,key.y);const auto input=Landscape::AssembleLandscapeChunk(root,key);REQUIRE(input);
		const auto roads=Landscape::BuildRoadProxy(*input);CHECK(roads);
		const auto water=Landscape::BuildWaterProxy(*input);CHECK(water);CHECK(Landscape::BuildTreeProxy(*input));
		if(!water)for(const auto &tile:input->Water())if(water_shapes.emplace(uint8_t(tile.water),tile.coast,tile.slope).second)WARN("water class/coast/slope "<<uint8_t(tile.water)<<"/"<<tile.coast<<"/"<<unsigned(tile.slope));
		Landscape::TerrainBuildTicket ticket;ticket.key=key;ticket.width=root->width;ticket.height=root->height;ticket.world_epoch=root->world_epoch;ticket.revision=root->revision;ticket.build_id=1;ticket.input=domains;
		const auto terrain=Landscape::RunTerrainBuild(ticket,{{},epoch,root->world_epoch});REQUIRE(terrain.geometry);
		CHECK(Landscape::LandscapeTerrainColours(*input,*terrain.geometry,root->presentation->climate));
	}
}
TEST_CASE("native W10-010 original static inspection windows","[.world3d-native]") {
	const char *save=std::getenv("WORLD3D_INSPECTION_SAVE"),*binary=std::getenv("WORLD3D_INSPECTION_BINARY_DIR");REQUIRE(save);REQUIRE(binary);
	AutoRestoreBackup paths(_searchpaths);AutoRestoreBackup valid_paths(_valid_searchpaths);
	_searchpaths={};_searchpaths[Searchpath::BinaryDir]=binary;AppendPathSeparator(_searchpaths[Searchpath::BinaryDir]);_valid_searchpaths={Searchpath::BinaryDir};InitializeLanguagePacks();
	MockEnvironment::Instance();SetMouseCursor(SPR_CURSOR_MOUSE,PAL_NONE);LoadFromConfig(false);
	BaseGraphics::FindSets();REQUIRE(BaseGraphics::SetSetByName("OpenGFX"));BaseSounds::FindSets();REQUIRE(BaseSounds::SetSetByName("NoSound"));BaseMusic::FindSets();REQUIRE(BaseMusic::SetSetByName("NoMusic"));
	DriverFactoryBase::SelectDriver("null",Driver::Type::Video);DriverFactoryBase::SelectDriver("null",Driver::Type::Sound);DriverFactoryBase::SelectDriver("null",Driver::Type::Music);
	AutoRestoreBackup mode(_game_mode,GameMode::Normal);Snapshot::StopTickSnapshotSource();
	struct Cleanup {~Cleanup(){UnInitWindowSystem();Snapshot::StopTickSnapshotSource();World3D::Invalidate();}} cleanup;
	REQUIRE(SaveOrLoad(save,SaveLoadOperation::Load,DetailedFileType::GameFile,Subdirectory::None,false)==SaveLoadResult::Ok);
	REQUIRE(Town::GetNumItems()>0);CompanyID company=CompanyID::Invalid();for(auto *c:Company::Iterate()) {company=c->index;break;}REQUIRE(company!=CompanyID::Invalid());
	AutoRestoreBackup current(_current_company,company);AutoRestoreBackup local(_local_company,company);
	_settings_game.game_creation.world_presentation=WorldPresentation::Voxel;UpdateGUIZoom();InitWindowSystem();
	World3D::Invalidate();REQUIRE(Snapshot::PublishAfterGameTick());
	/* Bounded enumeration of valid command sites is fixture authoring,not a
	 * retry of failed verification. Only accepted queries execute once. */
	const auto place=[&](auto command) {
		for(TileIndex tile:Map::Iterate())if(IsInnerTile(tile) && IsTileType(tile,TileType::Clear) && command(DoCommandFlags{},tile).Succeeded()) {
			REQUIRE(command(DoCommandFlag::Execute,tile).Succeeded());return tile;
		}FAIL("no command-valid native fixture site");return INVALID_TILE;
	};
	const TileIndex depot=place([](DoCommandFlags flags,TileIndex tile){return CmdBuildRoadDepot(flags,tile,ROADTYPE_ROAD,DiagDirection::NW);});
	const TileIndex station=place([](DoCommandFlags flags,TileIndex tile){return CmdBuildRailStation(flags,tile,RAILTYPE_RAIL,Axis::X,1,1,STAT_CLASS_DFLT,0,StationID::Invalid(),true);});
	const TileIndex object=place([](DoCommandFlags flags,TileIndex tile){return CmdBuildObject(flags,tile,OBJECT_OWNED_LAND,0);});
	const TileIndex hq=place([](DoCommandFlags flags,TileIndex tile){return CmdBuildObject(flags,tile,OBJECT_HQ,0);});
	if(!Industry::GetNumItems())place([](DoCommandFlags flags,TileIndex tile){return CmdBuildIndustry(flags,tile,IndustryType{0},0,false,20261018);});
	++TimerGameTick::counter;const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);
	const auto actors=BuildInspectionProxyActors(*root);REQUIRE(actors);
	if(const char *output=std::getenv("WORLD3D_INSPECTION_OUTPUT"))REQUIRE(SaveOrLoad(output,SaveLoadOperation::Save,DetailedFileType::GameFile,Subdirectory::None,false)==SaveLoadResult::Ok);
	struct Expected {RenderObjectKey key;WindowClass window;uint32_t id;InspectionWindow kind;};std::vector<Expected> expected;
	for(const auto &actor:*actors)if(actor.key.category==RenderObjectCategory::House) {expected.push_back({actor.key,WindowClass::TownView,GetTownIndex(TileIndex{actor.key.authoritative_id}).base(),InspectionWindow::Town});break;}
	for(const auto &actor:*actors)if(actor.key.category==RenderObjectCategory::Industry) {expected.push_back({actor.key,WindowClass::IndustryView,actor.key.authoritative_id,InspectionWindow::Industry});break;}
	expected.push_back({Snapshot::CurrentSourceKey(RenderObjectCategory::Station,GetStationIndex(station).base()),WindowClass::StationView,GetStationIndex(station).base(),InspectionWindow::Station});
	expected.push_back({Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,depot.base()),WindowClass::VehicleDepot,depot.base(),InspectionWindow::Depot});
	expected.push_back({Snapshot::CurrentSourceKey(RenderObjectCategory::Object,GetObjectIndex(object).base()),WindowClass::LandInfo,0,InspectionWindow::Land});
	expected.push_back({Snapshot::CurrentSourceKey(RenderObjectCategory::Object,GetObjectIndex(hq).base()),WindowClass::Company,company.base(),InspectionWindow::Company});
	REQUIRE(expected.size()==6);
	const auto industry=std::find_if(expected.begin(),expected.end(),[](const auto &target){return target.kind==InspectionWindow::Industry;});REQUIRE(industry!=expected.end());
	const uint32_t oversized=industry->id+65536;Snapshot::NotifyEntityCreated(RenderObjectCategory::Industry,oversized);
	const PickResult wide{Snapshot::CurrentSourceKey(RenderObjectCategory::Industry,oversized),PickLayer::Structure,1,{1,1,1},{0,1,0},{1,1}};
	CHECK_FALSE(ResolveObjectInspection(wide,root->world_epoch));Snapshot::NotifyEntityDeleted(RenderObjectCategory::Industry,oversized);
	for(const auto &target:expected) {
		const auto actor=std::find_if(actors->begin(),actors->end(),[&](const auto &item){return item.key==target.key;});REQUIRE(actor!=actors->end());
		const auto &bounds=actor->pick.bounds;const auto picked=CastPickBound({{(bounds.min.x+bounds.max.x)*.5f,bounds.max.y+1,(bounds.min.z+bounds.max.z)*.5f},{0,-1,0}},actor->pick);REQUIRE(picked);
		const auto resolved=ResolveObjectInspection(picked->hit,root->world_epoch);REQUIRE(resolved);CHECK(resolved->window==target.kind);CHECK(resolved->id==target.id);
		CloseWindowById(target.window,target.id);REQUIRE(OpenObjectInspection(picked->hit,root->world_epoch));REQUIRE(FindWindowById(target.window,target.id));
		REQUIRE(OpenObjectInspection(picked->hit,root->world_epoch));unsigned count=0;for(const auto *window:Window::Iterate())count+=window->window_class==target.window && window->window_number==target.id;CHECK(count==1);
		CloseWindowById(target.window,target.id);auto stale=picked->hit;++stale.key.generation;CHECK_FALSE(OpenObjectInspection(stale,root->world_epoch));CHECK_FALSE(FindWindowById(target.window,target.id));
		/* W10-022 keyboard intent must share the original factory without a fake ray. */
		CHECK_FALSE(OpenObjectInspectionKey(stale.key,root->world_epoch));CHECK_FALSE(OpenObjectInspectionKey(target.key,root->world_epoch+1));
		REQUIRE(OpenObjectInspectionKey(target.key,root->world_epoch));CHECK(FindWindowById(target.window,target.id));CloseWindowById(target.window,target.id);
	}
}
