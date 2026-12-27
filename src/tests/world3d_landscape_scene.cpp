/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/backend/null_backend.h"
#include <chrono>
#include <thread>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
class SceneSource final : public Snapshot::WorldSource {
public:
	explicit SceneSource(uint32_t side=32):side(side) {}
	uint32_t Width() const override {return side;}uint32_t Height() const override {return side;}uint64_t Revision() const override {return revision;}
	Snapshot::EntitySnapshot ReadEntities() const override {return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress key) const override {
		++reads;Snapshot::ChunkSnapshot out;const auto bounds=BuildChunkBounds(key,side,side);
		for(int64_t y=std::max(int64_t{0},bounds->apron.y0);y<std::min(int64_t(side),bounds->apron.y1);++y)for(int64_t x=std::max(int64_t{0},bounds->apron.x0);x<std::min(int64_t(side),bounds->apron.x1);++x) {
			Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,uint32_t(y*side+x),17},uint32_t(x),uint32_t(y)};t.tile_class=Snapshot::TileClass::Clear;t.ground=Snapshot::GroundClass::Grass;t.density=3;Snapshot::InfrastructureRecord f{t.key,t.x,t.y};
			if(x==15 && y==15) {t.tile_class=Snapshot::TileClass::Water;t.water=Snapshot::WaterClass::Sea;}
			if(x==16 && y==15) {t.tile_class=Snapshot::TileClass::Road;f.road_type=0;f.road_bits=10;}
			if((x==15 || (extra_tree && x==14)) && y==16) {t.tile_class=Snapshot::TileClass::Trees;t.tree_ground=Snapshot::TreeGroundClass::Grass;t.tree_density=3;out.vegetation.push_back({t.key,t.x,t.y,4,0,3});}
			if(x==16 && y==16) {t.base_height=lift;t.slope=1;f.surface_base_height=lift;f.surface_slope=1;}
			out.terrain.push_back(t);out.infrastructure.push_back(f);out.devices.push_back({t.key,t.x,t.y});
		}
		return out;
	}
	uint32_t side;uint64_t revision=1;uint8_t lift=1;mutable size_t reads=0;bool extra_tree=false;
};
CameraMatrices Camera(uint32_t side,Vec3 target,float distance) {const CameraDomain domain{{{0,0,0},{float(side),0,float(side)}},1};auto state=InitialCameraState(domain);REQUIRE(state);state->target=target;state->distance=distance;const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);return *camera;}
void Settle(LandscapeScene &scene,const std::shared_ptr<const Snapshot::WorldSnapshot> &root,const CameraMatrices &camera) {
	int timeout_seconds=30;
#ifndef NDEBUG
	if(root->width==1024 && root->height==1024)timeout_seconds=120;
#endif
	const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(timeout_seconds);
	do {REQUIRE(scene.Update(root,camera));const auto stats=scene.Statistics();if(stats.render_batches && stats.ready_batches==stats.render_batches && !stats.pending_jobs)return;std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(std::chrono::steady_clock::now()<deadline);
	const auto stats=scene.Statistics();CAPTURE(root->width,stats.ready_batches,stats.render_batches,stats.pending_jobs,stats.terrain_builds,stats.uploads);
	FAIL("landscape did not settle within " << timeout_seconds << " seconds");
}
}
TEST_CASE("W09-027 owning asynchronous landscape installs all four classes and quiet frames upload nothing")
{
	SceneSource source;auto root=[&] {Snapshot::SnapshotBuilder builder;return builder.BuildAfterTick(source,{},{},{},9);}();const auto reads=source.reads;const auto camera=Camera(32,{16,0,16},200);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));
	LandscapeScene scene(backend,root);REQUIRE(scene.Update(root,camera));Settle(scene,root,camera);const auto ready=scene.Statistics();CHECK(ready.mandatory_chunks==4);CHECK(ready.render_batches==4);CHECK(ready.ready_batches==4);CHECK(ready.proxy_batches==0);CHECK(ready.detailed_resident==4);CHECK(ready.tree_instances==4);CHECK(ready.water_faces==2);CHECK(ready.road_faces==6);CHECK(source.reads==reads);
	const auto views=scene.View();REQUIRE(views.size()==4);for(const auto &v:views) {CHECK(v.ready);REQUIRE(v.data);REQUIRE(v.geometry[0]);CHECK(v.gpu[0]);for(const auto &face:v.geometry[0]->faces)CHECK(face.owner==RenderObjectKey{RenderObjectCategory::Tile,face.y*32+face.x,17});}
	for(const auto &v:views) {const auto material=backend.Materials()->Info(v.gpu[0]->material);REQUIRE(material);CHECK(material.Value().descriptor.roughness==1);}
	for(int frame=0;frame<30;++frame)REQUIRE(scene.Update(root,camera));const auto quiet=scene.Statistics();CHECK(quiet.terrain_builds==ready.terrain_builds);CHECK(quiet.uploads==ready.uploads);CHECK(quiet.frame_uploaded_bytes==0);CHECK(source.reads==reads);
	for(size_t i=0;i<views.size();++i) {const auto current=scene.View();CHECK(current[i].gpu[0]->mesh==views[i].gpu[0]->mesh);}
	const auto objects=backend.Objects()->LiveCount();auto wrong=std::make_shared<Snapshot::WorldSnapshot>(*root);wrong->world_epoch=10;CHECK_FALSE(scene.Update(wrong,camera));CHECK(backend.Objects()->LiveCount()==objects);CHECK_FALSE(scene.Update({},camera));
	LandscapeSceneStats foreign;size_t foreign_views=99;bool foreign_clear=true;std::thread other([&] {foreign=scene.Statistics();foreign_views=scene.View().size();foreign_clear=bool(scene.Clear());});other.join();CHECK(foreign.render_batches==0);CHECK(foreign_views==0);CHECK_FALSE(foreign_clear);CHECK(backend.Objects()->LiveCount()==objects);
	REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Instances()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);REQUIRE(backend.Shutdown());
}

