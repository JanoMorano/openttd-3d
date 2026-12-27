/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/terrain_uv.h"
#include "../world3d/landscape/terrain_mesher.h"
#include <bit>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
TEST_CASE("W09-013 world aligned UVs do not restart at chunk boundaries and source slope stretch is bounded")
{
	for (uint32_t x:{15,16,17,4095}) for (uint8_t slope:{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30}) {
		Snapshot::TerrainRecord tile; tile.x=x; tile.y=7; tile.base_height=4; tile.slope=slope; tile.tile_class=Snapshot::TileClass::Clear; const std::array tiles{tile}; const auto source=BuildTerrain(tiles,{x/16,0},4096,16); REQUIRE(source); const auto uv=TerrainUV(*source); REQUIRE(uv); CHECK(uv->indices==source->indices); REQUIRE(uv->vertices.size()==source->vertices.size());
		for (size_t i=0;i<uv->vertices.size();++i) { const auto &v=uv->vertices[i],&old=source->vertices[i]; CHECK(v.uv==std::array<float,2>{v.position.x,v.position.z}); CHECK(v.normal==old.normal); CHECK(v.tint==old.tint); CHECK(v.material==old.material); CHECK(v.position.x==old.position.x); CHECK(v.position.y==old.position.y); CHECK(v.position.z==old.position.z); }
		for (size_t i=0;i<uv->indices.size();i+=3) { const auto a=uv->vertices[uv->indices[i]],b=uv->vertices[uv->indices[i+1]],c=uv->vertices[uv->indices[i+2]]; for (const auto edge:{std::pair{a,b},std::pair{b,c},std::pair{c,a}}) { const auto p=edge.first.position,q=edge.second.position; const double horizontal=std::hypot(double(q.x)-p.x,double(q.z)-p.z),distance=std::hypot(double(q.x)-p.x,double(q.y)-p.y,double(q.z)-p.z); CHECK(distance/horizontal<=std::sqrt(1.125)+1e-10); } }
	}
	std::map<float,std::array<uint32_t,2>> left,right;
	for (uint32_t x:{15,16}) { Snapshot::TerrainRecord tile; tile.x=x; tile.y=7; tile.base_height=4; tile.tile_class=Snapshot::TileClass::Clear; const std::array tiles{tile}; const auto source=BuildTerrain(tiles,{x/16,0},32,16); REQUIRE(source); const auto uv=TerrainUV(*source); REQUIRE(uv); for (const auto &v:uv->vertices) if (v.position.x==16) { CHECK(v.uv==std::array<float,2>{16,v.position.z}); (x==15?left:right)[v.position.z]={std::bit_cast<uint32_t>(v.uv[0]),std::bit_cast<uint32_t>(v.uv[1])}; } }
	CHECK(left.size()==2); CHECK(left==right);
}
TEST_CASE("W09-013 wall coordinates select wall region retain material key and use physical diagonal repeat")
{
	TerrainMesh source; const std::array<Vec3,6> normals{{{1,0,0},{-1,0,0},{0,0,1},{0,0,-1},{-1,0,1},{-1,0,-1}}};
	for (auto n:normals) { TerrainVertex v; v.position={15,.75f,17}; v.material=0x12345; v.normal=*PackTerrainNormal(n); source.vertices.push_back(v); }
	const auto uv=TerrainUV(source); REQUIRE(uv); REQUIRE(uv->vertices.size()==6); for (size_t i=0;i<6;++i) { CHECK(uv->vertices[i].material==(TerrainWallRegion|0x12345)); CHECK(uv->vertices[i].uv[1]==3); CHECK(uv->vertices[i].normal==source.vertices[i].normal); }
	CHECK(uv->vertices[0].uv[0]==17); CHECK(uv->vertices[1].uv[0]==17); CHECK(uv->vertices[2].uv[0]==15); CHECK(uv->vertices[3].uv[0]==15); CHECK(uv->vertices[4].uv[0]==Approx(32/std::sqrt(2.0)).margin(2e-6)); CHECK(uv->vertices[5].uv[0]==Approx(-2/std::sqrt(2.0)).margin(2e-6));
	auto bad=source; bad.vertices[0].normal=0; CHECK_FALSE(TerrainUV(bad)); bad=source; bad.vertices[0].position.x=NAN; CHECK_FALSE(TerrainUV(bad));
}
