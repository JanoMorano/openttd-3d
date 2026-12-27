/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/frontend/road_presenter.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../world3d/world3d.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../road_map.h"
#include "../road.h"
#include "../viewport_func.h"
#include "../openttd.h"
#include "../timer/timer_game_tick.h"
#include "../core/backup_type.hpp"
#include <filesystem>
#include <fstream>
#include <thread>
using namespace World3D;

TEST_CASE("W41-005 four native road state edits update only roads before the next frame")
{
	AutoRestoreBackup mode(_game_mode,GameMode::Editor);
	struct Cleanup {~Cleanup(){Snapshot::StopTickSnapshotSource();Invalidate();}} cleanup;
	Snapshot::StopTickSnapshotSource();Map::Allocate(64,64);ResetRoadTypes();
	for(auto tile:Map::Iterate()) {if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,4);}
	const auto road=TileXY(24,24),mixed=TileXY(26,24),crossing=TileXY(28,24);
	MakeRoadNormal(road,ROAD_X,ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid(),OWNER_NONE,OWNER_NONE);
	MakeRoadNormal(mixed,ROAD_X,ROADTYPE_ROAD,ROADTYPE_TRAM,TownID::Invalid(),OWNER_NONE,OWNER_NONE);SetRoadBits(mixed,ROAD_Y,RoadTramType::Tram);
	MakeRoadCrossing(crossing,OWNER_NONE,OWNER_NONE,OWNER_NONE,Axis::X,RAILTYPE_RAIL,ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid());
	Invalidate();auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/roads/road.vox.json");REQUIRE(file);
	const auto art=Frontend::ReadRoadAppearance(std::string{std::istreambuf_iterator<char>(file),{}});REQUIRE(art);
	const CameraDomain domain{{{0,0,0},{64,4,64}},1};auto state=InitialCameraState(domain);REQUIRE(state);state->target={26,1,24};state->distance=10;
	const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));
	Landscape::RoadPainter painter{[art=art.Value()](const auto &input){return Frontend::BuildVoxelRoads(input,art);},Landscape::RoadProxyMaterial()};
	Landscape::LandscapeScene scene(backend,root,256,{},{},{},painter);
	for(unsigned frame=0;frame<30000;++frame) {REQUIRE(scene.Update(root,*camera));const auto stats=scene.Statistics();if(stats.render_batches && stats.ready_batches==stats.render_batches && !stats.pending_jobs)break;std::this_thread::sleep_for(std::chrono::milliseconds(1));}
	REQUIRE(scene.Statistics().ready_batches==scene.Statistics().render_batches);
	const auto crossing_height=[&](const auto &views) {
		float height=-INFINITY;
		for(const auto &view:views)if(view.geometry[2]) {const auto &mesh=*view.geometry[2];for(size_t f=0;f<mesh.faces.size();++f)if(mesh.faces[f].owner.authoritative_id==crossing.base())for(unsigned c=0;c<3;++c)height=std::max(height,mesh.vertices[mesh.indices[f*3+c]].position.y);}
		return height;
	};
	CHECK(crossing_height(scene.View())==Approx(1.875f));
	for(unsigned edit=0;edit<4;++edit) {
		const auto before=scene.View();const auto counts=scene.Statistics();const auto tick=TimerGameTick::counter;
		const auto tile=edit<2?road:edit==2?mixed:crossing;
		if(edit==0)SetDisallowedRoadDirections(road,DisallowedRoadDirection::Northbound);
		if(edit==1)StartRoadWorks(road);
		if(edit==2) {SetRoadBits(mixed,ROAD_Y,RoadTramType::Road);SetRoadBits(mixed,ROAD_X,RoadTramType::Tram);}
		if(edit==3)BarCrossing(crossing);
		MarkTileDirtyByTile(tile);const auto next=Snapshot::PublishAfterGameTick();REQUIRE(next);REQUIRE(next->revision>root->revision);CHECK(next->timing.tick==tick);
		REQUIRE(scene.UpdateEdits(next,*camera));const auto after=scene.View();const auto updated=scene.Statistics();
		CAPTURE(edit);CHECK(updated.component_builds[2]==counts.component_builds[2]+1);CHECK(updated.component_uploads[2]==counts.component_uploads[2]+1);
		for(unsigned part:{0u,1u,3u}) {CHECK(updated.component_builds[part]==counts.component_builds[part]);CHECK(updated.component_uploads[part]==counts.component_uploads[part]);}
		REQUIRE(after.size()==before.size());bool changed=false;
		for(size_t i=0;i<before.size();++i) {
			if(Landscape::Contains(before[i].batch,{1,1})) {CHECK(after[i].geometry[2]!=before[i].geometry[2]);changed=true;}
			else CHECK(after[i].geometry[2]==before[i].geometry[2]);
			for(unsigned part:{0u,1u}) {CHECK(after[i].geometry[part]==before[i].geometry[part]);CHECK(after[i].gpu[part].has_value()==before[i].gpu[part].has_value());if(before[i].gpu[part])CHECK(after[i].gpu[part]->mesh==before[i].gpu[part]->mesh);}
		}
		CHECK(changed);CHECK(updated.ready_batches==updated.render_batches);root=next;
		CHECK(crossing_height(after)==Approx(edit==3?1.28125f:1.875f));
	}
	const auto quiet=scene.Statistics();REQUIRE(scene.UpdateEdits(root,*camera));CHECK(scene.Statistics().component_uploads==quiet.component_uploads);
	REQUIRE(scene.Clear());REQUIRE(backend.Shutdown());
}

