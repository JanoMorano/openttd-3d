/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/terrain_skirts.h"
#include "../landscape.h"
#include <set>
#include <bit>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
Snapshot::TerrainRecord SkirtTile(uint32_t x,uint32_t y,uint8_t height=4,uint8_t slope=0) { Snapshot::TerrainRecord tile; tile.x=x; tile.y=y; tile.base_height=height; tile.slope=slope; tile.tile_class=Snapshot::TileClass::Clear; tile.ground=Snapshot::GroundClass::Grass; return tile; }
using Point=std::array<float,3>;
void ClosedWithDatumCap(const TerrainMesh &tops,const TerrainMesh &skirts,std::span<const Snapshot::TerrainRecord> tiles)
{
	std::map<std::pair<Point,Point>,std::pair<int,int>> edges; std::set<std::array<Point,3>> faces;
	const auto triangle=[&](Point a,Point b,Point c) {
		const double nx=(b[1]-a[1])*(c[2]-a[2])-(b[2]-a[2])*(c[1]-a[1]),ny=(b[2]-a[2])*(c[0]-a[0])-(b[0]-a[0])*(c[2]-a[2]),nz=(b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]); CHECK(std::hypot(nx,ny,nz)>0);
		std::array<Point,3> face{a,b,c}; std::sort(face.begin(),face.end()); CHECK(faces.insert(face).second);
		for (const auto edge:{std::pair{a,b},std::pair{b,c},std::pair{c,a}}) { const bool reverse=edge.second<edge.first; auto &count=edges[reverse?std::pair{edge.second,edge.first}:edge]; ++count.first; count.second+=reverse?-1:1; }
	};
	for (const auto *mesh:{&tops,&skirts}) for (size_t i=0;i<mesh->indices.size();i+=3) { std::array<Point,3> p; for (size_t j=0;j<3;++j) { REQUIRE(mesh->indices[i+j]<mesh->vertices.size()); const auto v=mesh->vertices[mesh->indices[i+j]].position; p[j]={v.x,v.y,v.z}; } triangle(p[0],p[1],p[2]); }
	for (const auto &tile:tiles) if (tile.tile_class!=Snapshot::TileClass::Void) { const float x=tile.x,z=tile.y; triangle({x,0,z},{x+1,0,z},{x+1,0,z+1}); triangle({x,0,z},{x+1,0,z+1},{x,0,z+1}); }
	for (const auto &[edge,count]:edges) { CHECK(count.first==2); CHECK(count.second==0); }
}
size_t FacesAtX(const TerrainMesh &mesh,float x)
{
	size_t count=0; for (size_t i=0;i<mesh.indices.size();i+=3) if (mesh.vertices[mesh.indices[i]].position.x==x && mesh.vertices[mesh.indices[i+1]].position.x==x && mesh.vertices[mesh.indices[i+2]].position.x==x) ++count; return count;
}
}
TEST_CASE("W09-010 exposed island skirts close top boundaries without internal equal-level walls")
{
	for (uint32_t side:{1,2}) { std::vector<Snapshot::TerrainRecord> tiles; for (uint32_t y=0;y<side;++y) for (uint32_t x=0;x<side;++x) tiles.push_back(SkirtTile(x,y)); const auto top=BuildTerrain(tiles,{0,0},side,side),skirts=BuildTerrainSkirts(tiles,{0,0},side,side); REQUIRE(top); REQUIRE(skirts); CHECK(skirts->indices.size()==side*24); ClosedWithDatumCap(*top,*skirts,tiles); if (side==2) CHECK(FacesAtX(*skirts,1)==0); }
	std::vector<Snapshot::TerrainRecord> island; for (uint32_t y=0;y<3;++y) for (uint32_t x=0;x<3;++x) { auto tile=SkirtTile(x,y); if (x!=1 || y!=1) tile.tile_class=Snapshot::TileClass::Void; island.push_back(tile); } const auto top=BuildTerrain(island,{0,0},3,3),skirts=BuildTerrainSkirts(island,{0,0},3,3); REQUIRE(top); REQUIRE(skirts); CHECK(skirts->indices.size()==24); ClosedWithDatumCap(*top,*skirts,island);
}
TEST_CASE("W09-010 foundation edges and crossing profiles emit only their exposed outward region")
{
	std::array tiles{SkirtTile(0,0,0,1),SkirtTile(1,0,0,8)}; std::array<Snapshot::InfrastructureRecord,2> infra{}; for (uint32_t x=0;x<2;++x) { infra[x].x=x; infra[x].has_foundation=true; infra[x].surface_base_height=1; } const auto equal=BuildTerrainSkirts(tiles,{0,0},2,1,infra); REQUIRE(equal); CHECK(FacesAtX(*equal,1)==0);
	infra[1].surface_base_height=0; const auto lower=BuildTerrainSkirts(tiles,{0,0},2,1,infra); REQUIRE(lower); CHECK(FacesAtX(*lower,1)==2);
	for (size_t i=0;i<lower->indices.size();i+=3) { const auto a=lower->vertices[lower->indices[i]].position,b=lower->vertices[lower->indices[i+1]].position,c=lower->vertices[lower->indices[i+2]].position; const double nx=(b.y-a.y)*(c.z-a.z)-(b.z-a.z)*(c.y-a.y),nz=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x); CHECK(std::abs(nx)+std::abs(nz)>0); const auto normal=UnpackTerrainNormal(lower->vertices[lower->indices[i]].normal); REQUIRE(normal); if (a.x==1 && b.x==1 && c.x==1) CHECK(normal->x==1); }
	tiles={SkirtTile(0,0,0,1),SkirtTile(1,0,0,4)}; const auto crossing=BuildTerrainSkirts(tiles,{0,0},2,1); REQUIRE(crossing); CHECK(FacesAtX(*crossing,1)==2); size_t root=0;
	for (size_t i=0;i<crossing->indices.size();i+=3) { const auto a=crossing->vertices[crossing->indices[i]].position,b=crossing->vertices[crossing->indices[i+1]].position,c=crossing->vertices[crossing->indices[i+2]].position; if (a.x!=1 || b.x!=1 || c.x!=1) continue; for (const auto p:{a,b,c}) { CHECK(p.y>=0); CHECK(p.y<=.25f); if (p.z==.5f) { CHECK(p.y==.125f); ++root; } } const auto n=UnpackTerrainNormal(crossing->vertices[crossing->indices[i]].normal); REQUIRE(n); CHECK((n->x>0?std::max({a.z,b.z,c.z})<=.5f:std::min({a.z,b.z,c.z})>=.5f)); }
	CHECK(root==2);
}
TEST_CASE("W09-010 apron suppresses chunk seam walls and raw material tags preserve copied ground climate")
{
	std::vector<Snapshot::TerrainRecord> left,right; for (uint32_t x=0;x<32;++x) { if (x<=16) left.push_back(SkirtTile(x,0)); if (x>=15) right.push_back(SkirtTile(x,0)); } const auto a=BuildTerrainSkirts(left,{0,0},32,1),b=BuildTerrainSkirts(right,{1,0},32,1); REQUIRE(a); REQUIRE(b); CHECK(a->indices.size()==198); CHECK(b->indices.size()==198); CHECK(FacesAtX(*a,16)==0); CHECK(FacesAtX(*b,16)==0);
	std::set<std::array<uint32_t,3>> ae,be; for (const auto &v:a->vertices) if (v.position.x==16) ae.insert({std::bit_cast<uint32_t>(v.position.x),std::bit_cast<uint32_t>(v.position.y),std::bit_cast<uint32_t>(v.position.z)}); for (const auto &v:b->vertices) if (v.position.x==16) be.insert({std::bit_cast<uint32_t>(v.position.x),std::bit_cast<uint32_t>(v.position.y),std::bit_cast<uint32_t>(v.position.z)}); CHECK(ae==be);
	left.pop_back(); CHECK_FALSE(BuildTerrainSkirts(left,{0,0},32,1));
	std::array tile{SkirtTile(0,0)}; const auto grass=BuildTerrainSkirts(tile,{0,0},1,1,{},0); tile[0].ground=Snapshot::GroundClass::Desert; tile[0].snow=true; const auto changed=BuildTerrainSkirts(tile,{0,0},1,1,{},2); REQUIRE(grass); REQUIRE(changed); REQUIRE(grass->vertices.size()==changed->vertices.size()); CHECK(grass->indices==changed->indices); CHECK(grass->vertices[0].material!=changed->vertices[0].material); CHECK(changed->vertices[0].material==(0x80000000u|(2u<<16)|(1u<<24)|(255u<<8)|4u));
	for (size_t i=0;i<grass->vertices.size();++i) { CHECK(grass->vertices[i].position.x==changed->vertices[i].position.x); CHECK(grass->vertices[i].position.y==changed->vertices[i].position.y); CHECK(grass->vertices[i].position.z==changed->vertices[i].position.z); }
}
TEST_CASE("W09-010 every half foundation boundary follows its edge side and water hides submerged skirts")
{
	for (uint8_t slope:{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30}) for (uint8_t half=0;half<4;++half) {
		const auto tile=SkirtTile(0,0,4,slope); Snapshot::InfrastructureRecord f; f.has_foundation=true; f.surface_base_height=4; f.surface_slope=slope|32|(half<<6);
		for (uint8_t e=0;e<4;++e) { const auto edge=TerrainEdge(tile,&f,e); REQUIRE(edge); for (float t:{.125f,.375f,.625f,.875f}) { const auto a=(*edge)[0],b=(*edge)[1]; const float x=a.x+t*(b.x-a.x),z=a.z+t*(b.z-a.z),y=a.y+t*(b.y-a.y); CHECK(std::abs(y-(1+GetPartialPixelZ(int(x*16),int(z*16),Slope(f.surface_slope))/32.f))<=1.f/32+1e-7f); } }
	}
	std::array tiles{SkirtTile(0,0,8),SkirtTile(1,0,4)}; tiles[1].tile_class=Snapshot::TileClass::Water; const auto above=BuildTerrainSkirts(tiles,{0,0},2,1); REQUIRE(above); CHECK(FacesAtX(*above,1)==2); for (size_t i=0;i<above->indices.size();i+=3) { const auto a=above->vertices[above->indices[i]].position,b=above->vertices[above->indices[i+1]].position,c=above->vertices[above->indices[i+2]].position; if (a.x==1 && b.x==1 && c.x==1) for (auto p:{a,b,c}) { CHECK(p.y>=1); CHECK(p.y<=2); } }
	tiles[0].base_height=4; tiles[1].base_height=8; const auto submerged=BuildTerrainSkirts(tiles,{0,0},2,1); REQUIRE(submerged); CHECK(FacesAtX(*submerged,1)==0);
}
