/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/picking/terrain_picker.h"
#include <chrono>
#include <set>
#include <thread>
#include <tuple>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
class GrassSceneSource final : public Snapshot::WorldSource {
public:
	explicit GrassSceneSource(uint32_t side):side(side) {}
	uint32_t Width() const override {return side;}
	uint32_t Height() const override {return side;}
	uint64_t Revision() const override {return revision;}
	Snapshot::EntitySnapshot ReadEntities() const override {return {};}
	std::optional<Snapshot::GrassSpriteSource> ReadGrassSpriteSource() const override {
		// Core binding fixture; cryptographic atlas admission is tested separately.
		Snapshot::GrassSpriteSource out;out.source_epoch=55;out.graphics_epoch=7;out.image=3981;out.local_id=3981;out.climate=0;out.draw_mode=Snapshot::IndexedDrawMode::Normal;out.origin_file="owned-source";out.origin_bytes=std::make_shared<const std::vector<uint8_t>>(std::initializer_list<uint8_t>{1,2,3});return out;
	}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress key) const override {
		Snapshot::ChunkSnapshot out;const auto bounds=BuildChunkBounds(key,side,side);
		for(int64_t y=std::max(int64_t{0},bounds->apron.y0);y<std::min(int64_t(side),bounds->apron.y1);++y)for(int64_t x=std::max(int64_t{0},bounds->apron.x0);x<std::min(int64_t(side),bounds->apron.x1);++x) {
			Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,uint32_t(y*side+x),17},uint32_t(x),uint32_t(y)};t.tile_class=Snapshot::TileClass::Clear;t.ground=Snapshot::GroundClass::Grass;t.density=x%16==2 && y%16==2?2:3;t.snow=snow;
			out.terrain.push_back(t);out.infrastructure.push_back({t.key,t.x,t.y});out.devices.push_back({t.key,t.x,t.y});
		}
		return out;
	}
	uint32_t side;uint64_t revision=1;bool snow=false;
};
CameraMatrices GrassCamera(uint32_t side) {
	const CameraDomain domain{{{0,0,0},{float(side),0,float(side)}},1};auto state=InitialCameraState(domain);REQUIRE(state);state->distance=100000;const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);return *camera;
}
void SettleGrass(LandscapeScene &scene,const std::shared_ptr<const Snapshot::WorldSnapshot> &root,const CameraMatrices &camera) {
	const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);
	do {REQUIRE(scene.Update(root,camera));const auto stats=scene.Statistics();if(stats.render_batches && stats.ready_batches==stats.render_batches && !stats.pending_jobs)return;std::this_thread::sleep_for(std::chrono::milliseconds(1));}while(std::chrono::steady_clock::now()<deadline);
	FAIL("grass landscape did not settle");
}
struct GrassTextures {
	Backend::TextureHandle indices,palette;
	GrassTerrainPainter style;
	Scene::TextureDescriptor lut;
	GrassTextures(Backend::NullRenderBackend &backend,const std::shared_ptr<const Snapshot::WorldSnapshot> &root) {
		const auto index=backend.Textures()->Create({4,4,Scene::TextureFormat::R8_UNorm,std::vector<uint8_t>(16,1)},false);REQUIRE(index);indices=index.Value();
		lut={256,1,Scene::TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(1024,255)};const auto colour=backend.Textures()->Create(lut,true);REQUIRE(colour);palette=colour.Value();
		Scene::MaterialDescriptor material;material.texture=indices;material.palette_texture=palette;material.roughness=1;auto proof=std::make_shared<Snapshot::GrassSpriteSource>(*root->grass_source);proof->origin_bytes=std::make_shared<const std::vector<uint8_t>>(*proof->origin_bytes);style={proof,{.25f,.25f,.75f,.75f},material};
	}
	void Release(Backend::NullRenderBackend &backend) {REQUIRE(backend.Textures()->Destroy(indices));REQUIRE(backend.Textures()->Destroy(palette));}
};
using FaceSignature=std::tuple<RenderObjectKey,uint32_t,uint32_t,bool,SurfaceRole,std::array<float,9>>;
void AddFaces(std::multiset<FaceSignature> &out,const TerrainMesh &mesh) {
	REQUIRE(mesh.faces.size()*3==mesh.indices.size());
	for(size_t face=0;face<mesh.faces.size();++face) {
		std::array<float,9> positions;for(unsigned c=0;c<3;++c){const auto p=mesh.vertices[mesh.indices[face*3+c]].position;positions[c*3]=p.x;positions[c*3+1]=p.y;positions[c*3+2]=p.z;}
		const auto &f=mesh.faces[face];out.emplace(f.owner,f.x,f.y,f.wall,f.role,positions);
	}
}
void CheckSameReceipts(const std::vector<LandscapeBatchView> &a,const std::vector<LandscapeBatchView> &b) {
	REQUIRE(a.size()==b.size());for(size_t i=0;i<a.size();++i) {
		CHECK(a[i].batch==b[i].batch);CHECK(a[i].geometry[0]==b[i].geometry[0]);CHECK(a[i].grass_geometry==b[i].grass_geometry);CHECK(a[i].meshes[0]==b[i].meshes[0]);CHECK(a[i].grass_mesh==b[i].grass_mesh);
		REQUIRE(a[i].grass_gpu);REQUIRE(b[i].grass_gpu);CHECK(a[i].grass_gpu->mesh==b[i].grass_gpu->mesh);CHECK(a[i].grass_gpu->material==b[i].grass_gpu->material);CHECK(a[i].grass_gpu->object==b[i].grass_gpu->object);
		if(a[i].gpu[0]) {REQUIRE(b[i].gpu[0]);CHECK(a[i].gpu[0]->mesh==b[i].gpu[0]->mesh);CHECK(a[i].gpu[0]->material==b[i].gpu[0]->material);}
	}
}
}
TEST_CASE("W44-008 grass landscape splits detailed and aggregate submitted terrain without losing faces or UV") {
	for(uint32_t side:{32u,144u}) {
		CAPTURE(side);GrassSceneSource source(side);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},9,{},55);REQUIRE(root);REQUIRE(root->grass_source);
		Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));GrassTextures textures(backend,root);LandscapeScene scene(backend,root,64,{},{},{},{},textures.style);const auto camera=GrassCamera(side);SettleGrass(scene,root,camera);
		const auto views=scene.View();bool aggregate=false;size_t grass_faces=0;
		for(const auto &view:views) {
			REQUIRE(view.ready);REQUIRE(view.data);REQUIRE(view.grass_geometry);REQUIRE(view.grass_mesh);REQUIRE(view.grass_gpu);REQUIRE(view.geometry[0]);aggregate|=view.batch.span>1;
			std::multiset<FaceSignature> full,shown;for(const auto &chunk:view.data->chunks)AddFaces(full,*chunk.terrain.geometry);AddFaces(shown,*view.geometry[0]);AddFaces(shown,*view.grass_geometry);CHECK(shown==full);
			CHECK(view.grass_mesh->indices==view.grass_geometry->indices);CHECK(view.grass_mesh->positions.size()==view.grass_geometry->vertices.size());
			const auto material=backend.Materials()->Info(view.grass_gpu->material);REQUIRE(material);CHECK(material.Value().descriptor.texture==textures.indices);CHECK(material.Value().descriptor.palette_texture==textures.palette);
			REQUIRE(view.gpu[0]);CHECK(view.gpu[0]->mesh!=view.grass_gpu->mesh);CHECK(view.gpu[0]->material!=view.grass_gpu->material);const auto plain=backend.Materials()->Info(view.gpu[0]->material);REQUIRE(plain);CHECK_FALSE(plain.Value().descriptor.texture);
			for(size_t face=0;face<view.grass_geometry->faces.size();++face) {
				const auto &f=view.grass_geometry->faces[face];CHECK_FALSE(f.wall);CHECK(f.role==SurfaceRole::Ground);CHECK(f.owner==RenderObjectKey{RenderObjectCategory::Tile,f.y*side+f.x,17});
				for(unsigned c=0;c<3;++c) {const auto index=view.grass_geometry->indices[3*face+c];const auto &v=view.grass_geometry->vertices[index];CHECK(v.uv==std::array<float,2>{.25f+(v.position.x-f.x)*.5f,.25f+(v.position.z-f.y)*.5f});CHECK(view.grass_mesh->uv0[index]==v.uv);CHECK(v.tint==std::array<uint8_t,4>{255,255,255,255});}
			}
			grass_faces+=view.grass_geometry->faces.size();
			if(Contains(view.batch,{0,0})) {const auto picker=Picking::TerrainPicker::Build(view.grass_geometry);REQUIRE(picker);const auto hit=picker->Cast({{8.5f,10,8.5f},{0,-1,0}},{Backend::PointerConsumer::World,false});REQUIRE(hit);CHECK(hit->key==RenderObjectKey{RenderObjectCategory::Tile,8*side+8,17});}
		}
		CHECK(aggregate==(side==144));CHECK(grass_faces==(size_t(side)*side-size_t(side/16)*(side/16))*2);
		const auto before=scene.Statistics();textures.lut.bytes[4]=17;REQUIRE(backend.Textures()->Update(textures.palette,textures.lut));for(int frame=0;frame<3;++frame)REQUIRE(scene.Update(root,camera));CheckSameReceipts(views,scene.View());CHECK(scene.Statistics().component_builds==before.component_builds);CHECK(scene.Statistics().uploads==before.uploads);
		const auto held=views.front().grass_geometry;const auto count=held->faces.size();REQUIRE(scene.Clear());CHECK(held->faces.size()==count);CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);textures.Release(backend);REQUIRE(backend.Shutdown());
	}
}
TEST_CASE("W44-008 grass landscape rejects a mismatched source binding before allocating scene resources") {
	GrassSceneSource source(32);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},9,{},55);REQUIRE(root);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));GrassTextures textures(backend,root);
	for(int mutation=0;mutation<5;++mutation) {
		CAPTURE(mutation);auto style=textures.style;auto proof=std::make_shared<Snapshot::GrassSpriteSource>(*style.source);
		if(mutation==0)style.source.reset();
		if(mutation==1)++proof->source_epoch;
		if(mutation==2)++proof->graphics_epoch;
		if(mutation==3)proof->origin_bytes=std::make_shared<const std::vector<uint8_t>>(std::initializer_list<uint8_t>{1,2,4});
		if(mutation==4)++proof->climate;
		if(mutation)style.source=proof;
		CHECK_THROWS_AS(LandscapeScene(backend,root,64,{},{},{},{},style),std::invalid_argument);CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);
	}
	textures.Release(backend);REQUIRE(backend.Shutdown());
}
TEST_CASE("W44-008 grass landscape preserves presented receipts when the next root changes source proof") {
	GrassSceneSource source(32);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},9,{},55);REQUIRE(root);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));GrassTextures textures(backend,root);LandscapeScene scene(backend,root,64,{},{},{},{},textures.style);const auto camera=GrassCamera(32);SettleGrass(scene,root,camera);const auto shown=scene.View();
	for(int mutation=0;mutation<4;++mutation) {
		CAPTURE(mutation);auto next=std::make_shared<Snapshot::WorldSnapshot>(*root);++next->revision;
		if(mutation==0)++next->indexed_source_epoch;
		if(mutation==1)next->grass_source.reset();
		if(mutation==2) {auto proof=std::make_shared<Snapshot::GrassSpriteSource>(*root->grass_source);proof->origin_bytes=std::make_shared<const std::vector<uint8_t>>(std::initializer_list<uint8_t>{1,2,4});next->grass_source=proof;}
		if(mutation==3) {auto prefs=std::make_shared<Snapshot::PresentationState>(*root->presentation);++prefs->climate;next->presentation=prefs;}
		CHECK_FALSE(scene.Prepare(next,camera));CheckSameReceipts(shown,scene.View());REQUIRE(scene.Update(root,camera));
	}
	REQUIRE(scene.Clear());textures.Release(backend);REQUIRE(backend.Shutdown());
}
TEST_CASE("W44-008 grass landscape hover restores base parts and grass removal retires only its surface") {
	for(uint32_t side:{32u,144u}) {
		CAPTURE(side);GrassSceneSource source(side);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},9,{},55);REQUIRE(root);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({512,512,512,512}));GrassTextures textures(backend,root);LandscapeScene scene(backend,root,64,{},{},{},{},textures.style);const auto camera=GrassCamera(side);SettleGrass(scene,root,camera);const auto base=scene.View();for(const auto &view:base)REQUIRE(view.grass_gpu);const auto stats=scene.Statistics();
		const Picking::HoverRenderItem effect{{RenderObjectCategory::Tile,8*side+8,17},Scene::RenderLayer::Selection,{.2f,.7f,1.f},Picking::PickLayer::Terrain};REQUIRE(scene.SetHover(effect));REQUIRE(scene.Update(root,camera));const auto tinted=scene.View();REQUIRE(tinted.size()==base.size());size_t changed=0;
		for(size_t i=0;i<base.size();++i) {
			REQUIRE(tinted[i].grass_gpu);if(Contains(base[i].batch,{0,0})) {REQUIRE(tinted[i].grass_mesh);CHECK(tinted[i].grass_mesh!=base[i].grass_mesh);CHECK(tinted[i].grass_mesh->colours!=base[i].grass_mesh->colours);++changed;}else CHECK(tinted[i].grass_mesh==base[i].grass_mesh);
			CHECK(tinted[i].grass_geometry==base[i].grass_geometry);const auto material=backend.Materials()->Info(tinted[i].grass_gpu->material);REQUIRE(material);CHECK(material.Value().descriptor.texture==textures.indices);CHECK(material.Value().descriptor.palette_texture==textures.palette);
		}
		CHECK(changed==1);CHECK(scene.Statistics().component_builds==stats.component_builds);CHECK(scene.Statistics().component_uploads==stats.component_uploads);REQUIRE(scene.SetHover({}));REQUIRE(scene.Update(root,camera));const auto restored=scene.View();for(size_t i=0;i<base.size();++i){CHECK(restored[i].grass_mesh==base[i].grass_mesh);CHECK(restored[i].meshes[0]==base[i].meshes[0]);}
		// Previously displayed batches count as ready; use the actual live-edit boundary to finish every source replacement.
		source.snow=true;++source.revision;const std::array dirty{Snapshot::WorldDirtyEvent{Snapshot::DirtyCategory::Terrain,Snapshot::TileDirtyRectangle{0,0,side,side}}};const auto next=builder.BuildAfterTick(source,dirty,{},{},9,{},55);REQUIRE(next);REQUIRE(scene.UpdateEdits(next,camera));for(const auto &view:scene.View()) {REQUIRE(view.ready);REQUIRE(view.data);CHECK(view.data->source==next);CHECK_FALSE(view.grass_gpu);CHECK_FALSE(view.grass_mesh);REQUIRE(view.geometry[0]);CHECK_FALSE(view.geometry[0]->indices.empty());REQUIRE(view.gpu[0]);}
		REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);CHECK_FALSE(base.front().grass_geometry->indices.empty());textures.Release(backend);REQUIRE(backend.Shutdown());
	}
}
