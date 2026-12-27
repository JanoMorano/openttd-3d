/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../world3d/coordinate.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../world3d/world3d.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../tree_map.h"
#include "../water_map.h"
#include "../road_map.h"
#include "../road.h"
#include "../viewport_func.h"
#include "../timer/timer_game_tick.h"
#include "../core/backup_type.hpp"
#include "../world3d/landscape/vs1_preview.h"
#include "../video/cocoa/world3d_landscape_journey_probe.h"
#include "../saveload/saveload_func.h"
#include "../settings_func.h"
#include "../gfx_func.h"
#include "../fileio_func.h"
#include "../strings_func.h"
#include "../base_media_func.h"
#include "../base_media_graphics.h"
#include "../base_media_sounds.h"
#include "../base_media_music.h"
#include "../driver.h"
#include "../table/sprites.h"
#include "mock_environment.h"
#include <chrono>
#include <iostream>
#include <thread>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
extern EnumIndexArray<std::string,Searchpath,Searchpath::End> _searchpaths;
namespace {
void SettleUpdate(LandscapeScene &scene,const std::shared_ptr<const Snapshot::WorldSnapshot> &root,const CameraMatrices &camera)
{
	const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
	do {
		REQUIRE(scene.Update(root,camera));const auto stats=scene.Statistics();
		if(stats.render_batches && stats.ready_batches==stats.render_batches && !stats.pending_jobs)return;
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}while(std::chrono::steady_clock::now()<deadline);
	FAIL("native landscape update did not settle within 30 seconds");
}
}
TEST_CASE("W09-028 native tree count change preserves unrelated road CPU and GPU components")
{
	const bool aggregate=GENERATE(false,true);
	AutoRestoreBackup mode(_game_mode,GameMode::Editor);
	struct Cleanup {~Cleanup(){Snapshot::StopTickSnapshotSource();World3D::Invalidate();}} cleanup;
	Snapshot::StopTickSnapshotSource();Map::Allocate(512,512);ResetRoadTypes();
	for(auto tile:Map::Iterate()) {if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,8);}
	const auto tree=TileXY(264,256),road=TileXY(264,264),water=TileXY(268,268);
	MakeTree(tree,TREE_TEMPERATE,0,TreeGrowthStage::Grown,TreeGround::Grass,3);
	MakeRoadNormal(road,ROAD_X,ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid(),OWNER_NONE,OWNER_NONE);
	MakeSea(water);
	World3D::Invalidate();const auto first=Snapshot::PublishAfterGameTick();REQUIRE(first);
	const CameraDomain domain{{{0,0,0},{512,8,512}},1};auto state=InitialCameraState(domain);REQUIRE(state);
	state->target={264,1,256};state->distance=8;state->yaw=45;
	if(aggregate) {state->target={0,0,0};state->distance=1000000;}
	const auto view_camera=BuildCameraMatrices(*state,domain);REQUIRE(view_camera);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));LandscapeScene scene(backend,first,aggregate?64:256);
	SettleUpdate(scene,first,*view_camera);const auto before=scene.View();const auto counts=scene.Statistics();
	if(aggregate)REQUIRE(std::any_of(before.begin(),before.end(),[](const auto &v){return v.batch.span>1 && Contains(v.batch,{16,16});}));
	REQUIRE(counts.tree_instances==1);REQUIRE(GetTreeCount(tree)==1);
	const auto tick=TimerGameTick::counter;
	/* Test-only authoritative script: native map setter plus the ordinary dirty hook. */
	AddTreeCount(tree,1);MarkTileDirtyByTile(tree);
	const auto next=Snapshot::PublishAfterGameTick();REQUIRE(next);REQUIRE(next->revision>first->revision);
	CHECK(next->timing.tick==tick);CHECK(GetTreeCount(tree)==2);
	const Snapshot::ChunkAddress owner{16,16};
	CHECK(next->chunks->at(owner).terrain==first->chunks->at(owner).terrain);
	CHECK(next->chunks->at(owner).infrastructure==first->chunks->at(owner).infrastructure);
	REQUIRE(next->chunks->at(owner).vegetation!=first->chunks->at(owner).vegetation);
	SettleUpdate(scene,next,*view_camera);const auto after=scene.View();REQUIRE(after.size()==before.size());
	CHECK(scene.Statistics().tree_instances==2);CHECK(scene.Statistics().terrain_builds==counts.terrain_builds);
	CHECK(scene.Statistics().component_builds[3]==counts.component_builds[3]+1);
	CHECK(scene.Statistics().component_uploads[3]==counts.component_uploads[3]+1);
	CHECK(scene.Statistics().uploaded_bytes==counts.uploaded_bytes+sizeof(Scene::PackedInstance));
	for(size_t part=0;part<3;++part) {CHECK(scene.Statistics().component_builds[part]==counts.component_builds[part]);CHECK(scene.Statistics().component_uploads[part]==counts.component_uploads[part]);}
	for(size_t i=0;i<before.size();++i) {
		CAPTURE(before[i].batch.origin.x,before[i].batch.origin.y,before[i].batch.span);
		REQUIRE(before[i].batch.origin==after[i].batch.origin);
		/* A vegetation-only source edit must not rebuild/reupload any paved road. */
		CHECK(after[i].geometry[2]==before[i].geometry[2]);
		REQUIRE(bool(after[i].gpu[2])==bool(before[i].gpu[2]));
		if(before[i].gpu[2]) {CHECK(after[i].gpu[2]->mesh==before[i].gpu[2]->mesh);CHECK(after[i].gpu[2]->material==before[i].gpu[2]->material);CHECK(after[i].gpu[2]->object==before[i].gpu[2]->object);}
	}
	auto previous=next;
	for(int edit=0;edit<3;++edit) {
		const auto baseline=scene.Statistics();const auto prior=scene.View();
		if(edit==0) {SetRoadBits(road,ROAD_ALL,RoadTramType::Road);MarkTileDirtyByTile(road);}
		if(edit==1) {SetTileHeight(TileXY(272,272),9);MarkTileDirtyByTile(TileXY(272,272));}
		if(edit==2) {MakeClear(water,ClearGround::Grass,3);MarkTileDirtyByTile(water);}
		const auto changed=Snapshot::PublishAfterGameTick();REQUIRE(changed);
		SettleUpdate(scene,changed,*view_camera);const auto current=scene.View();const auto updated=scene.Statistics();
		REQUIRE(current.size()==prior.size());
		for(size_t part=0;part<4;++part) {
			const bool required=edit==0?part==2:edit==1?part==0:part<=1;
			CAPTURE(aggregate,edit,part);
			if(required) {CHECK(updated.component_builds[part]>baseline.component_builds[part]);CHECK(updated.component_uploads[part]>baseline.component_uploads[part]);}
			else {CHECK(updated.component_builds[part]==baseline.component_builds[part]);CHECK(updated.component_uploads[part]==baseline.component_uploads[part]);if(part<3)for(size_t i=0;i<prior.size();++i)CHECK(current[i].geometry[part]==prior[i].geometry[part]);}
		}
		CHECK(updated.tree_instances==2);CHECK(updated.water_faces==(edit==2?0:2));CHECK(updated.road_faces==10);
		CHECK_FALSE(scene.Update(previous,*view_camera));previous=changed;
	}
	const auto quiet=scene.Statistics();for(int i=0;i<10;++i)REQUIRE(scene.Update(previous,*view_camera));
	CHECK(scene.Statistics().component_builds==quiet.component_builds);CHECK(scene.Statistics().component_uploads==quiet.component_uploads);CHECK(scene.Statistics().frame_uploaded_bytes==0);
	AddTreeCount(tree,1);MarkTileDirtyByTile(tree);const auto superseded=Snapshot::PublishAfterGameTick();REQUIRE(superseded);REQUIRE(scene.Update(superseded,*view_camera));
	AddTreeCount(tree,1);MarkTileDirtyByTile(tree);const auto newest=Snapshot::PublishAfterGameTick();REQUIRE(newest);REQUIRE(scene.Update(newest,*view_camera));
	SettleUpdate(scene,newest,*view_camera);CHECK(scene.Statistics().tree_instances==4);CHECK_FALSE(scene.Update(superseded,*view_camera));
	REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Instances()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);REQUIRE(backend.Shutdown());
}
TEST_CASE("W09-041 boundary ground density changes do not rebuild neighboring apron terrain")
{
	const bool aggregate=GENERATE(false,true);const uint32_t side=aggregate?256:64,coordinate=aggregate?128:16;
	AutoRestoreBackup mode(_game_mode,GameMode::Editor);
	struct Cleanup {~Cleanup(){Snapshot::StopTickSnapshotSource();World3D::Invalidate();}} cleanup;
	Snapshot::StopTickSnapshotSource();Map::Allocate(side,side);ResetRoadTypes();
	for(auto tile:Map::Iterate()) {if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,0);}
	World3D::Invalidate();const auto first=Snapshot::PublishAfterGameTick();REQUIRE(first);
	const CameraDomain domain{{{0,0,0},{float(side),0,float(side)}},1};auto state=InitialCameraState(domain);REQUIRE(state);
	state->target={0,0,0};state->yaw=45;state->distance=1000000;const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));LandscapeScene scene(backend,first,64);
	SettleUpdate(scene,first,*camera);const auto before=scene.View();const auto counts=scene.Statistics();
	const ChunkKey owner{coordinate/16,coordinate/16};
	if(aggregate)REQUIRE(std::any_of(before.begin(),before.end(),[&](const auto &v){return v.batch.span>1 && Contains(v.batch,owner);}));
	SetClearDensity(TileXY(coordinate,coordinate),1);MarkTileDirtyByTile(TileXY(coordinate,coordinate));
	const auto changed=Snapshot::PublishAfterGameTick();REQUIRE(changed);SettleUpdate(scene,changed,*camera);
	const auto after=scene.View();REQUIRE(after.size()==before.size());
	CHECK(scene.Statistics().terrain_builds==counts.terrain_builds);
	CHECK(scene.Statistics().component_builds[0]==counts.component_builds[0]+1);
	CHECK(scene.Statistics().component_uploads[0]==counts.component_uploads[0]+1);
	for(size_t i=0;i<before.size();++i) {
		CAPTURE(aggregate,before[i].batch.origin.x,before[i].batch.origin.y);
		if(Contains(before[i].batch,owner)) {CHECK(after[i].meshes[0]!=before[i].meshes[0]);}
		else {CHECK(after[i].geometry[0]==before[i].geometry[0]);REQUIRE(after[i].gpu[0]);REQUIRE(before[i].gpu[0]);CHECK(after[i].gpu[0]->mesh==before[i].gpu[0]->mesh);CHECK(after[i].gpu[0]->material==before[i].gpu[0]->material);}
	}
	REQUIRE(scene.Clear());REQUIRE(backend.Shutdown());
}
TEST_CASE("W09-042 early preparation hands ready changed chunks to one present")
{
	AutoRestoreBackup mode(_game_mode,GameMode::Editor);
	struct Cleanup {~Cleanup(){Snapshot::StopTickSnapshotSource();World3D::Invalidate();}} cleanup;
	Snapshot::StopTickSnapshotSource();Map::Allocate(64,64);ResetRoadTypes();
	for(auto tile:Map::Iterate()) {if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,8);}
	World3D::Invalidate();const auto first=Snapshot::PublishAfterGameTick();REQUIRE(first);
	const CameraDomain domain{{{0,0,0},{64,8,64}},1};auto state=InitialCameraState(domain);REQUIRE(state);
	state->target={32,0,32};state->distance=1000000;const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));LandscapeScene scene(backend,first);
	SettleUpdate(scene,first,*camera);const auto before=scene.Statistics();REQUIRE(before.ready_batches==16);
	for(uint32_t y=8;y<32;y+=16)for(uint32_t x=8;x<32;x+=16) {SetClearDensity(TileXY(x,y),1);MarkTileDirtyByTile(TileXY(x,y));}
	const auto changed=Snapshot::PublishAfterGameTick();REQUIRE(changed);
	REQUIRE(scene.Prepare(changed,*camera));CHECK(scene.Statistics().uploads==before.uploads);
	/* A readiness test,NOT a latency measurement: only Commit may run until ready.
	 * No extra Prepare/Update/present may rescue jobs left undispatched. */
	const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
	do {REQUIRE(scene.Commit());if(!scene.Statistics().pending_jobs)break;std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(std::chrono::steady_clock::now()<deadline);
	CHECK(scene.Statistics().pending_jobs==0);CHECK(scene.Statistics().component_builds[0]==before.component_builds[0]+4);
	CHECK(scene.Statistics().component_uploads[0]==before.component_uploads[0]+4);CHECK(backend.FrameCount()==0);
	for(size_t part=1;part<4;++part) {CHECK(scene.Statistics().component_builds[part]==before.component_builds[part]);CHECK(scene.Statistics().component_uploads[part]==before.component_uploads[part]);}
	CHECK_FALSE(scene.Prepare(first,*camera));const auto quiet=scene.Statistics();for(int i=0;i<10;++i)REQUIRE(scene.Commit());
	CHECK(scene.Statistics().uploads==quiet.uploads);CHECK(scene.Statistics().frame_uploaded_bytes==0);
	REQUIRE(backend.BeginFrame());REQUIRE(backend.Submit());REQUIRE(backend.CompositeGui());REQUIRE(backend.EndFrame());CHECK(backend.FrameCount()==1);
	REQUIRE(scene.Clear());CHECK_FALSE(scene.Commit());REQUIRE(backend.Shutdown());
}
TEST_CASE("W09-029 camera journey follows frozen waypoints without extrapolation")
{
	struct Expected {double t;float x,z,yaw;};
	for(const auto e:std::array<Expected,9>{{{0,256,256,45},{60,136,256,90},{120,16,256,135},{240,16,16,225},{330,256,256,270},{420,496,496,315},{510,376,376,0},{600,256,256,45},{180,16,136,180}}}) {
		const auto camera=World3DLandscapeJourneyCamera(e.t);REQUIRE(camera);
		CHECK(camera->target.x==e.x);CHECK(camera->target.z==e.z);CHECK(camera->yaw==e.yaw);CHECK(camera->pitch==55);CHECK(camera->distance==32);
	}
	CHECK_FALSE(World3DLandscapeJourneyCamera(-1));CHECK_FALSE(World3DLandscapeJourneyCamera(601));
	CHECK_FALSE(World3DLandscapeJourneyCamera(std::numeric_limits<double>::quiet_NaN()));
}
TEST_CASE("W09-029 window journey waits for AppKit transition completion, not early style bits")
{
	CHECK_FALSE(World3DLandscapeJourneyFullscreenReady(true, true, false));
	CHECK_FALSE(World3DLandscapeJourneyFullscreenReady(false, false, false));
	CHECK(World3DLandscapeJourneyFullscreenReady(true, true, true));
	CHECK(World3DLandscapeJourneyFullscreenReady(false, false, true));
	CHECK_FALSE(World3DLandscapeJourneyFullscreenReady(true, false, true));
	CHECK_FALSE(World3DLandscapeJourneyFullscreenReady(false, true, true));
}
TEST_CASE("W09-029 soak excludes focus loss and verifies the presented route")
{
	World3DLandscapeJourneyClock clock;
	REQUIRE(clock.Observe(10,true));REQUIRE(clock.Observe(12,true));CHECK(clock.Elapsed()==2);
	REQUIRE(clock.Observe(13,false));REQUIRE(clock.Observe(90,false));CHECK(clock.Elapsed()==2);CHECK_FALSE(clock.Active());
	REQUIRE(clock.Observe(91,true));CHECK(clock.Elapsed()==2);REQUIRE(clock.Observe(94,true));CHECK(clock.Elapsed()==5);
	CHECK_FALSE(clock.Observe(93,true));CHECK_FALSE(clock.Observe(std::numeric_limits<double>::quiet_NaN(),true));CHECK(clock.Elapsed()==5);
	CHECK(World3DLandscapeJourneyPoseMatches({{16,2,16},225,55,32},240));
	CHECK_FALSE(World3DLandscapeJourneyPoseMatches({{16,2,107.26669f},190.775f,55,32},240));
	CHECK_FALSE(World3DLandscapeJourneyPoseMatches({{16,2,16},225,55,12},240));
	CHECK_FALSE(World3DLandscapeJourneyPoseMatches({{16,2,16},225,20,32},240));
	CHECK(World3DLandscapeJourneyPoseMatches({{376,2,376},360,55,32},510));
}
TEST_CASE("W09-028 frozen native VS1 mutations reach resources within one tick and one frame","[.world3d-native]")
{
	const char *save=std::getenv("WORLD3D_LANDSCAPE_UPDATES_SAVE");REQUIRE(save);
	const char *binary=std::getenv("WORLD3D_LANDSCAPE_UPDATES_BINARY_DIR");REQUIRE(binary);
	const bool phased=std::getenv("WORLD3D_LANDSCAPE_PHASED")!=nullptr;
	const bool deadline_mode=std::getenv("WORLD3D_LANDSCAPE_DEADLINE")!=nullptr;
	AutoRestoreBackup paths(_searchpaths);AutoRestoreBackup valid_paths(_valid_searchpaths);
	_searchpaths={};_searchpaths[Searchpath::BinaryDir]=binary;AppendPathSeparator(_searchpaths[Searchpath::BinaryDir]);_valid_searchpaths={Searchpath::BinaryDir};InitializeLanguagePacks();
	MockEnvironment::Instance();SetMouseCursor(SPR_CURSOR_MOUSE,PAL_NONE);LoadFromConfig(false);
	BaseGraphics::FindSets();REQUIRE(BaseGraphics::SetSetByName("OpenGFX"));
	BaseSounds::FindSets();REQUIRE(BaseSounds::SetSetByName("NoSound"));
	BaseMusic::FindSets();REQUIRE(BaseMusic::SetSetByName("NoMusic"));
	DriverFactoryBase::SelectDriver("null",Driver::Type::Video);
	DriverFactoryBase::SelectDriver("null",Driver::Type::Sound);
	DriverFactoryBase::SelectDriver("null",Driver::Type::Music);
	AutoRestoreBackup mode(_game_mode,GameMode::Normal);AutoRestoreBackup preview(vs1_preview);
	struct Cleanup {~Cleanup(){Snapshot::StopTickSnapshotSource();World3D::Invalidate();}} cleanup;
	Snapshot::StopTickSnapshotSource();vs1_preview.Request();
	REQUIRE(SaveOrLoad(save,SaveLoadOperation::Load,DetailedFileType::GameFile,Subdirectory::None,false)==SaveLoadResult::Ok);
	REQUIRE(vs1_preview.Active());REQUIRE(Map::SizeX()==512);REQUIRE(Map::SizeY()==512);
	size_t water=0,roads=0,trees=0,instances=0;
	for(auto tile:Map::Iterate()) {if(IsTileType(tile,TileType::Water))++water;if(IsTileType(tile,TileType::Road))++roads;if(IsTileType(tile,TileType::Trees)) {++trees;instances+=GetTreeCount(tile);}}
	CHECK(water==1308);CHECK(roads==115);CHECK(trees==34);CHECK(instances==91);
	World3D::Invalidate();StateGameLoop();const auto root=Snapshot::LatestTickSnapshot();REQUIRE(root);
	CHECK(root->width==512);CHECK(root->height==512);CHECK(root->timing.tick==TimerGameTick::counter);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));LandscapeScene scene(backend,root);
	const CameraDomain domain{{{0,0,0},{512,66,512}},1};auto state=InitialCameraState(domain);REQUIRE(state);
	auto current=root;constexpr std::array<const char *,4> names{"terrain","water","road","trees"};
	constexpr std::array<std::pair<uint32_t,uint32_t>,4> sites{{{272,272},{112,256},{256,264},{264,256}}};
	const auto displayed_matches=[&](size_t part,uint32_t x,uint32_t y) {
		const auto tile=TileXY(x,y);const ChunkKey key{x/16,y/16};const auto views=scene.View();
		for(const auto &view:views)if(Contains(view.batch,key)) {
			if(!view.ready || !view.data)return false;
			const auto &d=view.data->source->chunks->at(key);
			const auto t=std::find_if(d.terrain->begin(),d.terrain->end(),[&](const auto &t){return t.x==x && t.y==y;});if(t==d.terrain->end())return false;
			if(part==0) {
				const auto [slope,base]=GetTileSlopeZ(tile);bool corner=false;
				for(const auto &v:view.geometry[0]->vertices)if(v.position.x==x && v.position.z==y && std::abs(v.position.y-TileHeight(tile)*World3D::Coordinate::HEIGHT_SCALE)<1e-6f)corner=true;
				return t->slope==uint8_t(slope) && t->base_height==base && corner;
			}
			if(part==1)return t->tile_class==Snapshot::TileClass::Clear && std::none_of(view.geometry[1]->faces.begin(),view.geometry[1]->faces.end(),[&](const auto &f){return f.owner.authoritative_id==tile.base();});
			if(part==2) {
				const auto f=std::find_if(d.infrastructure->begin(),d.infrastructure->end(),[&](const auto &f){return f.x==x && f.y==y;});
				const auto bits=GetRoadBits(tile,RoadTramType::Road).base();
				const auto faces=std::count_if(view.geometry[2]->faces.begin(),view.geometry[2]->faces.end(),[&](const auto &f){return f.owner.authoritative_id==tile.base();});
				return f!=d.infrastructure->end() && f->road_bits==bits && faces==2+2*std::popcount(bits);
			}
			const auto v=std::find_if(d.vegetation->begin(),d.vegetation->end(),[&](const auto &v){return v.x==x && v.y==y;});size_t count=0;
			for(const auto &chunk:view.data->chunks)for(const auto &slot:chunk.trees.slots)for(const auto &instance:slot)if(instance.object_id.authoritative_id==tile.base())++count;
			return v!=d.vegetation->end() && v->tree_count==GetTreeCount(tile) && count==GetTreeCount(tile);
		}
		return false;
	};
	for(size_t part=0;part<4;++part) {
		const auto [x,y]=sites[part];const auto tile=TileXY(x,y);const auto [slope,base]=GetTileSlopeZ(tile);
		state->target={float(x),base*.25f,float(y)};state->distance=12;const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);
		SettleUpdate(scene,current,*camera);const auto before=scene.Statistics();const auto tick=TimerGameTick::counter;
		const auto accepted=std::chrono::steady_clock::now();
		/* Test-only authoritative script; production player-command gate stays read-only. */
		if(part==0) {REQUIRE(TileHeight(tile)==8);SetTileHeight(tile,9);}
		if(part==1) {REQUIRE(IsTileType(tile,TileType::Water));MakeClear(tile,ClearGround::Grass,3);}
		if(part==2) {auto bits=GetRoadBits(tile,RoadTramType::Road);if(bits.Test(RoadBit::NE))bits.Reset(RoadBit::NE);else bits.Set(RoadBit::NE);REQUIRE(!bits.None());SetRoadBits(tile,bits,RoadTramType::Road);}
		if(part==3) {REQUIRE(GetTreeCount(tile)==1);AddTreeCount(tile,1);}
		MarkTileDirtyByTile(tile);StateGameLoop();const auto next=Snapshot::LatestTickSnapshot();REQUIRE(next);REQUIRE(next->revision>current->revision);CHECK(next->timing.tick==tick);
		const auto start=std::chrono::steady_clock::now();const auto frame=backend.FrameCount();
		bool visible=false;uint64_t drawn=0;
		if(deadline_mode) {
			const auto interval=std::chrono::microseconds(1000000/60);
			const auto deadline=accepted+std::chrono::milliseconds(MILLISECONDS_PER_TICK)+interval;
			auto scheduled=start;
			do {
				if(std::chrono::steady_clock::now()>=deadline)break;
				REQUIRE(scene.Prepare(next,*camera));REQUIRE(scene.Commit());
				REQUIRE(backend.BeginFrame());REQUIRE(backend.Submit());REQUIRE(backend.CompositeGui());REQUIRE(backend.EndFrame());++drawn;
				visible=displayed_matches(part,x,y);if(visible)break;
				/* Match Tick/Paint/Sleep ordering: pace AFTER an actual frame,
				 * never grant workers a readiness wait between Prepare and Commit. */
				scheduled+=interval;if(scheduled>=deadline)break;
				std::this_thread::sleep_until(scheduled);
			}while(std::chrono::steady_clock::now()<deadline);
		} else if(phased) {
			REQUIRE(scene.Prepare(next,*camera));
			/* Fixed TARGET_FRAME60Hz schedule,not a readiness wait or extra frame.
			 * Physical GUI/Metal timing is independently required by W09-029. */
			std::this_thread::sleep_until(start+std::chrono::microseconds(1000000/60));
			REQUIRE(scene.Commit());
		} else {REQUIRE(scene.Update(next,*camera));}
		if(!deadline_mode) {REQUIRE(backend.BeginFrame());REQUIRE(backend.Submit());REQUIRE(backend.CompositeGui());REQUIRE(backend.EndFrame());drawn=1;visible=displayed_matches(part,x,y);}
		const auto micros=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-start).count();
		const auto command_micros=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now()-accepted).count();
		std::cerr<<fmt::format("W09-028 deadline={} phased={} domain={} tick={} publication={} frame={} drawn={} visible={} resource_frame_us={} command_to_frame_us={}\n",deadline_mode,phased,names[part],tick,next->revision,backend.FrameCount(),drawn,visible,micros,command_micros);
		CAPTURE(names[part],x,y);CHECK(drawn>=1);CHECK(backend.FrameCount()==frame+drawn);CHECK(visible);
		if(phased || deadline_mode)CHECK(command_micros<=MILLISECONDS_PER_TICK*1000+1000000/60);
		const auto presented=scene.Statistics();
		/* Diagnose eventual semantics separately; this never substitutes for the acceptance check. */
		SettleUpdate(scene,next,*camera);CHECK(displayed_matches(part,x,y));const auto after=scene.Statistics();
		/* Settling must not rescue missing required component work at deadline. */
		if(deadline_mode) {CHECK(after.component_builds==presented.component_builds);CHECK(after.component_uploads==presented.component_uploads);}
		for(size_t component=0;component<4;++component) {
			const bool required=part==0?component==0:part==1?component<=1:part==2?component==2:component==3;
			CAPTURE(component);
			if(required) {CHECK(after.component_builds[component]>before.component_builds[component]);CHECK(after.component_uploads[component]>before.component_uploads[component]);}
			else {CHECK(after.component_builds[component]==before.component_builds[component]);CHECK(after.component_uploads[component]==before.component_uploads[component]);}
		}
		current=next;
	}
	REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Instances()->LiveCount()==0);
	CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);REQUIRE(backend.Shutdown());
}