TEST_CASE("W41-005 crossing arms follow both native road axes and barred state")
{
	const auto axis=GENERATE(Axis::X,Axis::Y);const bool barred=GENERATE(false,true);
	AutoRestoreBackup mode(_game_mode,GameMode::Editor);struct Cleanup {~Cleanup(){Snapshot::StopTickSnapshotSource();Invalidate();}} cleanup;
	Snapshot::StopTickSnapshotSource();Map::Allocate(64,64);ResetRoadTypes();
	for(auto tile:Map::Iterate()) {if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,4);}
	const auto tile=TileXY(24,24);MakeRoadCrossing(tile,OWNER_NONE,OWNER_NONE,OWNER_NONE,axis,RAILTYPE_RAIL,ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid());SetCrossingBarred(tile,barred);
	Invalidate();const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);
	const auto input=Landscape::AssembleLandscapeChunk(root,{1,1});REQUIRE(input);
	Frontend::RoadAppearance art;art.extended=true;art.colours={{{64,64,64,255},{100,100,100,255},{50,50,50,255}}};
	Landscape::TerrainMesh mesh;REQUIRE(Frontend::AppendVoxelCrossings(*input,art,mesh));REQUIRE(Landscape::TerrainDescriptor(mesh));
	float minx=INFINITY,maxx=-INFINITY,minz=INFINITY,maxz=-INFINITY,maxy=-INFINITY;
	for(const auto &v:mesh.vertices) {maxy=std::max(maxy,v.position.y);if(v.position.y<=1.25f)continue;minx=std::min(minx,v.position.x);maxx=std::max(maxx,v.position.x);minz=std::min(minz,v.position.z);maxz=std::max(maxz,v.position.z);}
	CHECK(maxy==Approx(barred?1.28125f:1.875f));
	// Both arm hinge positions and perpendicular span are literal native-axis expectations.
	CHECK((axis==Axis::X?minx:minz)==Approx(24.15625f));CHECK((axis==Axis::X?maxx:maxz)==Approx(24.84375f));
	CHECK((axis==Axis::X?minz:minx)==Approx(barred?24.1875f:24.15625f));CHECK((axis==Axis::X?maxz:maxx)==Approx(barred?24.8125f:24.84375f));
}

