/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/grass_terrain_parts.h"
#include "../world3d/landscape/terrain_mesher.h"
#include <bit>
#include <limits>
#include <set>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
using World3D::Frontend::BuildGrassTerrainParts;
namespace {
constexpr std::array<float,4> GrassUV{.125f,.25f,.375f,.75f};
class GrassSource final : public Snapshot::WorldSource {
public:
	GrassSource() {
		for(uint32_t x=0;x<8;++x) {
			Snapshot::TerrainRecord tile{{RenderObjectCategory::Tile,x,7},x,0};tile.base_height=4;tile.tile_class=Snapshot::TileClass::Clear;tile.ground=Snapshot::GroundClass::Grass;tile.density=3;data.terrain.push_back(tile);
			data.infrastructure.push_back({tile.key,x,0});
		}
	}
	uint32_t Width() const override {return 16;} uint32_t Height() const override {return 16;} uint64_t Revision() const override {return 1;}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress) const override {return data;}
	Snapshot::EntitySnapshot ReadEntities() const override {return {};}
	Snapshot::ChunkSnapshot data;
};
LandscapeChunkInput Input(const GrassSource &source)
{
	Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},7);REQUIRE(root);
	const auto input=AssembleLandscapeChunk(root,{0,0});REQUIRE(input);return *input;
}
TerrainMesh Mesh(const GrassSource &source)
{
	auto mesh=BuildTerrain(source.data.terrain,{0,0},16,16,source.data.infrastructure);REQUIRE(mesh);
	for(auto &v:mesh->vertices){v.uv={v.position.x+.125f,v.position.z+.25f};v.tint={23,45,67,89};v.material=17;}
	return *mesh;
}
void Triangle(TerrainMesh &mesh,TerrainFace face,std::array<Vec3,3> points,Vec3 normal)
{
	const auto packed=PackTerrainNormal(normal);REQUIRE(packed);mesh.faces.push_back(face);
	for(const auto p:points){TerrainVertex v;v.position=p;v.normal=*packed;v.tint={11,22,33,44};v.uv={.5f,.75f};v.material=31;mesh.indices.push_back(uint32_t(mesh.vertices.size()));mesh.vertices.push_back(v);}
}
void Preserved(const TerrainMesh &original,const TerrainMesh &part,const std::vector<size_t> &faces,bool indexed)
{
	REQUIRE(part.faces.size()==faces.size());REQUIRE(part.indices.size()==faces.size()*3);
	std::set<uint32_t> used;
	for(size_t i=0;i<faces.size();++i) {
		CHECK(part.faces[i]==original.faces[faces[i]]);
		for(size_t c=0;c<3;++c) {
			REQUIRE(part.indices[3*i+c]<part.vertices.size());used.insert(part.indices[3*i+c]);
			const auto &old=original.vertices[original.indices[3*faces[i]+c]],&now=part.vertices[part.indices[3*i+c]];
			CHECK(std::bit_cast<std::array<uint32_t,3>>(now.position)==std::bit_cast<std::array<uint32_t,3>>(old.position));CHECK(now.normal==old.normal);CHECK(now.material==old.material);
			if(indexed) CHECK(now.tint==std::array<uint8_t,4>{255,255,255,255});
			else CHECK(std::bit_cast<std::array<uint32_t,8>>(now)==std::bit_cast<std::array<uint32_t,8>>(old));
		}
	}
	CHECK(used.size()==part.vertices.size());
}
}
TEST_CASE("W44-008 grass partition keeps other surfaces plain and preserves ordered geometry")
{
	GrassSource source;source.data.terrain[2].ground=Snapshot::GroundClass::Rough;source.data.terrain[3].snow=true;source.data.terrain[4].slope=1;
	source.data.infrastructure[5].has_foundation=true;source.data.infrastructure[5].surface_base_height=4;source.data.terrain[6].density=2;source.data.terrain[7].tile_class=Snapshot::TileClass::Road;
	const auto input=Input(source);auto mesh=Mesh(source);const auto key=source.data.terrain[0].key;
	Triangle(mesh,{key,0,0,true},{{{0,0,0},{0,1,0},{1,1,0}}},{0,0,-1});
	Triangle(mesh,{key,0,0,false},{{{0,0,0},{1,0,0},{0,0,1}}},{0,-1,0});
	Triangle(mesh,{source.data.terrain[1].key,0,0,false,SurfaceRole::Bridge},{{{0,2,0},{0,2,1},{1,2,0}}},{0,1,0});
	Triangle(mesh,{source.data.terrain[1].key,0,0,false,SurfaceRole::Tunnel},{{{0,3,0},{0,3,1},{1,3,0}}},{0,1,0});
	std::vector<RenderObjectKey> admitted;for(const auto &tile:source.data.terrain)admitted.push_back(tile.key);
	const auto result=BuildGrassTerrainParts(input,mesh,admitted,GrassUV);REQUIRE(result);
	Preserved(mesh,result->indexed,{0,1,2,3},true);std::vector<size_t> plain;for(size_t i=4;i<mesh.faces.size();++i)plain.push_back(i);Preserved(mesh,result->plain,plain,false);
	CHECK(result->indexed.vertices.size()==8);CHECK(result->plain.indices.size()+result->indexed.indices.size()==mesh.indices.size());
}
TEST_CASE("W44-008 grass partition splits adjacent tile UV seams and shares each quad")
{
	GrassSource source;const auto input=Input(source);const auto mesh=Mesh(source);const std::array admitted{source.data.terrain[0].key,source.data.terrain[1].key};
	const auto result=BuildGrassTerrainParts(input,mesh,admitted,GrassUV);REQUIRE(result);REQUIRE(result->indexed.faces.size()==4);CHECK(result->indexed.vertices.size()==8);
	std::set<std::pair<float,float>> seam;
	for(size_t face=0;face<4;++face)for(size_t c=0;c<3;++c) {
		const auto &v=result->indexed.vertices[result->indexed.indices[face*3+c]];const float x=v.position.x-float(face/2);
		CHECK(v.uv[0]==Approx(x==0?.125f:.375f));CHECK(v.uv[1]==Approx(v.position.z==0?.25f:.75f));
		if(v.position.x==1)seam.emplace(v.uv[0],v.uv[1]);
	}
	CHECK(seam==std::set<std::pair<float,float>>{{.125f,.25f},{.125f,.75f},{.375f,.25f},{.375f,.75f}});
	CHECK(result->plain.vertices.size()<result->plain.indices.size());
}
TEST_CASE("W44-008 grass partition requires explicit admission and preserves plain attributes")
{
	GrassSource source;const auto input=Input(source);const auto mesh=Mesh(source);
	const auto result=BuildGrassTerrainParts(input,mesh,{},GrassUV);REQUIRE(result);CHECK(result->indexed.indices.empty());CHECK(result->indexed.vertices.empty());CHECK(result->indexed.faces.empty());
	std::vector<size_t> faces;for(size_t i=0;i<mesh.faces.size();++i)faces.push_back(i);Preserved(mesh,result->plain,faces,false);
	const auto empty=BuildGrassTerrainParts(input,{}, {},GrassUV);REQUIRE(empty);CHECK(empty->plain.vertices.empty());CHECK(empty->indexed.vertices.empty());
}
TEST_CASE("W44-008 grass partition rejects malformed topology ownership and UV bounds")
{
	GrassSource source;const auto input=Input(source);auto mesh=Mesh(source);std::vector<RenderObjectKey> admitted{source.data.terrain[0].key};auto uv=GrassUV;
	SECTION("nontriangular indices"){mesh.indices.pop_back();}
	SECTION("out of range index"){mesh.indices[0]=uint32_t(mesh.vertices.size());}
	SECTION("missing face"){mesh.faces.pop_back();}
	SECTION("foreign owner generation"){++mesh.faces[0].owner.generation;}
	SECTION("owner and coordinates disagree"){mesh.faces[0].x=1;}
	SECTION("missing terrain owner"){mesh.faces[0].x=10;mesh.faces[0].owner.authoritative_id=10;}
	SECTION("nonfinite UV"){uv[0]=std::numeric_limits<float>::quiet_NaN();}
	SECTION("inverted U"){uv[2]=uv[0]-.01f;}
	SECTION("zero V extent"){uv[3]=uv[1];}
	SECTION("negative U"){uv[0]=-.01f;}
	SECTION("V beyond atlas"){uv[3]=1.01f;}
	SECTION("nonfinite position"){mesh.vertices[mesh.indices[0]].position.x=std::numeric_limits<float>::infinity();}
	SECTION("bad normal"){mesh.vertices[mesh.indices[0]].normal=0;}
	SECTION("top outside owning tile"){mesh.vertices[mesh.indices[0]].position.x=1.25f;}
	SECTION("top at wrong native height"){for(auto &v:mesh.vertices)v.position.y+=.25f;}
	SECTION("degenerate top"){mesh.indices[1]=mesh.indices[0];}
	SECTION("top normal disagrees"){mesh.vertices[mesh.indices[0]].normal=*PackTerrainNormal({1,0,0});}
	CHECK_FALSE(BuildGrassTerrainParts(input,mesh,admitted,uv));
}
