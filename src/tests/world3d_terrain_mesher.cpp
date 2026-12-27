/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/terrain_mesher.h"
#include "../world3d/landscape/cpu_chunk_cache.h"
#include "../landscape.h"
#include <bit>
#include <set>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
Snapshot::TerrainRecord TerrainTile(uint32_t x,uint32_t y,uint8_t slope=0,uint8_t height=4)
{
	Snapshot::TerrainRecord tile; tile.x=x; tile.y=y; tile.slope=slope; tile.base_height=height; tile.tile_class=Snapshot::TileClass::Clear; return tile;
}
float MeshHeight(const TerrainMesh &mesh,float x,float z)
{
	for (size_t i=0;i<mesh.indices.size();i+=3) {
		const auto a=mesh.vertices[mesh.indices[i]].position,b=mesh.vertices[mesh.indices[i+1]].position,c=mesh.vertices[mesh.indices[i+2]].position;
		const double area=(b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z);
		const double u=((z-a.z)*(c.x-a.x)-(x-a.x)*(c.z-a.z))/area,v=((b.z-a.z)*(x-a.x)-(b.x-a.x)*(z-a.z))/area;
		if (u>=-1e-8 && v>=-1e-8 && u+v<=1+1e-8) return float(a.y+u*(b.y-a.y)+v*(c.y-a.y));
	}
	return NAN;
}
void CheckTileTopology(const TerrainMesh &mesh)
{
	REQUIRE(mesh.indices.size()==6); double area=0;
	for (size_t i=0;i<mesh.indices.size();i+=3) {
		const auto a=mesh.vertices[mesh.indices[i]].position,b=mesh.vertices[mesh.indices[i+1]].position,c=mesh.vertices[mesh.indices[i+2]].position;
		const Vec3 ab{b.x-a.x,b.y-a.y,b.z-a.z},ac{c.x-a.x,c.y-a.y,c.z-a.z}; const Vec3 normal{ab.y*ac.z-ab.z*ac.y,ab.z*ac.x-ab.x*ac.z,ab.x*ac.y-ab.y*ac.x}; REQUIRE(normal.y>0); area+=normal.y*.5;
		const double length=std::hypot(double(normal.x),double(normal.y),double(normal.z));
		for (size_t j=0;j<3;++j) { const auto n=UnpackTerrainNormal(mesh.vertices[mesh.indices[i+j]].normal); REQUIRE(n); CHECK(std::hypot(n->x-normal.x/length,n->y-normal.y/length,n->z-normal.z/length)<=.002); }
	}
	CHECK(area==1);
}
}
TEST_CASE("W09-007 source flat and single corner triangles preserve exact heights and native interior semantics")
{
	const std::array<uint8_t,5> slopes{0,1,2,4,8}; const std::array<std::array<float,4>,5> heights{{{1,1,1,1},{1.25f,1,1,1},{1,1.25f,1,1},{1,1,1.25f,1},{1,1,1,1.25f}}};
	const std::array<std::array<float,2>,4> offsets{{{1,0},{1,1},{0,1},{0,0}}};
	for (size_t s=0;s<slopes.size();++s) {
		const std::array tiles{TerrainTile(15,15,slopes[s])}; const auto mesh=BuildTerrain(tiles,{0,0},32,32); REQUIRE(mesh); CheckTileTopology(*mesh); CHECK(mesh->vertices.size()==(s==0?4:6));
		for (size_t c=0;c<4;++c) CHECK(MeshHeight(*mesh,15+offsets[c][0],15+offsets[c][1])==heights[s][c]);
		for (int y=0;y<=16;++y) for (int x=0;x<=16;++x) { const float actual=MeshHeight(*mesh,15+x/16.f,15+y/16.f); const float source=1+GetPartialPixelZ(x,y,Slope(slopes[s]))/32.f; CHECK(std::isfinite(actual)); CHECK(std::abs(actual-source)<=1.f/32+1e-7f); }
	}
}
TEST_CASE("W09-007 chunk indexing shares coplanar attributes excludes apron and preserves bitwise shared edges")
{
	std::vector tiles{TerrainTile(0,0),TerrainTile(1,0),TerrainTile(0,1),TerrainTile(1,1),TerrainTile(16,0)}; const auto mesh=BuildTerrain(tiles,{0,0},32,32); REQUIRE(mesh); CHECK(mesh->vertices.size()==9); CHECK(mesh->indices.size()==24);
	std::reverse(tiles.begin(),tiles.end()); const auto reversed=BuildTerrain(tiles,{0,0},32,32); REQUIRE(reversed); CHECK(mesh->indices==reversed->indices); REQUIRE(mesh->vertices.size()==reversed->vertices.size()); for (size_t i=0;i<mesh->vertices.size();++i) CHECK(std::bit_cast<std::array<uint32_t,8>>(mesh->vertices[i])==std::bit_cast<std::array<uint32_t,8>>(reversed->vertices[i]));
	std::array left{TerrainTile(15,7,1)},right{TerrainTile(16,7,8)}; const auto a=BuildTerrain(left,{0,0},32,32),b=BuildTerrain(right,{1,0},32,32); REQUIRE(a); REQUIRE(b);
	using Bits=std::array<uint32_t,3>; std::set<Bits> ea,eb;
	for (const auto &v:a->vertices) if (v.position.x==16) ea.insert({std::bit_cast<uint32_t>(v.position.x),std::bit_cast<uint32_t>(v.position.y),std::bit_cast<uint32_t>(v.position.z)});
	for (const auto &v:b->vertices) if (v.position.x==16) eb.insert({std::bit_cast<uint32_t>(v.position.x),std::bit_cast<uint32_t>(v.position.y),std::bit_cast<uint32_t>(v.position.z)});
	CHECK(ea.size()==2); CHECK(ea==eb);
	CHECK_FALSE(BuildTerrain(tiles,{2,0},32,32)); left[0].slope=16; CHECK_FALSE(BuildTerrain(left,{0,0},32,32));
}
TEST_CASE("W09-007 absent terrain completes and reuses a revision without fabricated water or void geometry")
{
	std::array tiles{TerrainTile(0,0),TerrainTile(1,0)}; tiles[0].tile_class=Snapshot::TileClass::Water; tiles[1].tile_class=Snapshot::TileClass::Void;
	const auto mesh=BuildTerrain(tiles,{0,0},16,16); REQUIRE(mesh); CHECK(mesh->vertices.empty()); CHECK(mesh->indices.empty());
	Snapshot::ChunkDomains input; input.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(tiles.begin(),tiles.end()); input.infrastructure=std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(); input.structures=std::make_shared<const std::vector<Snapshot::StructureRecord>>(); input.vegetation=std::make_shared<const std::vector<Snapshot::VegetationRecord>>(); input.devices=std::make_shared<const std::vector<Snapshot::DeviceRecord>>();
	CpuChunkCache cache(16,16); const auto *record=cache.Observe({0,0},input); REQUIRE(record); const auto old=record->revisions.terrain; REQUIRE(cache.BeginTerrainBuild({0,0})); REQUIRE(cache.CompleteTerrain({0,0},old,{})); CHECK_FALSE(cache.Find({0,0})->NeedsTerrainBuild()); CHECK_FALSE(cache.BeginTerrainBuild({0,0}));
	input.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(); REQUIRE(cache.Observe({0,0},input)); REQUIRE(cache.BeginTerrainBuild({0,0})); CHECK_FALSE(cache.CompleteTerrain({0,0},old,{})); CHECK(cache.Find({0,0})->NeedsTerrainBuild()); REQUIRE(cache.CompleteTerrain({0,0},cache.Find({0,0})->revisions.terrain,{})); CHECK(cache.BuildCount()==2);
	tiles[0].slope=1; tiles[0].coast=true; const auto coast=BuildTerrain(tiles,{0,0},16,16); REQUIRE(coast); CHECK(coast->indices.size()==6);
}
TEST_CASE("W09-008 all nineteen source slopes preserve native planes valleys highest corners and winding")
{
	const std::array<uint8_t,19> slopes{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30};
	const std::array<std::array<uint8_t,4>,19> heights{{{0,0,0,0},{1,0,0,0},{0,1,0,0},{1,1,0,0},{0,0,1,0},{1,0,1,0},{0,1,1,0},{1,1,1,0},{0,0,0,1},{1,0,0,1},{0,1,0,1},{1,1,0,1},{0,0,1,1},{1,0,1,1},{0,1,1,1},{1,2,1,0},{2,1,0,1},{1,0,1,2},{0,1,2,1}}};
	const std::array<std::array<float,2>,4> offsets{{{1,0},{1,1},{0,1},{0,0}}};
	for (uint8_t base:{0,255}) for (size_t s=0;s<slopes.size();++s) {
		const std::array tiles{TerrainTile(3,5,slopes[s],base)}; const auto mesh=BuildTerrain(tiles,{0,0},32,32); REQUIRE(mesh); CheckTileTopology(*mesh);
		for (size_t c=0;c<4;++c) CHECK(MeshHeight(*mesh,3+offsets[c][0],5+offsets[c][1])==(base+heights[s][c])*.25f);
		for (int y=0;y<=16;++y) for (int x=0;x<=16;++x) CHECK(std::abs(MeshHeight(*mesh,3+x/16.f,5+y/16.f)-(base*.25f+GetPartialPixelZ(x,y,Slope(slopes[s]))/32.f))<=1.f/32+1e-7f);
		if (slopes[s]==5 || slopes[s]==10) CHECK(MeshHeight(*mesh,3.5f,5.5f)==base*.25f);
	}
	for (const uint8_t invalid:{15,16,17,18,19,20,21,22,24,25,26,28,31,32,255}) { const std::array tile{TerrainTile(0,0,invalid)}; CHECK_FALSE(BuildTerrain(tile,{0,0},16,16)); }
	// Every geometrically compatible east/west edge, including different base heights.
	size_t pairs=0;
	for (size_t a=0;a<slopes.size();++a) for (size_t b=0;b<slopes.size();++b) for (int delta=-2;delta<=2;++delta) {
		if (int(heights[a][0])!=delta+heights[b][3] || int(heights[a][1])!=delta+heights[b][2]) continue;
		const std::array left{TerrainTile(15,7,slopes[a],4)},right{TerrainTile(16,7,slopes[b],uint8_t(4+delta))}; const auto l=BuildTerrain(left,{0,0},32,32),r=BuildTerrain(right,{1,0},32,32); REQUIRE(l); REQUIRE(r); ++pairs;
		for (float z:{7.f,7.25f,7.5f,7.75f,8.f}) CHECK(std::bit_cast<uint32_t>(MeshHeight(*l,16,z))==std::bit_cast<uint32_t>(MeshHeight(*r,16,z)));
	}
	CHECK(pairs>100);
}
TEST_CASE("W09-009 all half planes preserve native lower topology without overlapping tops or inverted split walls")
{
	const std::array<uint8_t,19> slopes{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30};
	for (const auto slope:slopes) for (uint8_t half=0;half<4;++half) {
		const uint8_t full=slope|32|(half<<6); const std::array tile{TerrainTile(7,9,slope)}; Snapshot::InfrastructureRecord foundation; foundation.x=7; foundation.y=9; foundation.has_foundation=true; foundation.surface_base_height=4; foundation.surface_slope=full; const std::array infra{foundation};
		const auto mesh=BuildTerrain(tile,{0,0},32,32,infra); REQUIRE(mesh); double area=0; std::set<std::array<std::array<float,3>,3>> faces;
		for (size_t i=0;i<mesh->indices.size();i+=3) {
			const auto a=mesh->vertices[mesh->indices[i]].position,b=mesh->vertices[mesh->indices[i+1]].position,c=mesh->vertices[mesh->indices[i+2]].position;
			const Vec3 ab{b.x-a.x,b.y-a.y,b.z-a.z},ac{c.x-a.x,c.y-a.y,c.z-a.z}; const Vec3 n{ab.y*ac.z-ab.z*ac.y,ab.z*ac.x-ab.x*ac.z,ab.x*ac.y-ab.y*ac.x}; CHECK(std::hypot(n.x,n.y,n.z)>0); CHECK(n.y>=0); area+=n.y*.5;
			std::array<std::array<float,3>,3> face{{{a.x,a.y,a.z},{b.x,b.y,b.z},{c.x,c.y,c.z}}}; std::sort(face.begin(),face.end()); CHECK(faces.insert(face).second);
			if (n.y==0) { const std::array<Vec3,4> lower{{{-1,0,1},{-1,0,-1},{1,0,-1},{1,0,1}}}; CHECK(n.x*lower[half].x+n.z*lower[half].z>0); for (auto p:{a,b,c}) { const float x=p.x-7,z=p.z-9; CHECK(((half==0 || half==2)?x==z:x+z==1)); } }
		}
		CHECK(area==1);
		for (int y=0;y<=16;++y) for (int x=0;x<=16;++x) {
			if ((half==0 || half==2)?x==y:x+y==16) continue; // Exact discontinuity tie belongs to a raster edge,not a height sample.
			CHECK(std::abs(MeshHeight(*mesh,7+x/16.f,9+y/16.f)-(1+GetPartialPixelZ(x,y,Slope(full))/32.f))<=1.f/32+1e-7f);
		}
		// Independent vertical-line probes: every nonzero gap is covered by exactly one wall.
		for (float t:{.125f,.375f,.625f,.875f}) {
			const std::array<std::array<float,2>,4> endpoints{{{0,0},{1,0},{1,1},{0,1}}}; const auto p=endpoints[half],q=endpoints[(half+2)&3]; const float x=p[0]+t*(q[0]-p[0]),z=p[1]+t*(q[1]-p[1]);
			const std::array raw{tile[0]}; const auto base=BuildTerrain(raw,{0,0},32,32); REQUIRE(base); const float low=MeshHeight(*base,7+x,9+z),high=1+(slope&16?.5f:.25f); if (high==low) continue; const float middle=(high+low)*.5f; size_t covers=0;
			for (size_t i=0;i<mesh->indices.size();i+=3) { const auto a=mesh->vertices[mesh->indices[i]].position,b=mesh->vertices[mesh->indices[i+1]].position,c=mesh->vertices[mesh->indices[i+2]].position; if ((b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z)!=0) continue; const bool use_x=std::abs(q[0]-p[0])>.5f; const auto coord=[&](Vec3 v){ return use_x?v.x-7:v.z-9; }; const float u=use_x?x:z; const float aa=coord(a),bb=coord(b),cc=coord(c); const double den=(b.y-a.y)*(cc-aa)-(bb-aa)*(c.y-a.y); if (den==0) continue; const double v=((middle-a.y)*(cc-aa)-(u-aa)*(c.y-a.y))/den,w=((b.y-a.y)*(u-aa)-(bb-aa)*(middle-a.y))/den; if (v>1e-7 && w>1e-7 && v+w<1-1e-7) ++covers; }
			CHECK(covers==1);
		}
	}
}
TEST_CASE("W09-009 native foundation transformations select exact authoritative surface rather than raw terrain")
{
	const std::array<uint8_t,8> slopes{1,2,4,8,23,27,29,30};
	for (const auto slope:slopes) {
		std::vector foundations{Foundation::Leveled,Foundation::InclinedX,Foundation::InclinedY,Foundation::HalfTileW,Foundation::HalfTileS,Foundation::HalfTileE,Foundation::HalfTileN,Foundation::RailW,Foundation::RailS,Foundation::RailE,Foundation::RailN}; if (slope&16) { foundations.push_back(Foundation::SteepLower); foundations.push_back(Foundation::SteepBoth); }
		for (auto kind:foundations) { Slope surface=Slope(slope); const uint8_t base=4+ApplyFoundationToSlope(kind,surface); const std::array tile{TerrainTile(7,9,slope)}; Snapshot::InfrastructureRecord f; f.x=7; f.y=9; f.has_foundation=true; f.surface_base_height=base; f.surface_slope=surface; const std::array infra{f}; const auto mesh=BuildTerrain(tile,{0,0},32,32,infra); REQUIRE(mesh);
			for (int y=1;y<16;y+=2) for (int x=2;x<16;x+=2) { CHECK(std::abs(MeshHeight(*mesh,7+x/16.f,9+y/16.f)-(base*.25f+GetPartialPixelZ(x,y,surface)/32.f))<=1.f/32+1e-7f); }
		}
	}
}
