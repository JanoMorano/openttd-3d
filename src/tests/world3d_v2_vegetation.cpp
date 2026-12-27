/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/frontend/vegetation_presenter.h"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/backend/null_backend.h"
#include <filesystem>
#include <fstream>
#include <chrono>
#include <thread>
using namespace World3D;
using namespace World3D::Frontend;
namespace {
std::string VegetationBytes(const std::string &name)
{
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"build/v2/GEOMETRY-DETAIL-20261025/packs"/name);
	REQUIRE(file.good()); return {std::istreambuf_iterator<char>(file),{}};
}
std::array<std::string,3> VegetationPacks() { return {VegetationBytes("trees-lod0.pack.json"),VegetationBytes("trees-lod1.pack.json"),VegetationBytes("trees-lod2.pack.json")}; }
std::shared_ptr<const VegetationAppearance> VegetationArt()
{
	const auto bytes=VegetationPacks(); const auto art=ReadVegetationAppearance(VegetationBytes("trees.mapping.json"),{bytes[0],bytes[1],bytes[2]}); REQUIRE(art); return art.Value();
}
class VegetationSource final : public Snapshot::WorldSource {
public:
	uint8_t type=0,growth=3,count=4,slope=0;
	uint32_t side=16;
	uint32_t Width() const override { return this->side; } uint32_t Height() const override { return this->side; } uint64_t Revision() const override { return 1; }
	Snapshot::EntitySnapshot ReadEntities() const override { return {}; }
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress key) const override {
		Snapshot::ChunkSnapshot out;const auto bounds=Landscape::BuildChunkBounds(key,this->side,this->side);
		for(int64_t y=std::max<int64_t>(0,bounds->apron.y0);y<std::min<int64_t>(this->side,bounds->apron.y1);++y)for(int64_t x=std::max<int64_t>(0,bounds->apron.x0);x<std::min<int64_t>(this->side,bounds->apron.x1);++x) {
			Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,uint32_t(y*this->side+x),17},uint32_t(x),uint32_t(y)};t.base_height=4;t.tile_class=Snapshot::TileClass::Clear;t.ground=Snapshot::GroundClass::Grass;t.density=3;
			if(x==0 && y==0){t.tile_class=Snapshot::TileClass::Trees;t.tree_ground=Snapshot::TreeGroundClass::Grass;t.tree_density=3;t.slope=this->slope;out.vegetation.push_back({t.key,t.x,t.y,this->count,this->type,this->growth});}
			out.terrain.push_back(t);out.infrastructure.push_back({t.key,t.x,t.y});out.devices.push_back({t.key,t.x,t.y});
		}
		return out;
	}
};
std::optional<Landscape::LandscapeChunkInput> VegetationInput(const VegetationSource &source)
{ Snapshot::SnapshotBuilder builder;return Landscape::AssembleLandscapeChunk(builder.BuildAfterTick(source,{},{},{},7),{0,0}); }
Vec3 VegetationPoint(const Scene::InstanceDescriptor &i,Vec3 p) {
	const auto &m=i.transform;return {m[0]*p.x+m[1]*p.y+m[2]*p.z+m[3],m[4]*p.x+m[5]*p.y+m[6]*p.z+m[7],m[8]*p.x+m[9]*p.y+m[10]*p.z+m[11]};
}
}
TEST_CASE("W37-007 admitted owned catalogue has thirty true voxel models and rejects incomplete bindings")
{
	const auto art=VegetationArt();
	for(const auto &model:art->models)for(const auto &lod:model) {REQUIRE(lod);CHECK(Scene::ValidateMeshDescriptor(*lod));CHECK(lod->bounds.min.y==0);CHECK(lod->positions.size()>=24);}
	const auto mapping=VegetationBytes("trees.mapping.json");const auto packs=VegetationPacks();const auto original=nlohmann::json::parse(mapping);
	for(int invalid=0;invalid<5;++invalid) {auto bad=original;
		if(invalid==0)bad["types"].erase(bad["types"].begin());if(invalid==1)bad["types"][0][1]=3;if(invalid==2)bad["types"][27][2]=99;if(invalid==3)bad["growth_scales"].erase(bad["growth_scales"].begin());if(invalid==4)bad["kind"]="billboards";
		CHECK_FALSE(ReadVegetationAppearance(bad.dump(),{packs[0],packs[1],packs[2]}));
	}
	CHECK_FALSE(ReadVegetationAppearance(mapping,{"{}",packs[1],packs[2]}));
	auto shifted=nlohmann::json::parse(packs[0]);shifted["models"][0]["anchors"]["root"]={0,1,0};
	CHECK_FALSE(ReadVegetationAppearance(mapping,{shifted.dump(),packs[1],packs[2]}));
	// The slanted normals of ADR-015 are admitted within a tight tolerance, never an unnormalised one.
	auto bent=nlohmann::json::parse(packs[0]);bent["models"][0]["vertices"][0][4]=2.0;
	CHECK_FALSE(ReadVegetationAppearance(mapping,{bent.dump(),packs[1],packs[2]}));
	auto flat=nlohmann::json::parse(packs[0]);for(size_t i=3;i<6;++i)flat["models"][0]["vertices"][0][i]=0.0;
	CHECK_FALSE(ReadVegetationAppearance(mapping,{flat.dump(),packs[1],packs[2]}));
}
TEST_CASE("Geometry tree profiles retain closed volumes with independently budgeted quality and distance")
{
	const auto art=VegetationArt();
	REQUIRE(art->models[0].size()==12);
	for(const auto &model:art->models)for(const auto &mesh:model) {
		REQUIRE(mesh);CHECK(Scene::ValidateMeshDescriptor(*mesh));CHECK(mesh->bounds.min.y==0);
	}
	// ADR-015 low-poly broadleaf: a once-subdivided icosahedron crown, a smaller lobe and a prism trunk cost 188
	// triangles; High 150 and the coarser profiles must therefore fall back to the next authored volume.
	CHECK(art->models[0][0]->indices.size()/3==188);
	CHECK(art->models[0][3]->indices.size()/3<=150);
	CHECK(art->models[0][6]->indices.size()/3<=100);
	CHECK(art->models[0][9]->indices.size()/3<=66);
	for(size_t model=0;model<art->models.size();++model)for(size_t lod=0;lod<3;++lod)for(size_t profile=1;profile<4;++profile)
		CHECK(art->models[model][profile*3+lod]->indices.size()<=art->models[model][(profile-1)*3+lod]->indices.size());
	std::set<std::vector<size_t>> near_profiles;
	for(size_t profile=0;profile<4;++profile) {
		std::vector<size_t> near;
		for(const auto &model:art->models) {
			near.push_back(model[profile*3]->indices.size());
			for(size_t lod=0;lod<3;++lod) {
				const size_t budget=200*std::array<size_t,4>{100,75,50,33}[profile]/100/(1u<<lod);
				CHECK(model[profile*3+lod]->indices.size()/3<=std::max(budget,model[11]->indices.size()/3));
			}
		}
		near_profiles.insert(near);
	}
	CHECK(near_profiles.size()==4);
	for(size_t model=0;model<4;++model)for(size_t bank=0;bank<12;++bank) {
		const auto &plain=*art->models[model][bank],&snow=*art->models[10+model][bank];
		REQUIRE(plain.positions.size()==snow.positions.size());CHECK(plain.indices==snow.indices);
		for(size_t v=0;v<plain.positions.size();++v) {
			CHECK(plain.positions[v].x==snow.positions[v].x);CHECK(plain.positions[v].y==snow.positions[v].y);CHECK(plain.positions[v].z==snow.positions[v].z);
			CHECK(plain.normals[v].x==snow.normals[v].x);CHECK(plain.normals[v].y==snow.normals[v].y);CHECK(plain.normals[v].z==snow.normals[v].z);
			const bool crown=plain.normals[v].y>.5f && plain.positions[v].y>plain.bounds.max.y*.35f;
			CHECK((plain.colours[v]!=snow.colours[v])==crown);
		}
	}
}
TEST_CASE("W37-007 all original types counts and stages preserve real keys and grow only the last tree")
{
	const auto art=VegetationArt();
	for(uint8_t type=0;type<41;++type)for(uint8_t growth=0;growth<7;++growth)for(uint8_t count=1;count<=4;++count) {
		VegetationSource source;source.type=type;source.growth=growth;source.count=count;const auto input=VegetationInput(source);REQUIRE(input);
		const uint8_t climate=type<12?0:type<20?1:type<32?2:3;const auto trees=BuildVoxelVegetation(*input,climate,*art);REQUIRE(trees);CHECK(trees->Count()==count);REQUIRE(trees->slots.size()==56);
		const auto &variant=art->types[type];size_t found=0;
		for(size_t group=0;group<trees->slots.size();++group)for(const auto &instance:trees->slots[group]) {
			const auto ordinal=group%4;const uint8_t stage=ordinal+1==count?growth:3;CHECK(group==size_t(variant.family*8+(stage==6?4:0)+ordinal));
			CHECK(instance.object_id==RenderObjectKey{RenderObjectCategory::Tile,0,17});CHECK(instance.transform[7]==1);
			CHECK(std::hypot(instance.transform[0],instance.transform[2])==Approx(variant.scale*art->growth_scales[stage]));
			for(size_t c=0;c<3;++c)CHECK(instance.colour[c]==Approx(variant.tint[c]*art->growth_tints[stage][c]));++found;
		}
		CHECK(found==count);
	}
	VegetationSource invalid;invalid.type=41;auto input=VegetationInput(invalid);REQUIRE(input);CHECK_FALSE(BuildVoxelVegetation(*input,0,*art));
	invalid.type=0;input=VegetationInput(invalid);REQUIRE(input);CHECK_FALSE(BuildVoxelVegetation(*input,1,*art));
}
TEST_CASE("W37-007 actual selected geometry bounds and triangle picking work at four yaws for all LODs")
{
	const auto art=VegetationArt();
	for(uint8_t type:{0,2,22,27,32})for(uint8_t growth:{3,6})for(uint8_t lod=0;lod<12;++lod) {
		VegetationSource source;source.type=type;source.growth=growth;source.count=1;const auto input=VegetationInput(source);REQUIRE(input);
		const uint8_t climate=type<12?0:type<20?1:type<32?2:3;const auto trees=BuildVoxelVegetation(*input,climate,*art);REQUIRE(trees);
		const size_t group=art->types[type].family*8+(growth==6?4:0);REQUIRE(trees->slots[group].size()==1);const auto &instance=trees->slots[group][0];
		const auto bounds=VegetationBounds(*art,group,lod,instance);REQUIRE(bounds);CHECK(bounds->min.y==1);CHECK(bounds->max.y>1);
		const auto target=VegetationPoint(instance,{.02f,.125f,.02f});
		for(const auto direction:std::array<Vec3,4>{{{1,0,0},{0,0,1},{-1,0,0},{0,0,-1}}}) {
			const Ray3 ray{{target.x-direction.x*4,target.y,target.z-direction.z*4},direction};
			const auto hit=PickVoxelVegetation(*art,*trees,lod,ray);REQUIRE(hit);CHECK(hit->key==instance.object_id);CHECK(hit->ordinal==0);CHECK(hit->distance>0);
		}
		CHECK_FALSE(PickVoxelVegetation(*art,*trees,lod,{{100,100,100},{1,0,0}}));
	}
}
TEST_CASE("W37-007 forty opt-in native groups retain legacy four-slot rejection and real tile keys")
{
	const auto art=VegetationArt();VegetationSource source;source.type=40;source.growth=6;const auto input=VegetationInput(source);REQUIRE(input);
	const auto trees=BuildVoxelVegetation(*input,3,*art);REQUIRE(trees);REQUIRE(trees->slots[39].size()==1);
	Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},7);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({640,640,640,640}));Scene::ResourceRetirement retirement(*backend.Fence());
	const auto mesh=backend.Meshes()->Create(*art->models[9][0],false);REQUIRE(mesh);Scene::MaterialDescriptor desc;desc.roughness=1;const auto material=backend.Materials()->Create(desc);REQUIRE(material);
	Scene::InstanceBatchKey key;key.mesh=mesh.Value();key.material=material.Value();key.layer=Scene::RenderLayer::CutoutVegetation;
	Landscape::GpuChunkRecord legacy(backend,retirement,input->Owner());CHECK_FALSE(legacy.SetInstances(*root,1,key,trees->slots[39],4));
	Landscape::GpuChunkRecord current(backend,retirement,input->Owner(),40);REQUIRE(current.SetInstances(*root,1,key,trees->slots[39],39));CHECK(current.InstanceFor(input->Owner(),39));
	REQUIRE(current.Clear());REQUIRE(legacy.Clear());CHECK(backend.Instances()->LiveCount()==0);REQUIRE(backend.Materials()->Destroy(material.Value()));REQUIRE(backend.Meshes()->Destroy(mesh.Value()));
}
TEST_CASE("W37-007 bounded scene consumes authored forest models instead of generic candidate geometry")
{
	const auto art=VegetationArt();VegetationSource source;const auto input=VegetationInput(source);REQUIRE(input);
	Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},7);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({640,640,640,640}));
	Scene::MaterialDescriptor material;material.roughness=1;
	Landscape::VegetationPainter forest{[art](const auto &chunk,uint8_t climate){return BuildVoxelVegetation(chunk,climate,*art);},art->models,material};
	std::set<const Scene::MeshDescriptor *> unique;for(const auto &model:art->models)for(const auto &mesh:model)unique.insert(mesh.get());
	Landscape::LandscapeScene scene(backend,root,256,{},{},forest);CHECK(backend.Meshes()->LiveCount()==unique.size());CHECK(unique.size()<=42);
	const CameraDomain domain{{{0,0,0},{16,4,16}},1};auto state=InitialCameraState(domain);REQUIRE(state);state->distance=20;const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);
	const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(30);
	for(;;){REQUIRE(scene.Update(root,*camera));const auto s=scene.Statistics();if(s.render_batches && s.ready_batches==s.render_batches && !s.pending_jobs)break;REQUIRE(std::chrono::steady_clock::now()<until);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
	CHECK(scene.Statistics().tree_instances==4);const auto views=scene.View();REQUIRE(views.size()==1);REQUIRE(views[0].tree_batches.size()==56);
	for(size_t slot=0;slot<4;++slot){REQUIRE(views[0].tree_batches[slot]);const auto batch=backend.Instances()->Info(views[0].tree_batches[slot]);REQUIRE(batch);const auto mesh=backend.Meshes()->Info(batch.Value().key.mesh);REQUIRE(mesh);CHECK(mesh.Value().bounds.max.y==art->models[0][0]->bounds.max.y);}
	REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);CHECK(backend.Instances()->LiveCount()==0);
}
TEST_CASE("W37-007 camera distance switches real mesh LOD and keeps accepted source and tree keys")
{
	const auto art=VegetationArt();VegetationSource source;source.side=64;Snapshot::SnapshotBuilder builder;auto root=builder.BuildAfterTick(source,{},{},{},7);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({640,640,640,640}));Scene::MaterialDescriptor material;material.roughness=1;
	Landscape::VegetationPainter forest{[art](const auto &chunk,uint8_t climate){return BuildVoxelVegetation(chunk,climate,*art);},art->models,material};
	Landscape::LandscapeScene scene(backend,root,256,{},{},forest);const CameraDomain domain{{{0,0,0},{64,4,64}},1};
	for(uint8_t quality:{3,2,1,0,3})for(uint8_t lod=0;lod<3;++lod) {
		Snapshot::PresentationState presentation;presentation.voxel_detail=quality;
		if(const auto next=builder.BuildAfterTick(source,{},{},presentation,7))root=next;
		const uint8_t bank=(3-quality)*3+lod;
		auto state=InitialCameraState(domain);REQUIRE(state);state->target={8,1,8};state->distance=std::array{20.f,70.f,115.f}[lod];const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);
		const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(30);
		for(;;){const auto updated=scene.Update(root,*camera);INFO("quality="<<int(quality)<<" lod="<<int(lod)<<" update="<<(updated?"ok":updated.GetError().Message()));REQUIRE(updated);const auto s=scene.Statistics();if(s.render_batches && s.ready_batches==s.render_batches && !s.pending_jobs)break;REQUIRE(std::chrono::steady_clock::now()<until);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
		const auto views=scene.View();const auto at=std::find_if(views.begin(),views.end(),[](const auto &v){return v.batch.origin==Landscape::ChunkKey{0,0};});REQUIRE(at!=views.end());CHECK(at->tree_lod==bank);REQUIRE(at->tree_batches[0]);
		const auto batch=backend.Instances()->Info(at->tree_batches[0]);REQUIRE(batch);CHECK(batch.Value().key.lod==bank);const auto mesh=backend.Meshes()->Info(batch.Value().key.mesh);REQUIRE(mesh);CHECK(mesh.Value().bounds.max.y==art->models[0][bank]->bounds.max.y);CHECK(mesh.Value().indices==art->models[0][bank]->indices.size());
		REQUIRE(batch.Value().instances.size()==1);CHECK(batch.Value().instances[0].object_id==std::array<uint32_t,4>{1,0,17,0});
	}
	REQUIRE(scene.Clear());CHECK(backend.Instances()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);
}