TEST_CASE("W39 review hover changes only matching displayed tree colours and restores them on toggle or target change")
{
	SceneSource source; source.extra_tree=true; Snapshot::SnapshotBuilder builder; auto root=builder.BuildAfterTick(source,{},{},{},9);
	const auto camera=Camera(32,{16,0,16},100); Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({512,512,512,512}));
	LandscapeScene scene(backend,root); Settle(scene,root,camera);
	const auto instances=[&] {
		std::vector<Scene::PackedInstance> out;
		for(const auto &view:scene.View()) for(auto batch:view.tree_batches) if(batch) {const auto data=backend.Instances()->Info(batch); REQUIRE(data); out.insert(out.end(),data.Value().instances.begin(),data.Value().instances.end());}
		std::sort(out.begin(),out.end(),[](auto &a,auto &b){return std::tie(a.object_id,a.transform)<std::tie(b.object_id,b.transform);}); return out;
	};
	const auto before=instances(); REQUIRE(before.size()==8);
	for(uint32_t id:{527u,526u}) {
		REQUIRE(scene.SetHover(Picking::HoverRenderItem{{RenderObjectCategory::Tile,id,17},Scene::RenderLayer::Selection,{1,.75f,.2f}})); REQUIRE(scene.Update(root,camera));
		const auto tinted=instances(); REQUIRE(tinted.size()==before.size());
		for(size_t i=0;i<before.size();++i) {
			CHECK(tinted[i].object_id==before[i].object_id); CHECK(tinted[i].transform==before[i].transform); CHECK(tinted[i].company_colour==before[i].company_colour); CHECK(tinted[i].colour[3]==before[i].colour[3]);
			if(tinted[i].object_id[1]==id) CHECK(tinted[i].colour!=before[i].colour); else CHECK(tinted[i].colour==before[i].colour);
		}
	}
	REQUIRE(scene.SetHover({})); REQUIRE(scene.Update(root,camera)); const auto cleared=instances(); REQUIRE(cleared.size()==before.size());
	for(size_t i=0;i<before.size();++i) CHECK(cleared[i].colour==before[i].colour);
	const auto uploads=scene.Statistics().presentation_uploads; REQUIRE(scene.Update(root,camera)); CHECK(scene.Statistics().presentation_uploads==uploads);
	REQUIRE(scene.Clear()); REQUIRE(backend.Shutdown());
}
TEST_CASE("W44 no-tree diagnostic omits preparation and GPU trees without filtering native source")
{
	SceneSource source;Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},9);REQUIRE(root);
	const auto camera=Camera(32,{16,0,16},48);Backend::NullRenderBackend normal,empty;
	REQUIRE(normal.Initialize({512,512,512,512}));REQUIRE(empty.Initialize({512,512,512,512}));
	LandscapeScene trees(normal,root),bare(empty,root,256,{},{},{},{},{},false);
	Settle(trees,root,camera);Settle(bare,root,camera);
	CHECK(trees.Statistics().tree_instances==4);CHECK(bare.Statistics().tree_instances==0);
	CHECK(bare.Statistics().component_builds[3]==0);CHECK(bare.Statistics().component_uploads[3]==0);
	CHECK(empty.Instances()->LiveCount()==0);
	CHECK(empty.Meshes()->LiveCount()+1==normal.Meshes()->LiveCount());
	CHECK(empty.Materials()->LiveCount()+1==normal.Materials()->LiveCount());
	const auto full=trees.View(),without=bare.View();REQUIRE(full.size()==without.size());
	for(size_t i=0;i<full.size();++i) {
		CHECK(without[i].data->source==root);CHECK(full[i].batch==without[i].batch);
		for(size_t part=0;part<3;++part) {
			const auto &a=*full[i].geometry[part],&b=*without[i].geometry[part];CHECK(a.indices==b.indices);REQUIRE(a.vertices.size()==b.vertices.size());
			for(size_t v=0;v<a.vertices.size();++v){CHECK(a.vertices[v].position.x==b.vertices[v].position.x);CHECK(a.vertices[v].position.y==b.vertices[v].position.y);CHECK(a.vertices[v].position.z==b.vertices[v].position.z);}
		}
	}
	REQUIRE(trees.Clear());REQUIRE(bare.Clear());REQUIRE(normal.Shutdown());REQUIRE(empty.Shutdown());
}
TEST_CASE("W09-027 full-map exact batches preserve every chunk within bounded scene residency")
{
	for(uint32_t side:{512u,1024u}) {
		SceneSource source(side);auto root=[&] {Snapshot::SnapshotBuilder builder;return builder.BuildAfterTick(source,{},{},{},9);}();std::weak_ptr<const Snapshot::WorldSnapshot> held=root;Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));LandscapeScene scene(backend,root,64);const auto camera=Camera(side,{side*.5f,0,side*.5f},1000000);REQUIRE(scene.Update(root,camera));CHECK(scene.Statistics().pending_jobs<=8);Settle(scene,root,camera);const auto stats=scene.Statistics();CHECK(stats.mandatory_chunks==size_t(side/16)*(side/16));CHECK(stats.render_batches<=64);CHECK(stats.detailed_resident<=64);CHECK(stats.ready_batches==stats.render_batches);CHECK(stats.tree_instances==4);CHECK(stats.water_faces==2);CHECK(stats.road_faces==6);std::set<ChunkKey> owned;
		for(const auto &v:scene.View()) {REQUIRE(v.ready);REQUIRE(v.data);for(const auto &chunk:v.data->chunks)CHECK(owned.insert(chunk.terrain.key).second);}
		CHECK(owned.size()==size_t(side/16)*(side/16));const auto quiet=scene.Statistics();REQUIRE(scene.Update(root,camera));CHECK(scene.Statistics().uploads==quiet.uploads);CHECK(scene.Statistics().terrain_builds==quiet.terrain_builds);root.reset();CHECK_FALSE(held.expired());REQUIRE(scene.Clear());CHECK(held.expired());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);REQUIRE(backend.Shutdown());
	}
}
TEST_CASE("W09-027 cached terrain revisits do not rebuild and replaced publications reject stale jobs")
{
	SceneSource source(128);Snapshot::SnapshotBuilder builder;auto root=builder.BuildAfterTick(source,{},{},{},9);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));LandscapeScene scene(backend,root,64);const auto a=Camera(128,{16,0,16},8),b=Camera(128,{112,0,112},8);Settle(scene,root,a);Settle(scene,root,b);const auto before=scene.Statistics();Settle(scene,root,a);CHECK(scene.Statistics().terrain_builds==before.terrain_builds);CHECK(scene.Statistics().detailed_resident<=64);
	++source.revision;source.lift=2;const std::array changes{Snapshot::WorldDirtyEvent{Snapshot::DirtyCategory::Terrain,Snapshot::TileDirtyRectangle{16,16,17,17}}};const auto next=builder.BuildAfterTick(source,changes,{},{},9);REQUIRE(scene.Update(next,a));CHECK_FALSE(scene.Update(root,a));Settle(scene,next,a);CHECK(scene.Statistics().source_revision==next->revision);for(const auto &v:scene.View())if(v.ready) {REQUIRE(v.data);CHECK(v.data->world_epoch==9);}
	REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Instances()->LiveCount()==0);REQUIRE(backend.Shutdown());
}

