/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/landscape/road_proxy.h"
#include "../world3d/landscape/water_proxy.h"
#include "../world3d/landscape/gpu_chunk_record.h"
#include "../world3d/backend/null_backend.h"
#include "../landscape.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <bit>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
class RoadSource final : public Snapshot::WorldSource {
public:
	RoadSource(uint32_t width=1,uint32_t height=1):width(width),height(height) {
		for(uint32_t y=0;y<height;++y) for(uint32_t x=0;x<width;++x) { const RenderObjectKey key{RenderObjectCategory::Tile,y*width+x,1}; Snapshot::TerrainRecord t{key,x,y}; t.tile_class=Snapshot::TileClass::Clear; t.ground=Snapshot::GroundClass::Grass; t.density=3; tiles.push_back(t); roads.push_back({key,x,y}); trees.push_back({key,x,y}); }
	}
	void SetRoad(uint32_t index,uint8_t bits) { tiles[index].tile_class=bits?Snapshot::TileClass::Road:Snapshot::TileClass::Clear; roads[index].road_bits=bits; roads[index].road_type=bits?0:63; }
	uint32_t Width() const override { return width; } uint32_t Height() const override { return height; } uint64_t Revision() const override { return 1; }
	Snapshot::EntitySnapshot ReadEntities() const override { return {}; }
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress key) const override {
		Snapshot::ChunkSnapshot out; const auto b=BuildChunkBounds(key,width,height);
		for(int64_t y=std::max(int64_t{0},b->apron.y0);y<std::min(int64_t(height),b->apron.y1);++y) for(int64_t x=std::max(int64_t{0},b->apron.x0);x<std::min(int64_t(width),b->apron.x1);++x) {
			const auto i=y*width+x; const auto &t=tiles[i]; out.terrain.push_back(t); auto f=roads[i]; if(!f.has_foundation) {f.surface_base_height=t.base_height;f.surface_slope=t.slope;} out.infrastructure.push_back(f); out.devices.push_back({t.key,t.x,t.y}); if(t.tile_class==Snapshot::TileClass::Trees) out.vegetation.push_back(trees[i]);
		}
		return out;
	}
	uint32_t width,height; std::vector<Snapshot::TerrainRecord> tiles; std::vector<Snapshot::InfrastructureRecord> roads; std::vector<Snapshot::VegetationRecord> trees;
};
bool Paved(uint8_t bits,float x,float z) {
	const bool cx=x>.19f && x<.81f,cz=z>.19f && z<.81f;
	return bits && ((cx&&cz) || ((bits&1)&&cx&&z<.19f) || ((bits&2)&&x>.81f&&cz) || ((bits&4)&&cx&&z>.81f) || ((bits&8)&&x<.19f&&cz));
}
bool Hit(Vec3 a,Vec3 b,Vec3 c,float x,float z) { const auto side=[&](Vec3 p,Vec3 q){return (q.x-p.x)*(z-p.z)-(q.z-p.z)*(x-p.x);};return side(a,b)<0 && side(b,c)<0 && side(c,a)<0; }
uint64_t CheckRoad(const LandscapeChunkInput &input,const RoadProxy &proxy) {
	const auto &mesh=proxy.mesh; REQUIRE(mesh.faces.size()*3==mesh.indices.size()); std::map<RenderObjectKey,const Snapshot::TerrainRecord *> owners;
	for(const auto &t:input.Roads()) if(t.x/16==input.Key().x && t.y/16==input.Key().y) owners.emplace(t.key,&t);
	std::map<RenderObjectKey,std::vector<std::array<Vec3,3>>> triangles;
	for(size_t i=0;i<mesh.faces.size();++i) {
		const auto &face=mesh.faces[i]; REQUIRE(owners.contains(face.owner)); const auto &tile=*owners.at(face.owner); CHECK(face.x==tile.x); CHECK(face.y==tile.y); CHECK_FALSE(face.wall);
		const auto &f=*std::find_if(input.Foundations().begin(),input.Foundations().end(),[&](const auto &f){return f.key==tile.key;}); const auto base=f.has_foundation?f.surface_base_height:tile.base_height,slope=f.has_foundation?f.surface_slope:tile.slope;
		std::array<Vec3,3> triangle;
		for(size_t j=0;j<3;++j) { REQUIRE(mesh.indices[i*3+j]<mesh.vertices.size()); const auto &v=mesh.vertices[mesh.indices[i*3+j]]; triangle[j]=v.position; const int px=std::lround((v.position.x-tile.x)*16),pz=std::lround((v.position.z-tile.y)*16); const float native=base*.25f+::GetPartialPixelZ(px,pz,static_cast<Slope>(slope))/32.f; CHECK(std::abs(v.position.y-RoadProxyLift-native)<=1.f/32+1e-5f); CHECK(v.uv[0]==v.position.x); CHECK(v.uv[1]==v.position.z); }
		CHECK((triangle[1].z-triangle[0].z)*(triangle[2].x-triangle[0].x)-(triangle[1].x-triangle[0].x)*(triangle[2].z-triangle[0].z)>0); triangles[face.owner].push_back(triangle);
	}
	uint64_t samples=0;
	for(const auto &[key,tile]:owners) {
		const auto &f=*std::find_if(input.Foundations().begin(),input.Foundations().end(),[&](const auto &f){return f.key==key;}); const auto &faces=triangles[key];
		for(uint32_t z=0;z<16;++z) for(uint32_t x=0;x<16;++x) { const float px=(x+.25f)/16,pz=(z+.625f)/16; size_t hits=0; for(const auto &t:faces) hits+=Hit(t[0],t[1],t[2],tile->x+px,tile->y+pz); CHECK(hits==size_t(Paved(f.road_bits,px,pz))); ++samples; }
		std::array<std::set<std::pair<float,float>>,4> ports;
		for(const auto &t:faces) for(auto p:t) { const float x=p.x-tile->x,z=p.z-tile->y; if(z==0) ports[0].insert({x,p.y}); if(x==1) ports[1].insert({z,p.y}); if(z==1) ports[2].insert({x,p.y}); if(x==0) ports[3].insert({z,p.y}); }
		for(uint8_t bit=0;bit<4;++bit) { CHECK(ports[bit].size()==size_t(f.road_bits&(1<<bit)?2:0)); if(!ports[bit].empty()) { CHECK(std::abs(ports[bit].begin()->first-.19f)<1.f/8192); CHECK(std::abs(ports[bit].rbegin()->first-.81f)<1.f/8192); } }
	}
	return samples;
}
}
TEST_CASE("W09-025 every road mask has exact paved footprint and accepted ports")
{
	for(uint8_t bits=0;bits<16;++bits) { RoadSource source; source.SetRoad(0,bits); Snapshot::SnapshotBuilder builder; const auto input=AssembleLandscapeChunk(builder.BuildAfterTick(source,{},{},{},3),{0,0}); REQUIRE(input); const auto proxy=BuildRoadProxy(*input); REQUIRE(proxy); CHECK(CheckRoad(*input,*proxy)==size_t(bits?256:0)); CHECK(proxy->unsupported.empty()); if(!bits) CHECK(proxy->mesh.indices.empty()); for(const auto &v:proxy->mesh.vertices) CHECK(v.position.y==1.f/512); }
}
TEST_CASE("W10-023 source depot has no fabricated normal road connection")
{
	RoadSource source;source.tiles[0].tile_class=Snapshot::TileClass::Road;
	Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},3);
	auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*root->chunks);
	Snapshot::StructureRecord depot{source.tiles[0].key,0,0};depot.kind=Snapshot::StructureClass::RoadDepot;depot.orientation=3;
	chunks->at({0,0}).structures=std::make_shared<const std::vector<Snapshot::StructureRecord>>(std::vector{depot});
	auto mixed=std::make_shared<Snapshot::WorldSnapshot>(*root);mixed->chunks=chunks;
	const auto input=AssembleLandscapeChunk(mixed,{0,0});REQUIRE(input);const auto proxy=BuildRoadProxy(*input);REQUIRE(proxy);
	CHECK(proxy->mesh.faces.empty());CHECK(proxy->mesh.indices.empty());CHECK(source.roads[0].road_bits==0);
	const auto malformed=AssembleLandscapeChunk(root,{0,0});REQUIRE(malformed);CHECK_FALSE(BuildRoadProxy(*malformed));
}
TEST_CASE("W09-025 native VS1 road atlas follows all real foundation surfaces")
{
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"tests/data/world3d/maps/landscape-vs1-512.world3d.json"); REQUIRE(file); const auto data=nlohmann::json::parse(file); RoadSource source(512,512); size_t index=0,roads=0;
	for(const auto &run:data["native_tile_runs"]) for(size_t i=0;i<run[0].get<size_t>();++i) {
		REQUIRE(index<source.tiles.size()); const auto &r=run[1]; auto &t=source.tiles[index]; t.tile_class=Snapshot::TileClass(r[0].get<uint8_t>()); t.base_height=r[1].get<uint8_t>(); t.slope=r[2].get<uint8_t>(); t.coast=r[3].get<bool>(); if(t.tile_class==Snapshot::TileClass::Water)t.water=Snapshot::WaterClass::Sea;
		auto &f=source.roads[index]; f.road_bits=r[4].get<uint8_t>(); if(f.road_bits)f.road_type=0; f.surface_base_height=r[7].get<uint8_t>(); f.surface_slope=r[8].get<uint8_t>(); f.has_foundation=f.surface_base_height!=t.base_height || f.surface_slope!=t.slope;
		source.trees[index].tree_count=r[5].get<uint8_t>(); source.trees[index].growth=r[6].get<uint8_t>(); roads+=t.tile_class==Snapshot::TileClass::Road; ++index;
	}
	REQUIRE(index==262144); REQUIRE(roads==115); Snapshot::SnapshotBuilder builder; const auto root=builder.BuildAfterTick(source,{},{},{},3); uint64_t samples=0;
	for(const auto &[key,domain]:*root->chunks) { const auto input=AssembleLandscapeChunk(root,key); REQUIRE(input); const auto proxy=BuildRoadProxy(*input); REQUIRE(proxy); samples+=CheckRoad(*input,*proxy); }
	CHECK(samples==roads*256); std::cout<<"W09-025 native_road_tiles="<<roads<<" paved_samples="<<samples<<"\n";
}
TEST_CASE("W09-025 chunk ports match bitwise and unsupported type stays amber with source identity")
{
	for(bool inclined:{false,true}) {
		RoadSource source(32); source.SetRoad(15,10); source.SetRoad(16,10);
		if(inclined) { source.tiles[15].slope=3; source.tiles[16].slope=3; source.tiles[16].base_height=1; for(size_t i=17;i<32;++i)source.tiles[i].base_height=2; }
		Snapshot::SnapshotBuilder builder; const auto root=builder.BuildAfterTick(source,{},{},{},3); std::array<std::set<std::array<uint32_t,5>>,2> ports;
		for(uint32_t x=0;x<2;++x) { const auto input=AssembleLandscapeChunk(root,{x,0}); REQUIRE(input); const auto proxy=BuildRoadProxy(*input); REQUIRE(proxy); CheckRoad(*input,*proxy); for(const auto &v:proxy->mesh.vertices)if(v.position.x==16)ports[x].insert({std::bit_cast<uint32_t>(v.position.x),std::bit_cast<uint32_t>(v.position.y),std::bit_cast<uint32_t>(v.position.z),std::bit_cast<uint32_t>(v.uv[0]),std::bit_cast<uint32_t>(v.uv[1])}); }
		CHECK(ports[0].size()==2); CHECK(ports[0]==ports[1]);
	}
	RoadSource unsupported; unsupported.SetRoad(0,10); unsupported.roads[0].road_type=60; Snapshot::SnapshotBuilder b; const auto input=AssembleLandscapeChunk(b.BuildAfterTick(unsupported,{},{},{},3),{0,0}); REQUIRE(input); const auto proxy=BuildRoadProxy(*input); REQUIRE(proxy); REQUIRE(proxy->unsupported.size()==1); CHECK(proxy->unsupported[0].owner==RenderObjectKey{RenderObjectCategory::Tile,0,1}); CHECK(proxy->unsupported[0].road_type==60); REQUIRE_FALSE(proxy->mesh.vertices.empty()); for(const auto &v:proxy->mesh.vertices) { CHECK(v.tint[0]>v.tint[1]); CHECK(v.tint[1]>v.tint[2]); CHECK(v.tint[1]>=v.tint[0]/2); CHECK(v.tint[3]==255); }
	for(int kind=0;kind<2;++kind) { RoadSource bad; bad.SetRoad(0,kind?10:16); if(kind)bad.tiles[0].slope=1; Snapshot::SnapshotBuilder cb; const auto invalid=AssembleLandscapeChunk(cb.BuildAfterTick(bad,{},{},{},3),{0,0}); REQUIRE(invalid); CHECK_FALSE(BuildRoadProxy(*invalid)); }
}
TEST_CASE("W09-025 actual road GPU updates leave terrain and water bindings unchanged")
{
	RoadSource source; source.SetRoad(0,10); Snapshot::SnapshotBuilder builder; const auto root=builder.BuildAfterTick(source,{},{},{},3); const auto input=AssembleLandscapeChunk(root,{0,0}); REQUIRE(input); const auto proxy=BuildRoadProxy(*input); REQUIRE(proxy); const auto descriptor=TerrainDescriptor(proxy->mesh); REQUIRE(descriptor); auto mesh=std::make_shared<const Scene::MeshDescriptor>(*descriptor);
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); Scene::ResourceRetirement retirement(*backend.Fence()); GpuChunkRecord record(backend,retirement,input->Owner()); const auto material=RoadProxyMaterial(); CHECK(material.mode==Scene::MaterialMode::Opaque);
	REQUIRE(record.SetSurface(ChunkSurface::Terrain,*root,1,mesh,material)); REQUIRE(record.SetSurface(ChunkSurface::Water,*root,1,mesh,WaterProxyMaterial())); const auto terrain=record.Surface(ChunkSurface::Terrain)->mesh,water=record.Surface(ChunkSurface::Water)->mesh;
	REQUIRE(record.SetSurface(ChunkSurface::Infrastructure,*root,1,mesh,material)); const auto first=record.Surface(ChunkSurface::Infrastructure); REQUIRE(first); const auto object=backend.Objects()->Info(first->object); REQUIRE(object); CHECK(object.Value().layer==Scene::RenderLayer::Infrastructure);
	REQUIRE(record.SetSurface(ChunkSurface::Infrastructure,*root,2,mesh,material)); CHECK(record.Surface(ChunkSurface::Terrain)->mesh==terrain); CHECK(record.Surface(ChunkSurface::Water)->mesh==water); REQUIRE(record.Clear()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); REQUIRE(backend.Shutdown());
}
