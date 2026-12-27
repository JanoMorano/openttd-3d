/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../world3d/coordinate.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/landscape/water_proxy.h"
#include "../world3d/landscape/gpu_chunk_record.h"
#include "../world3d/backend/null_backend.h"
#include <filesystem>
#include <fstream>
#include <bit>
#include <iostream>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
class WaterSource final : public Snapshot::WorldSource {
public:
	WaterSource(uint32_t width=1,uint32_t height=1):width(width),height(height) {
		for (uint32_t y=0;y<height;++y) for (uint32_t x=0;x<width;++x) { Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,y*width+x,1},x,y}; t.tile_class=Snapshot::TileClass::Water; t.water=Snapshot::WaterClass::Sea; tiles.push_back(t); infrastructure.push_back({t.key,x,y}); vegetation.push_back({t.key,x,y}); }
	}
	uint32_t Width() const override { return width; } uint32_t Height() const override { return height; } uint64_t Revision() const override { return 1; }
	Snapshot::EntitySnapshot ReadEntities() const override { return {}; }
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress key) const override {
		Snapshot::ChunkSnapshot out; const auto b=BuildChunkBounds(key,width,height);
		for (int64_t y=std::max(int64_t{0},b->apron.y0);y<std::min(int64_t(height),b->apron.y1);++y) for (int64_t x=std::max(int64_t{0},b->apron.x0);x<std::min(int64_t(width),b->apron.x1);++x) {
			const auto i=y*width+x; const auto &t=tiles[i]; out.terrain.push_back(t); auto f=infrastructure[i]; if(!f.has_foundation) { f.surface_base_height=t.base_height; f.surface_slope=t.slope; } out.infrastructure.push_back(f); out.devices.push_back({t.key,t.x,t.y});
			if (t.tile_class==Snapshot::TileClass::Trees) out.vegetation.push_back(vegetation[i]);
		}
		return out;
	}
	uint32_t width,height; std::vector<Snapshot::TerrainRecord> tiles; std::vector<Snapshot::InfrastructureRecord> infrastructure; std::vector<Snapshot::VegetationRecord> vegetation;
};
bool Wet(uint8_t slope,float x,float z) { switch(slope) { case 0:return true;case 1:return z>x;case 2:return x+z<1;case 4:return x>z;case 8:return x+z>1;default:return false; } }
bool Hit(Vec3 a,Vec3 b,Vec3 c,float x,float z) {
	const auto side=[&](Vec3 p,Vec3 q){return (q.x-p.x)*(z-p.z)-(q.z-p.z)*(x-p.x);}; return side(a,b)<0 && side(b,c)<0 && side(c,a)<0;
}
uint64_t CheckWater(const LandscapeChunkInput &input,const TerrainMesh &mesh) {
	REQUIRE(mesh.faces.size()*3==mesh.indices.size());
	std::map<RenderObjectKey,const Snapshot::TerrainRecord *> owners;
	for (const auto &tile:input.Water()) if(tile.x/16==input.Key().x && tile.y/16==input.Key().y) owners.emplace(tile.key,&tile);
	std::map<RenderObjectKey,std::vector<std::array<Vec3,3>>> triangles;
	for (size_t i=0;i<mesh.faces.size();++i) {
		const auto &face=mesh.faces[i]; CHECK(face.owner.category==RenderObjectCategory::Tile); CHECK_FALSE(face.wall);
		REQUIRE(owners.contains(face.owner)); CHECK(face.x==owners.at(face.owner)->x); CHECK(face.y==owners.at(face.owner)->y);
		std::array<Vec3,3> triangle;
		for(size_t v=0;v<3;++v) { REQUIRE(mesh.indices[i*3+v]<mesh.vertices.size()); const auto &vertex=mesh.vertices[mesh.indices[i*3+v]]; triangle[v]=vertex.position; CHECK(vertex.uv[0]==vertex.position.x); CHECK(vertex.uv[1]==vertex.position.z); }
		CHECK((triangle[1].z-triangle[0].z)*(triangle[2].x-triangle[0].x)-(triangle[1].x-triangle[0].x)*(triangle[2].z-triangle[0].z)>0);
		triangles[face.owner].push_back(triangle);
	}
	uint64_t samples=0;
	for (const auto &tile:input.Water()) {
		if (tile.x/16!=input.Key().x || tile.y/16!=input.Key().y) continue;
		const auto &faces=triangles[tile.key];
		for (const auto &triangle:faces) for (const auto p:triangle) { CHECK(p.y==tile.base_height*World3D::Coordinate::HEIGHT_SCALE); CHECK(p.x>=tile.x); CHECK(p.x<=tile.x+1); CHECK(p.z>=tile.y); CHECK(p.z<=tile.y+1); }
		for (uint32_t z=0;z<16;++z) for (uint32_t x=0;x<16;++x) {
			const float px=(x+.25f)/16,pz=(z+.625f)/16; size_t hits=0;
			for (const auto &t:faces) hits+=Hit(t[0],t[1],t[2],tile.x+px,tile.y+pz);
			CHECK(hits==size_t(Wet(tile.slope,px,pz))); ++samples;
		}
	}
	return samples;
}
}
TEST_CASE("W09-024 flat and all legal coast wet masks follow native waterline without invented coverage")
{
	for (uint8_t slope:{0,1,2,3,4,6,7,8,9,11,12,13,14,23,27,29,30}) for (uint8_t height:{0,255}) {
		WaterSource source; source.tiles[0].slope=slope; source.tiles[0].coast=slope!=0; source.tiles[0].base_height=height;
		Snapshot::SnapshotBuilder builder; const auto root=builder.BuildAfterTick(source,{},{},{},3); const auto input=AssembleLandscapeChunk(root,{0,0}); REQUIRE(input); const auto mesh=BuildWaterProxy(*input); REQUIRE(mesh); CHECK(CheckWater(*input,*mesh)==256);
	}
}
TEST_CASE("W10-023 mixed map water retains native flat and inclined river corner heights")
{
	for(const auto kind:{Snapshot::WaterClass::Canal,Snapshot::WaterClass::River})for(uint8_t slope:{0,3,6,9,12}) {
		WaterSource source;source.tiles[0].water=kind;source.tiles[0].slope=slope;source.tiles[0].base_height=8;
		Snapshot::SnapshotBuilder builder;const auto input=AssembleLandscapeChunk(builder.BuildAfterTick(source,{},{},{},3),{0,0});REQUIRE(input);
		const auto mesh=BuildWaterProxy(*input);if(kind==Snapshot::WaterClass::Canal && slope) {CHECK_FALSE(mesh);continue;}
		REQUIRE(mesh);REQUIRE(mesh->faces.size()==2);CHECK(mesh->indices.size()==6);
		const std::array<std::pair<unsigned,unsigned>,4> coordinates{{{1,0},{1,1},{0,1},{0,0}}};
		for(size_t corner=0;corner<4;++corner) {
			const auto [x,z]=coordinates[corner];const float height=2.f+((slope&(1u<<corner))?.25f:0.f)+(kind==Snapshot::WaterClass::River?1.f/512:0.f);
			CHECK(std::any_of(mesh->vertices.begin(),mesh->vertices.end(),[&](const auto &v){return v.position.x==x && v.position.z==z && v.position.y==height;}));
		}
		for(const auto &face:mesh->faces)CHECK(face.owner==source.tiles[0].key);
	}
}
TEST_CASE("W09-024 every native VS1 water tile has exact wet owner and elevation")
{
	const auto file=std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"tests/data/world3d/maps/landscape-vs1-512.world3d.json";
	std::ifstream stream(file); REQUIRE(stream); const auto data=nlohmann::json::parse(stream); WaterSource source(512,512); size_t index=0,water=0;
	for (const auto &run:data["native_tile_runs"]) for (size_t i=0;i<run[0].get<size_t>();++i) {
		REQUIRE(index<source.tiles.size()); const auto &record=run[1]; auto &t=source.tiles[index]; t.tile_class=Snapshot::TileClass(record[0].get<uint8_t>()); t.base_height=record[1].get<uint8_t>(); t.slope=record[2].get<uint8_t>(); t.coast=record[3].get<bool>(); water+=t.tile_class==Snapshot::TileClass::Water;
		auto &f=source.infrastructure[index]; f.road_bits=record[4].get<uint8_t>(); if(f.road_bits) f.road_type=0; f.surface_base_height=record[7].get<uint8_t>(); f.surface_slope=record[8].get<uint8_t>(); f.has_foundation=f.surface_base_height!=t.base_height || f.surface_slope!=t.slope;
		source.vegetation[index].tree_count=record[5].get<uint8_t>(); source.vegetation[index].growth=record[6].get<uint8_t>(); ++index;
	}
	REQUIRE(index==262144); REQUIRE(water>0); Snapshot::SnapshotBuilder builder; const auto root=builder.BuildAfterTick(source,{},{},{},3); REQUIRE(root); uint64_t samples=0;
	for (const auto &[key,domain]:*root->chunks) { const auto input=AssembleLandscapeChunk(root,key); REQUIRE(input); const auto mesh=BuildWaterProxy(*input); REQUIRE(mesh); samples+=CheckWater(*input,*mesh); }
	CHECK(samples==water*256); std::cout<<"W09-024 native_water_tiles="<<water<<" wet_samples="<<samples<<"\n";
}
TEST_CASE("W09-024 water chunk edges match in position and UV and invalid coast or water class rejects")
{
	WaterSource source(32); Snapshot::SnapshotBuilder builder; const auto root=builder.BuildAfterTick(source,{},{},{},3);
	std::array<std::set<std::array<uint32_t,5>>,2> edges;
	for (uint32_t x=0;x<2;++x) { const auto input=AssembleLandscapeChunk(root,{x,0}); REQUIRE(input); const auto mesh=BuildWaterProxy(*input); REQUIRE(mesh); CHECK(CheckWater(*input,*mesh)==16*256); for(const auto &v:mesh->vertices) if(v.position.x==16) edges[x].insert({std::bit_cast<uint32_t>(v.position.x),std::bit_cast<uint32_t>(v.position.y),std::bit_cast<uint32_t>(v.position.z),std::bit_cast<uint32_t>(v.uv[0]),std::bit_cast<uint32_t>(v.uv[1])}); }
	CHECK(edges[0].size()==2); CHECK(edges[0]==edges[1]);
	for (int kind=0;kind<5;++kind) { WaterSource bad; switch(kind) {case 0:bad.tiles[0].coast=true;break;case 1:bad.tiles[0].slope=1;break;case 2:bad.tiles[0].coast=true;bad.tiles[0].slope=5;break;case 3:bad.tiles[0].coast=true;bad.tiles[0].slope=10;break;case 4:bad.tiles[0].water=Snapshot::WaterClass::Unknown;break;} Snapshot::SnapshotBuilder b; const auto input=AssembleLandscapeChunk(b.BuildAfterTick(bad,{},{},{},3),{0,0}); REQUIRE(input); CHECK_FALSE(BuildWaterProxy(*input)); }
}
TEST_CASE("W09-024 independent typed GPU water slot uses transparent pass without replacing terrain or road")
{
	WaterSource source; Snapshot::SnapshotBuilder builder; const auto root=builder.BuildAfterTick(source,{},{},{},3); const auto input=AssembleLandscapeChunk(root,{0,0}); REQUIRE(input); const auto water=BuildWaterProxy(*input); REQUIRE(water); const auto descriptor=TerrainDescriptor(*water); REQUIRE(descriptor); auto mesh=std::make_shared<const Scene::MeshDescriptor>(*descriptor);
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); Scene::ResourceRetirement retirement(*backend.Fence()); GpuChunkRecord record(backend,retirement,input->Owner()); Scene::MaterialDescriptor opaque;
	REQUIRE(record.SetSurface(ChunkSurface::Terrain,*root,1,mesh,opaque)); REQUIRE(record.SetSurface(ChunkSurface::Infrastructure,*root,1,mesh,opaque)); const auto terrain=record.Surface(ChunkSurface::Terrain)->mesh,road=record.Surface(ChunkSurface::Infrastructure)->mesh;
	const auto material=WaterProxyMaterial(); CHECK(material.mode==Scene::MaterialMode::Transparent); REQUIRE(record.SetSurface(ChunkSurface::Water,*root,1,mesh,material)); const auto first=record.Surface(ChunkSurface::Water); REQUIRE(first); const auto object=backend.Objects()->Info(first->object); REQUIRE(object); CHECK(object.Value().layer==Scene::RenderLayer::Transparent);
	REQUIRE(record.SetSurface(ChunkSurface::Water,*root,1,mesh,material)); CHECK(record.Surface(ChunkSurface::Water)->mesh==first->mesh); REQUIRE(record.SetSurface(ChunkSurface::Water,*root,2,mesh,material)); CHECK(record.Surface(ChunkSurface::Water)->mesh!=first->mesh); CHECK(record.Surface(ChunkSurface::Terrain)->mesh==terrain); CHECK(record.Surface(ChunkSurface::Infrastructure)->mesh==road);
	REQUIRE(record.Clear()); CHECK(backend.Objects()->LiveCount()==0); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); REQUIRE(backend.Shutdown());
}