TEST_CASE("W09-045 immutable scene inputs validate once while changed and malformed domains are checked")
{
	SceneSource source;Snapshot::SnapshotBuilder builder;auto root=builder.BuildAfterTick(source,{},{},{},9);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));
	LandscapeScene scene(backend,root);const auto camera=Camera(32,{16,0,16},200);Settle(scene,root,camera);
	const auto ready=scene.Statistics();CHECK(ready.chunk_validations==4);
	for(int frame=0;frame<30;++frame)REQUIRE(scene.Update(root,camera));
	CHECK(scene.Statistics().chunk_validations==ready.chunk_validations);
	auto shared=std::make_shared<Snapshot::WorldSnapshot>(*root);++shared->revision;
	REQUIRE(scene.Update(shared,camera));CHECK(scene.Statistics().chunk_validations==ready.chunk_validations);
	for(int domain=0;domain<5;++domain) {
		auto next=std::make_shared<Snapshot::WorldSnapshot>(*shared);
		auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*shared->chunks);
		auto &d=chunks->at({0,0});
		switch(domain) {
			case 0:d.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(*d.terrain);break;
			case 1:d.infrastructure=std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(*d.infrastructure);break;
			case 2:d.structures=std::make_shared<const std::vector<Snapshot::StructureRecord>>(*d.structures);break;
			case 3:d.vegetation=std::make_shared<const std::vector<Snapshot::VegetationRecord>>(*d.vegetation);break;
			case 4:d.devices=std::make_shared<const std::vector<Snapshot::DeviceRecord>>(*d.devices);break;
		}
		next->chunks=chunks;++next->revision;const auto before=scene.Statistics().chunk_validations;
		Settle(scene,next,camera);CHECK(scene.Statistics().chunk_validations==before+1);
		shared=next;
	}
	for(int domain=0;domain<5;++domain) {
		auto bad=std::make_shared<Snapshot::WorldSnapshot>(*shared);
		auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*shared->chunks);auto &d=chunks->at({0,0});
		switch(domain) {case 0:d.terrain.reset();break;case 1:d.infrastructure.reset();break;case 2:d.structures.reset();break;case 3:d.vegetation.reset();break;case 4:d.devices.reset();break;}
		bad->chunks=chunks;const auto before=scene.Statistics().chunk_validations;
		CHECK_FALSE(scene.Prepare(bad,camera));CHECK(scene.Statistics().chunk_validations==before+1);
		REQUIRE(scene.Update(shared,camera));
	}
	CHECK(scene.Statistics().component_uploads==ready.component_uploads);
	REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);REQUIRE(backend.Shutdown());
}

