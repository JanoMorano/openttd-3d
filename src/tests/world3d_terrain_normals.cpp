/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/terrain_normals.h"
#include "../world3d/landscape/terrain_skirts.h"
#include <map>
#include <bit>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
Snapshot::TerrainRecord NormalTile(uint32_t x,uint8_t height=0,uint8_t slope=0) { Snapshot::TerrainRecord t; t.x=x; t.base_height=height; t.slope=slope; t.tile_class=Snapshot::TileClass::Clear; return t; }
std::map<std::array<float,3>,uint32_t> GroundNormals(const TerrainMesh &mesh)
{
	std::map<std::array<float,3>,uint32_t> result; for (const auto &v:mesh.vertices) { const auto n=UnpackTerrainNormal(v.normal); REQUIRE(n); if (n->y>0) { const auto [it,inserted]=result.emplace(std::array{v.position.x,v.position.y,v.position.z},v.normal); if (!inserted) CHECK(it->second==v.normal); } } return result;
}
}
TEST_CASE("W09-011 default faceted normals match literal planes and preserve non-normal vertex attributes")
{
	for (uint8_t slope:{0,3}) { const std::array tiles{NormalTile(0,4,slope)}; auto source=BuildTerrain(tiles,{0,0},16,1); REQUIRE(source); for (auto &v:source->vertices) { v.normal=0; v.uv={v.position.x,v.position.z}; v.material=42; v.tint={16,32,64,255}; } const auto out=TerrainNormals(*source); REQUIRE(out); CHECK(out->indices==source->indices); CHECK(out->vertices.size()==4); for (const auto &v:out->vertices) { const auto n=UnpackTerrainNormal(v.normal); REQUIRE(n); const double length=slope?std::sqrt(17.0):1; CHECK(n->x==Approx(slope?-1/length:0).margin(.002)); CHECK(n->y==Approx(slope?4/length:1).margin(.002)); CHECK(n->z==0); CHECK(v.material==42); CHECK(v.tint==std::array<uint8_t,4>{16,32,64,255}); CHECK(v.uv==std::array<float,2>{v.position.x,v.position.z}); } }
	const auto empty=TerrainNormals({}); REQUIRE(empty); CHECK(empty->vertices.empty()); CHECK(empty->indices.empty());
}
TEST_CASE("W09-011 smooth shared chunk edge lighting uses the same owned apron contributions independent of order")
{
	const std::array a{NormalTile(15,0,3)},b{NormalTile(16,1,0)}; const auto left=BuildTerrain(a,{0,0},32,1),right=BuildTerrain(b,{1,0},32,1); REQUIRE(left); REQUIRE(right);
	const auto l=TerrainNormals(*left,true,*right),r=TerrainNormals(*right,true,*left); REQUIRE(l); REQUIRE(r); const auto ln=GroundNormals(*l),rn=GroundNormals(*r); size_t shared=0;
	for (const auto &[p,bits]:ln) if (p[0]==16) { ++shared; REQUIRE(rn.contains(p)); CHECK(bits==rn.at(p)); const auto n=UnpackTerrainNormal(bits),other=UnpackTerrainNormal(rn.at(p)); REQUIRE(n); REQUIRE(other); const double x=p[2]==0?-.5:-.25,length=std::hypot(x,3.0); CHECK(n->x==Approx(x/length).margin(.002)); CHECK(n->y==Approx(3/length).margin(.002)); CHECK(n->x+2*n->y+3*n->z==other->x+2*other->y+3*other->z); }
	CHECK(shared==2);
	auto reversed=*right; for (size_t i=0;i<3;++i) std::swap(reversed.indices[i],reversed.indices[i+3]); const auto again=TerrainNormals(*left,true,reversed); REQUIRE(again); CHECK(GroundNormals(*again)==ln);
	const auto faceted=TerrainNormals(*left); REQUIRE(faceted); CHECK(GroundNormals(*faceted)!=ln);
}
TEST_CASE("W09-011 smooth terrain keeps perimeter and half split wall normals hard and rejects malformed topology")
{
	const std::array tiles{NormalTile(0,4,1)}; Snapshot::InfrastructureRecord f; f.has_foundation=true; f.surface_base_height=4; f.surface_slope=33; const std::array infra{f}; const auto half=BuildTerrain(tiles,{0,0},1,1,infra),skirts=BuildTerrainSkirts(tiles,{0,0},1,1,infra); REQUIRE(half); REQUIRE(skirts);
	const auto walls=TerrainNormals(*skirts,true,*half); REQUIRE(walls); for (const auto &v:walls->vertices) { const auto n=UnpackTerrainNormal(v.normal); REQUIRE(n); CHECK(n->y==0); CHECK(std::abs(n->x)+std::abs(n->z)==1); }
	const auto smooth=TerrainNormals(*half,true); REQUIRE(smooth); size_t diagonal=0; for (const auto &v:smooth->vertices) { const auto n=UnpackTerrainNormal(v.normal); REQUIRE(n); if (n->y==0) { ++diagonal; CHECK(n->x==Approx(-std::sqrt(.5)).margin(.002)); CHECK(n->z==Approx(std::sqrt(.5)).margin(.002)); } } CHECK(diagonal>0);
	auto bad=*half; bad.indices[0]=uint32_t(bad.vertices.size()); CHECK_FALSE(TerrainNormals(bad)); bad=*half; bad.vertices[bad.indices[1]].position=bad.vertices[bad.indices[0]].position; CHECK_FALSE(TerrainNormals(bad)); bad=*half; bad.vertices[0].position.x=NAN; CHECK_FALSE(TerrainNormals(bad)); bad=*half; bad.indices.pop_back(); CHECK_FALSE(TerrainNormals(bad)); bad=*half; for (size_t i=0;i<bad.indices.size();i+=3) std::swap(bad.indices[i],bad.indices[i+1]); CHECK_FALSE(TerrainNormals(bad));
}