TEST_CASE("W41-GATE apron road removal and swap restore seam walls without neighbour decoration uploads")
{
	const unsigned edit=GENERATE(0u,1u,2u,3u);
	AutoRestoreBackup mode(_game_mode,GameMode::Editor);struct Cleanup {~Cleanup(){Snapshot::StopTickSnapshotSource();Invalidate();}} cleanup;
	Snapshot::StopTickSnapshotSource();Map::Allocate(64,64);ResetRoadTypes();
	for(auto tile:Map::Iterate()) {if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,4);}
	const auto left=TileXY(15,24),right=TileXY(16,24);
	MakeRoadNormal(left,ROAD_X,ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid(),OWNER_NONE,OWNER_NONE);
	if(edit==3)MakeRoadCrossing(right,OWNER_NONE,OWNER_NONE,OWNER_NONE,Axis::X,RAILTYPE_RAIL,ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid());
	else {MakeRoadNormal(right,ROAD_X,ROADTYPE_ROAD,edit==1?ROADTYPE_TRAM:INVALID_ROADTYPE,TownID::Invalid(),OWNER_NONE,OWNER_NONE);if(edit==1)SetRoadBits(right,ROAD_Y,RoadTramType::Tram);}
	Invalidate();const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/roads/road.vox.json");REQUIRE(file);const auto art=Frontend::ReadRoadAppearance(std::string{std::istreambuf_iterator<char>(file),{}});REQUIRE(art);
	const CameraDomain domain{{{0,0,0},{64,4,64}},1};auto state=InitialCameraState(domain);REQUIRE(state);state->target={16,1,24};state->distance=8;const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));
	Landscape::RoadPainter painter{[art=art.Value()](const auto &input){return Frontend::BuildVoxelRoads(input,art);},Landscape::RoadProxyMaterial()};Landscape::LandscapeScene scene(backend,root,256,{},{},{},painter);
	for(unsigned i=0;i<30000;++i) {REQUIRE(scene.Update(root,*camera));const auto s=scene.Statistics();if(s.render_batches && s.ready_batches==s.render_batches && !s.pending_jobs)break;std::this_thread::sleep_for(std::chrono::milliseconds(1));}
	const auto before=scene.View();const auto baseline=scene.Statistics();
	const auto old=std::ranges::find_if(before,[](const auto &v){return v.batch.origin==Landscape::ChunkKey{0,1} && v.batch.span==1;});REQUIRE(old!=before.end());
	const auto east_faces=[&](const auto &mesh) {unsigned count=0;for(size_t f=0;f<mesh.faces.size();++f)if(mesh.faces[f].owner.authoritative_id==left.base() && mesh.faces[f].wall) {const auto &v=mesh.vertices[mesh.indices[f*3]];const auto normal=Landscape::UnpackTerrainNormal(v.normal);if(normal && normal->x>.9f && v.position.x==16)++count;}return count;};
	if(edit==0)CHECK(east_faces(*old->geometry[2])==0);
	if(edit==0)MakeClear(right,ClearGround::Grass,3);
	if(edit==1){SetRoadBits(right,ROAD_Y,RoadTramType::Road);SetRoadBits(right,ROAD_X,RoadTramType::Tram);}
	if(edit==2){SetDisallowedRoadDirections(right,DisallowedRoadDirection::Northbound);StartRoadWorks(right);}
	if(edit==3)BarCrossing(right);
	MarkTileDirtyByTile(right);const auto next=Snapshot::PublishAfterGameTick();REQUIRE(next);REQUIRE(scene.UpdateEdits(next,*camera));const auto after=scene.View();
	const auto current=std::ranges::find_if(after,[](const auto &v){return v.batch.origin==Landscape::ChunkKey{0,1} && v.batch.span==1;});REQUIRE(current!=after.end());
	const auto input=Landscape::AssembleLandscapeChunk(next,{0,1});REQUIRE(input);const auto fresh=Frontend::BuildVoxelRoads(*input,art.Value());REQUIRE(fresh);
	CAPTURE(edit);CHECK(current->geometry[2]->indices==fresh->mesh.indices);CHECK(current->geometry[2]->faces==fresh->mesh.faces);
	CHECK(std::ranges::equal(current->geometry[2]->vertices,fresh->mesh.vertices,[](const auto &a,const auto &b){return a.position.x==b.position.x && a.position.y==b.position.y && a.position.z==b.position.z && a.normal==b.normal && a.uv==b.uv && a.tint==b.tint && a.material==b.material;}));
	CHECK((current->geometry[2]!=old->geometry[2])==(edit<2));if(edit==0)CHECK(east_faces(*current->geometry[2])==12);
	CHECK(scene.Statistics().component_uploads[2]==baseline.component_uploads[2]+(edit<2?2:1));
	for(unsigned part:{0u,1u,3u}) {CHECK(scene.Statistics().component_builds[part]==baseline.component_builds[part]);CHECK(scene.Statistics().component_uploads[part]==baseline.component_uploads[part]);}
	REQUIRE(scene.Clear());REQUIRE(backend.Shutdown());
}
