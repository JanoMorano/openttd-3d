/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../world3d/coordinate.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/landscape/tree_proxy.h"
#include "../world3d/landscape/gpu_chunk_record.h"
#include "../world3d/backend/null_backend.h"
#include "../landscape.h"
#include <filesystem>
#include <fstream>
#include <cstring>
#include <iostream>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
class TreeSource final : public Snapshot::WorldSource {
public:

	TreeSource(uint32_t w=1,uint32_t h=1):width(w),height(h) {
		for(uint32_t y=0;y<h;++y) for(uint32_t x=0;x<w;++x) { const RenderObjectKey k{RenderObjectCategory::Tile,y*w+x,7}; Snapshot::TerrainRecord t{k,x,y}; t.tile_class=Snapshot::TileClass::Clear; tiles.push_back(t); foundations.push_back({k,x,y}); trees.push_back({k,x,y}); }
	}
	void SetTree(size_t i,uint8_t count,uint8_t growth) { tiles[i].tile_class=count?Snapshot::TileClass::Trees:Snapshot::TileClass::Clear; trees[i].tree_count=count; trees[i].growth=growth; }
	uint32_t Width() const override {return width;} uint32_t Height() const override {return height;} uint64_t Revision() const override {return 1;}
	Snapshot::EntitySnapshot ReadEntities() const override {return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress key) const override {
		Snapshot::ChunkSnapshot out; const auto b=BuildChunkBounds(key,width,height);
		for(int64_t y=std::max(int64_t{0},b->apron.y0);y<std::min(int64_t(height),b->apron.y1);++y) for(int64_t x=std::max(int64_t{0},b->apron.x0);x<std::min(int64_t(width),b->apron.x1);++x) { const size_t i=y*width+x; out.terrain.push_back(tiles[i]); out.infrastructure.push_back(foundations[i]); out.devices.push_back({tiles[i].key,uint32_t(x),uint32_t(y)}); if(tiles[i].tile_class==Snapshot::TileClass::Trees)out.vegetation.push_back(trees[i]); }
		return out;
	}
	uint32_t width,height; std::vector<Snapshot::TerrainRecord> tiles; std::vector<Snapshot::InfrastructureRecord> foundations; std::vector<Snapshot::VegetationRecord> trees;
};
std::shared_ptr<const Snapshot::WorldSnapshot> Root(TreeSource &source) { Snapshot::SnapshotBuilder builder; return builder.BuildAfterTick(source,{},{},{},3); }
Scene::InstanceBatchKey Key() { Scene::InstanceBatchKey k; k.mesh=Backend::MeshHandle::FromValue(1); k.material=Backend::MaterialHandle::FromValue(1); return k; }
void Check(const LandscapeChunkInput &input,const TreeProxy &proxy) {
	std::map<RenderObjectKey,const Snapshot::VegetationRecord *> owners; for(const auto &v:input.Vegetation())if(v.x/16==input.Key().x && v.y/16==input.Key().y)owners.emplace(v.key,&v);
	size_t count=0; for(const auto &[key,v]:owners)count+=v->tree_count; CHECK(proxy.Count()==count);
	for(size_t slot=0;slot<4;++slot) {
		if(!proxy.slots[slot].empty())CHECK(Scene::BuildInstanceBatch(Key(),proxy.slots[slot]));
		std::set<RenderObjectKey> keys;
		for(const auto &i:proxy.slots[slot]) {
			REQUIRE(owners.contains(i.object_id)); CHECK(keys.insert(i.object_id).second); const auto &v=*owners.at(i.object_id); CHECK(slot<v.tree_count);
			const auto &m=i.transform; const float expected=v.growth<4?(v.growth+1)*.25f:1.f;
			CHECK(m[0]==expected); CHECK(m[5]==expected); CHECK(m[10]==expected); for(size_t zero:{1u,2u,4u,6u,8u,9u})CHECK(m[zero]==0);
			const float x=m[3]-v.x,z=m[11]-v.y,px=slot&1?.75f:.25f,pz=slot&2?.75f:.25f;
			CHECK(std::abs(x-px)<=1.f/16); CHECK(std::abs(z-pz)<=1.f/16); CHECK(x-.18f*expected>0); CHECK(x+.18f*expected<1); CHECK(z-.18f*expected>0); CHECK(z+.18f*expected<1);
			const auto &t=*std::find_if(input.Terrain().begin(),input.Terrain().end(),[&](const auto &t){return t.key==v.key;}); const float native=t.base_height*.25f+::GetPartialPixelZ(std::lround(x*16),std::lround(z*16),static_cast<Slope>(t.slope))/32.f; CHECK(std::abs(m[7]-native)<=1.f/32+1e-5f);
			if(v.growth<4)CHECK(i.colour==std::array<float,4>{1,1,1,1}); else if(v.growth==6)CHECK(i.colour[0]==i.colour[1]); else CHECK(i.colour[0]>i.colour[1]);
		}
	}
}
}
TEST_CASE("W09-026 every tree count and growth has stable real-key slots and terrain roots")
{
	for(uint8_t count=0;count<=4;++count)for(uint8_t growth=0;growth<=6;++growth)for(uint8_t slope:{0,1,5,23,27,29,30}) {
		TreeSource source; source.SetTree(0,count,growth); source.tiles[0].slope=slope; source.tiles[0].base_height=3; const auto root=Root(source); const auto input=AssembleLandscapeChunk(root,{0,0}); REQUIRE(input); const auto a=BuildTreeProxy(*input),b=BuildTreeProxy(*input); REQUIRE(a); REQUIRE(b); Check(*input,*a);
		for(size_t s=0;s<4;++s) { CHECK(a->slots[s].size()==b->slots[s].size()); if(!a->slots[s].empty()) { const auto aa=Scene::BuildInstanceBatch(Key(),a->slots[s]),bb=Scene::BuildInstanceBatch(Key(),b->slots[s]); REQUIRE(aa); REQUIRE(bb); CHECK(std::ranges::equal(std::as_bytes(std::span(aa->instances)),std::as_bytes(std::span(bb->instances)))); } }
	}
	TreeSource small,large; small.SetTree(0,1,3); large.SetTree(0,4,3); const auto a=BuildTreeProxy(*AssembleLandscapeChunk(Root(small),{0,0})),b=BuildTreeProxy(*AssembleLandscapeChunk(Root(large),{0,0})); REQUIRE(a); REQUIRE(b); CHECK(a->slots[0][0].transform==b->slots[0][0].transform);
	const auto mesh=TreeProxyMesh(); CHECK(Scene::ValidateMeshDescriptor(mesh)); CHECK(mesh.bounds.min.y==0); CHECK(mesh.bounds.max.y>1); CHECK(mesh.bounds.min.x<0); CHECK(mesh.bounds.max.x>0);
	CHECK(std::set(mesh.colours.begin(),mesh.colours.end()).size()==2);
}
TEST_CASE("W09-026 native VS1 tree counts and growth survive chunk ownership")
{
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"tests/data/world3d/maps/landscape-vs1-512.world3d.json"); REQUIRE(file); const auto data=nlohmann::json::parse(file); TreeSource source(512,512); size_t index=0,count=0,tiles=0;
	for(const auto &run:data["native_tile_runs"])for(size_t n=0;n<run[0].get<size_t>();++n) { REQUIRE(index<source.tiles.size()); const auto &r=run[1]; auto &t=source.tiles[index]; t.tile_class=Snapshot::TileClass(r[0].get<uint8_t>()); t.base_height=r[1].get<uint8_t>(); t.slope=r[2].get<uint8_t>(); t.coast=r[3].get<bool>(); if(t.tile_class==Snapshot::TileClass::Water)t.water=Snapshot::WaterClass::Sea; auto &f=source.foundations[index]; f.road_bits=r[4].get<uint8_t>(); f.road_type=f.road_bits?0:63; f.surface_base_height=r[7].get<uint8_t>(); f.surface_slope=r[8].get<uint8_t>(); f.has_foundation=f.surface_base_height!=t.base_height || f.surface_slope!=t.slope; auto &v=source.trees[index]; v.tree_count=r[5].get<uint8_t>(); v.growth=r[6].get<uint8_t>(); if(t.tile_class==Snapshot::TileClass::Trees) {++tiles; count+=v.tree_count;} ++index; }
	REQUIRE(index==262144); REQUIRE(tiles==34); REQUIRE(count==91); const auto root=Root(source); size_t actual=0;
	for(const auto &[key,domains]:*root->chunks) { const auto input=AssembleLandscapeChunk(root,key); REQUIRE(input); const auto proxy=BuildTreeProxy(*input); REQUIRE(proxy); Check(*input,*proxy); actual+=proxy->Count(); }
	CHECK(actual==count); std::cout<<"W09-026 native_tree_tiles="<<tiles<<" instances="<<actual<<"\n";
}
TEST_CASE("W09-026 invalid tree state rejects without partial proxy")
{
	for(int kind=0;kind<3;++kind) { TreeSource source; source.SetTree(0,kind==0?5:1,kind==1?7:3); if(kind==2)source.tiles[0].slope=255; const auto input=AssembleLandscapeChunk(Root(source),{0,0}); REQUIRE(input); CHECK_FALSE(BuildTreeProxy(*input)); }
}
TEST_CASE("W09-026 four GPU ordinal scopes retain full Tile keys and unrelated surfaces")
{
	TreeSource source; source.SetTree(0,4,3); const auto root=Root(source); const auto input=AssembleLandscapeChunk(root,{0,0}); REQUIRE(input); const auto proxy=BuildTreeProxy(*input); REQUIRE(proxy);
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); Scene::ResourceRetirement retirement(*backend.Fence()); GpuChunkRecord record(backend,retirement,input->Owner()); const auto descriptor=TreeProxyMesh(); const auto mesh=backend.Meshes()->Create(descriptor,false); const auto material=backend.Materials()->Create(TreeProxyMaterial()); REQUIRE(mesh); REQUIRE(material); Scene::InstanceBatchKey key; key.mesh=mesh.Value(); key.material=material.Value();
	REQUIRE(record.SetSurface(ChunkSurface::Terrain,*root,1,std::make_shared<const Scene::MeshDescriptor>(descriptor),TreeProxyMaterial())); const auto terrain=record.Surface(ChunkSurface::Terrain)->mesh;
	std::array<Backend::InstanceHandle,4> handles;
	for(size_t s=0;s<4;++s) { REQUIRE(record.SetInstances(*root,1,key,proxy->slots[s],s)); handles[s]=record.InstanceFor(source.trees[0].key,s); REQUIRE(handles[s]); const auto info=backend.Instances()->Info(handles[s]); REQUIRE(info); REQUIRE(info.Value().instances.size()==1); CHECK(info.Value().instances[0].object_id==std::array<uint32_t,4>{1,0,7,0}); }
	std::set<uint64_t> unique; for(auto h:handles)unique.insert(h.Value()); CHECK(unique.size()==4); CHECK(backend.Instances()->LiveCount()==4); CHECK_FALSE(record.SetInstances(*root,2,key,proxy->slots[0],4));
	auto changed=proxy->slots[1]; changed[0].colour={.2f,.3f,.4f,1}; REQUIRE(record.SetInstances(*root,2,key,changed,1)); REQUIRE(record.SetInstances(*root,1,key,proxy->slots[0]));
	for(size_t s=0;s<4;++s) { CHECK(record.InstanceFor(source.trees[0].key,s)==handles[s]); const auto info=backend.Instances()->Info(handles[s]); REQUIRE(info); CHECK(info.Value().instances[0].colour==(s==1?changed[0].colour:proxy->slots[s][0].colour)); }
	CHECK(record.Surface(ChunkSurface::Terrain)->mesh==terrain); REQUIRE(record.Clear()); CHECK(backend.Instances()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); REQUIRE(backend.Materials()->Destroy(material.Value())); REQUIRE(backend.Meshes()->Destroy(mesh.Value())); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); REQUIRE(backend.Shutdown());
}