TEST_CASE("W09-045 failed proxy creation cannot admit unvalidated all-null domains")
{
	SceneSource source(16);Snapshot::SnapshotBuilder builder;auto root=builder.BuildAfterTick(source,{},{},{},9);
	auto incomplete=std::make_shared<Snapshot::WorldSnapshot>(*root);auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*root->chunks);
	auto &d=chunks->at({0,0});auto terrain=std::make_shared<std::vector<Snapshot::TerrainRecord>>(*d.terrain);
	auto foundations=std::make_shared<std::vector<Snapshot::InfrastructureRecord>>(*d.infrastructure);
	std::erase_if(*terrain,[](const auto &t){return t.x==1 && t.y==1;});std::erase_if(*foundations,[](const auto &t){return t.x==1 && t.y==1;});
	d.terrain=terrain;d.infrastructure=foundations;incomplete->chunks=chunks;REQUIRE(AssembleLandscapeChunk(incomplete,{0,0}));
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));LandscapeScene scene(backend,root);const auto camera=Camera(16,{8,0,8},200);
	const auto failed=scene.Prepare(incomplete,camera);REQUIRE_FALSE(failed);CHECK(failed.GetError().Message()=="invalid proxy source");
	auto bad=std::make_shared<Snapshot::WorldSnapshot>(*root);auto empty=std::make_shared<Snapshot::ChunkDomainsMap>(*root->chunks);empty->at({0,0})={};bad->chunks=empty;
	CHECK_FALSE(scene.Prepare(bad,camera));
	REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);REQUIRE(backend.Shutdown());
}

TEST_CASE("W10-021 owning scene restores face hover and native tree masks without rebuilding components") {
	SceneSource source;Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},9);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));LandscapeScene scene(backend,root);const auto camera=Camera(32,{16,0,16},200);Settle(scene,root,camera);
	const auto base=scene.View();const auto stats=scene.Statistics();const auto objects=backend.Objects()->LiveCount(),materials=backend.Materials()->LiveCount(),meshes=backend.Meshes()->LiveCount();
	const auto effect=Picking::BuildHoverHighlight(Picking::PickResult{{RenderObjectCategory::Tile,10*32+10,17},Picking::PickLayer::Terrain,1,{10,0,10},{0,1,0},{10,10}});REQUIRE(effect);
	REQUIRE(scene.SetHover(effect));REQUIRE(scene.Update(root,camera));auto views=scene.View();REQUIRE(views.size()==base.size());unsigned changed=0;
	for(size_t i=0;i<views.size();++i) {
		if(views[i].batch.origin==ChunkKey{0,0}) {CHECK(views[i].gpu[0]->mesh!=base[i].gpu[0]->mesh);CHECK(views[i].meshes[0]!=base[i].meshes[0]);++changed;}
		else CHECK(views[i].gpu[0]->mesh==base[i].gpu[0]->mesh);
		for(size_t part=1;part<3;++part)if(base[i].gpu[part])CHECK(views[i].gpu[part]->mesh==base[i].gpu[part]->mesh);
	}CHECK(changed==1);CHECK(scene.Statistics().component_builds==stats.component_builds);CHECK(scene.Statistics().component_uploads==stats.component_uploads);
	const auto stable=views[0].gpu[0]->mesh;REQUIRE(scene.Update(root,camera));CHECK(scene.View()[0].gpu[0]->mesh==stable);
	REQUIRE(scene.SetHover({}));REQUIRE(scene.Update(root,camera));views=scene.View();for(size_t i=0;i<views.size();++i)CHECK(views[i].meshes[0]==base[i].meshes[0]);
	auto moved=*effect;moved.target={RenderObjectCategory::Tile,16*32+16,17};REQUIRE(scene.SetHover(moved));REQUIRE(scene.Update(root,camera));
	++source.revision;source.lift=2;const std::array changes{Snapshot::WorldDirtyEvent{Snapshot::DirtyCategory::Terrain,Snapshot::TileDirtyRectangle{16,16,17,17}}};const auto changed_root=builder.BuildAfterTick(source,changes,{},{},9);Settle(scene,changed_root,camera);
	for(const auto &view:scene.View())if(view.batch.origin==ChunkKey{1,1}) {
		REQUIRE(view.geometry[0]);const auto base_descriptor=Landscape::TerrainDescriptor(*view.geometry[0]);REQUIRE(base_descriptor);
		const auto expected=Picking::HighlightLandscapeMesh(*view.geometry[0],std::make_shared<const Scene::MeshDescriptor>(*base_descriptor),moved,Scene::MaterialDescriptor{});REQUIRE(expected);REQUIRE(*expected);CHECK(view.meshes[0]->indices==(*expected)->indices);CHECK(view.meshes[0]->colours==(*expected)->colours);
		CHECK(std::any_of(view.meshes[0]->positions.begin(),view.meshes[0]->positions.end(),[](const auto p){return p.y>=.75f;}));
	}
	REQUIRE(scene.SetHover({}));REQUIRE(scene.Update(changed_root,camera));const auto source_stats=scene.Statistics();
	for(unsigned phase=0;phase<20;++phase) {
		auto next=std::make_shared<Snapshot::WorldSnapshot>(*changed_root);next->revision+=phase+1;auto prefs=std::make_shared<Snapshot::PresentationState>(*changed_root->presentation);prefs->transparency=1u<<1;prefs->invisibility=phase%2?1u<<1:0;next->presentation=prefs;
		REQUIRE(scene.Update(next,camera));CHECK(scene.Statistics().tree_instances==(phase%2?0:4));
		unsigned count=0;for(const auto &view:scene.View())for(const auto batch:view.tree_batches)if(batch) {
			const auto actual=backend.Instances()->Info(batch);REQUIRE(actual);count+=actual.Value().instances.size();
			const auto material=backend.Materials()->Info(actual.Value().key.material);REQUIRE(material);CHECK(material.Value().descriptor.mode==Scene::MaterialMode::Transparent);CHECK(material.Value().descriptor.base_colour[3]==Approx(.35f));CHECK(actual.Value().key.layer==Scene::RenderLayer::Transparent);
		}CHECK(count==(phase%2?0:4));CHECK(backend.Objects()->LiveCount()==objects);CHECK(backend.Materials()->LiveCount()<=materials+1);CHECK(backend.Meshes()->LiveCount()==meshes);
		CHECK(scene.Statistics().component_builds==source_stats.component_builds);CHECK(scene.Statistics().component_uploads==source_stats.component_uploads);
	}
	REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Instances()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);REQUIRE(backend.Shutdown());
}
