/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/terrain_skirts.h"
#include "../world3d/landscape/terrain_normals.h"
#include "../world3d/landscape/terrain_uv.h"
#include "../landscape.h"
#include <bit>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
constexpr std::array<uint8_t,19> Slopes{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30};
constexpr std::array<Foundation,13> Foundations{Foundation::None,Foundation::Leveled,Foundation::InclinedX,Foundation::InclinedY,Foundation::HalfTileW,Foundation::HalfTileS,Foundation::HalfTileE,Foundation::HalfTileN,Foundation::RailW,Foundation::RailS,Foundation::RailE,Foundation::RailN,Foundation::SteepBoth};
Snapshot::TerrainRecord TopologyTile(uint32_t x,uint32_t y,uint8_t base,uint8_t slope)
{
	Snapshot::TerrainRecord t; t.key={RenderObjectCategory::Tile,y*32+x,0x123456789abcdef0ULL}; t.x=x; t.y=y; t.base_height=base; t.slope=slope; t.tile_class=Snapshot::TileClass::Clear; return t;
}
bool Audit(const TerrainMesh &mesh,bool walls)
{
	if (mesh.indices.size()%3 || mesh.faces.size()!=mesh.indices.size()/3) return false; double projected=0;
	for (const auto &v:mesh.vertices) if (!IsFinite(v.position) || !UnpackTerrainNormal(v.normal) || !std::isfinite(v.uv[0]) || !std::isfinite(v.uv[1])) return false;
	for (size_t i=0;i<mesh.indices.size();i+=3) {
		for (size_t j=0;j<3;++j) if (mesh.indices[i+j]>=mesh.vertices.size()) return false;
		const auto a=mesh.vertices[mesh.indices[i]].position,b=mesh.vertices[mesh.indices[i+1]].position,c=mesh.vertices[mesh.indices[i+2]].position;
		const double nx=(b.y-a.y)*(c.z-a.z)-(b.z-a.z)*(c.y-a.y),ny=(b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z),nz=(b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x);
		if (!std::isfinite(nx+ny+nz) || std::hypot(nx,ny,nz)==0 || ny<0 || (walls && ny!=0) || mesh.faces[i/3].wall!=(ny==0)) return false;
		const auto &face=mesh.faces[i/3]; if (!face.owner.IsValid() || face.owner.category!=RenderObjectCategory::Tile) return false;
		if (ny==0) { if (a.x==b.x && a.x==c.x && ((a.x==face.x && nx>=0) || (a.x==face.x+1 && nx<=0))) return false; if (a.z==b.z && a.z==c.z && ((a.z==face.y && nz>=0) || (a.z==face.y+1 && nz<=0))) return false; }
		projected+=ny*.5;
	}
	return walls || std::abs(projected-1)<1e-6;
}
uint64_t Hash(const TerrainMesh &mesh)
{
	uint64_t value=1469598103934665603ULL; const auto word=[&](uint64_t v) { for (size_t b=0;b<8;++b) { value^=(v>>(8*b))&255; value*=1099511628211ULL; } };
	for (const auto &v:mesh.vertices) for (auto bits:std::bit_cast<std::array<uint32_t,8>>(v)) word(bits);
	for (auto i:mesh.indices) word(i); for (const auto &f:mesh.faces) { word(uint8_t(f.owner.category)); word(f.owner.authoritative_id); word(f.owner.generation); word(f.x); word(f.y); word(f.wall); } return value;
}
std::vector<Snapshot::TerrainRecord> Apron(const Snapshot::TerrainRecord &a,const Snapshot::TerrainRecord &b,ChunkKey key)
{
	std::map<std::pair<uint32_t,uint32_t>,Snapshot::TerrainRecord> tiles; constexpr int dx[]{0,1,0,-1,0},dy[]{0,0,1,0,-1}; const auto bounds=BuildChunkBounds(key,32,32);
	for (const auto &t:{a,b}) for (size_t i=0;i<5;++i) { const int x=int(t.x)+dx[i],y=int(t.y)+dy[i]; if (x<0 || y<0 || x>=32 || y>=32 || !bounds->apron.Contains(x,y)) continue; auto tile=TopologyTile(x,y,0,0); tile.tile_class=Snapshot::TileClass::Void; tiles.emplace(std::pair{uint32_t(x),uint32_t(y)},tile); }
	for (const auto &t:{a,b}) if (bounds->apron.Contains(t.x,t.y)) tiles[{t.x,t.y}]=t;
	std::vector<Snapshot::TerrainRecord> out; for (auto &[p,t]:tiles) out.push_back(t); return out;
}
size_t WallHits(const TerrainMesh &mesh,bool vertical,float boundary,double along,double height)
{
	size_t hits=0;
	for (size_t i=0;i<mesh.indices.size();i+=3) {
		std::array<Vec3,3> p; bool on=true; for (size_t j=0;j<3;++j) { p[j]=mesh.vertices[mesh.indices[i+j]].position; on&=(vertical?p[j].x:p[j].z)==boundary; } if (!on) continue;
		const auto coord=[&](Vec3 v)->double { return vertical?v.z:v.x; }; const double a=coord(p[0]),b=coord(p[1]),c=coord(p[2]);
		const double area=(p[1].y-p[0].y)*(c-a)-(b-a)*(p[2].y-p[0].y); if (area==0) continue;
		const double u=((height-p[0].y)*(c-a)-(along-a)*(p[2].y-p[0].y))/area,v=((p[1].y-p[0].y)*(along-a)-(b-a)*(height-p[0].y))/area;
		if (u>1e-8 && v>1e-8 && u+v<1-1e-8) ++hits;
	} return hits;
}
double NativeEdge(const Snapshot::InfrastructureRecord &foundation,uint8_t edge,int t)
{
	const int x=edge==0?16:edge==2?0:t,y=edge==1?16:edge==3?0:t;
	return foundation.surface_base_height*.25+GetPartialPixelZ(x,y,Slope(foundation.surface_slope))/32.0;
}
bool Pair(uint8_t sa,uint8_t sb,uint8_t ba,uint8_t bb,uint8_t edge,Foundation fa=Foundation::None,Foundation fb=Foundation::None)
{
	const bool vertical=edge%2==0; auto a=TopologyTile(edge==2?16:15,edge==3?16:15,ba,sa),b=a;
	if (edge==0) ++b.x; if (edge==1) ++b.y; if (edge==2) --b.x; if (edge==3) --b.y; b=TopologyTile(b.x,b.y,bb,sb);
	const auto foundation=[](const Snapshot::TerrainRecord &t,Foundation kind) { Snapshot::InfrastructureRecord f; f.key=t.key; f.x=t.x; f.y=t.y; f.has_foundation=kind!=Foundation::None; Slope slope=Slope(t.slope); const auto delta=ApplyFoundationToSlope(kind,slope); f.surface_base_height=t.base_height+delta; f.surface_slope=slope; return f; };
	const auto aa=foundation(a,fa),bf=foundation(b,fb); const std::array infra{aa,bf}; std::array<TerrainMesh,2> walls; std::array<std::array<double,4>,2> heights{};
	for (size_t side=0;side<2;++side) {
		const auto tile=side?b:a; const ChunkKey key{tile.x/16,tile.y/16}; auto input=Apron(a,b,key);
		std::vector<Snapshot::InfrastructureRecord> foundations; const auto bounds=BuildChunkBounds(key,32,32); for (auto f:infra) if (bounds->apron.Contains(f.x,f.y)) foundations.push_back(f);
		const auto top=BuildTerrain(input,key,32,32,foundations),skirt=BuildTerrainSkirts(input,key,32,32,foundations); if (!top || !skirt || !Audit(*top,false) || !Audit(*skirt,true)) return false;
		const auto normal=TerrainNormals(*top); if (!normal) return false; const auto uv=TerrainUV(*normal); if (!uv || uv->faces!=top->faces) return false;
		std::reverse(input.begin(),input.end()); std::reverse(foundations.begin(),foundations.end()); const auto again=BuildTerrain(input,key,32,32,foundations),again_skirt=BuildTerrainSkirts(input,key,32,32,foundations); if (!again || !again_skirt || Hash(*top)!=Hash(*again) || Hash(*skirt)!=Hash(*again_skirt)) return false;
		walls[side]=*skirt;
		const auto profile=TerrainEdge(tile,side?&bf:&aa,side?(edge+2)&3:edge); if (!profile) return false;
		const uint8_t own_edge=side?(edge+2)&3:edge; size_t sample=0;
		for (int t:{3,7,11,15}) { const auto p=(*profile)[0],q=(*profile)[1]; const double fraction=(own_edge==0 || own_edge==3)?t/16.0:1-t/16.0; const double y=p.y+fraction*(q.y-p.y); heights[side][sample++]=y; if (std::abs(y-NativeEdge(side?bf:aa,own_edge,t))>1.0/32+1e-7) return false; }
	}
	const double boundary=vertical?std::max(a.x,b.x):std::max(a.y,b.y),start=vertical?a.y:a.x;
	size_t sample=0; for (int t:{3,7,11,15}) {
		const double ay=heights[0][sample],by=heights[1][sample++],low=std::min(ay,by),high=std::max(ay,by);
		for (double y:{low-.03125,high+.03125}) if (WallHits(walls[0],vertical,boundary,start+t/16.0,y)+WallHits(walls[1],vertical,boundary,start+t/16.0,y)) return false;
		if (high-low>1.0/16) { const double y=low+(high-low)*.371; if (WallHits(walls[0],vertical,boundary,start+t/16.0,y)+WallHits(walls[1],vertical,boundary,start+t/16.0,y)!=1) return false; }
	} return true;
}
}
TEST_CASE("W09-018 exhaustive slopes and directed chunk edges preserve topology with independent negative controls")
{
	const std::array tile{TopologyTile(0,0,4,0)}; const auto mesh=BuildTerrain(tile,{0,0},1,1); REQUIRE(mesh); REQUIRE(Audit(*mesh,false)); auto bad=*mesh; bad.indices[0]=999; CHECK_FALSE(Audit(bad,false)); bad=*mesh; bad.vertices[0].position.y=NAN; CHECK_FALSE(Audit(bad,false)); bad=*mesh; std::swap(bad.indices[0],bad.indices[1]); CHECK_FALSE(Audit(bad,false)); bad=*mesh; bad.indices[1]=bad.indices[0]; CHECK_FALSE(Audit(bad,false));
	for (auto sa:Slopes) for (auto sb:Slopes) for (int delta=-2;delta<=2;++delta) for (uint8_t edge=0;edge<4;++edge) { CAPTURE(sa,sb,delta,edge); REQUIRE(Pair(sa,sb,4,uint8_t(4+delta),edge)); }
	for (uint8_t base:{0,255}) for (auto slope:Slopes) { const std::array source{TopologyTile(0,0,base,slope)}; const auto top=BuildTerrain(source,{0,0},1,1),skirts=BuildTerrainSkirts(source,{0,0},1,1); REQUIRE(top); REQUIRE(skirts); CHECK(Audit(*top,false)); CHECK(Audit(*skirts,true)); }
}
TEST_CASE("W09-018 seeded one hundred thousand slope foundation neighbor pairs have no exposed crack or nondeterminism")
{
	uint32_t seed=0x190018; const auto next=[&] { seed=seed*1664525u+1013904223u; return seed; }; size_t checked=0;
	for (size_t i=0;i<100000;++i) {
		const auto sa=Slopes[(next()>>16)%19],sb=Slopes[(next()>>16)%19]; auto fa=Foundations[(next()>>16)%Foundations.size()],fb=Foundations[(next()>>16)%Foundations.size()];
		if (!(sa&16) && fa==Foundation::SteepBoth) fa=Foundation::None; if (!(sb&16) && fb==Foundation::SteepBoth) fb=Foundation::None;
		const auto legal=[](uint8_t slope,Foundation f) { if (f==Foundation::InclinedX || f==Foundation::InclinedY) return slope==1 || slope==2 || slope==4 || slope==8 || (slope&16); return true; }; if (!legal(sa,fa)) fa=Foundation::None; if (!legal(sb,fb)) fb=Foundation::None;
		const uint8_t ba=(next()>>16)%251,bb=std::clamp(int(ba)+int((next()>>16)%5)-2,0,253),edge=(next()>>16)%4; CAPTURE(i,sa,sb,ba,bb,edge,uint8_t(fa),uint8_t(fb)); REQUIRE(Pair(sa,sb,ba,bb,edge,fa,fb)); ++checked;
	} CHECK(checked==100000);
}
TEST_CASE("W09-018 every applicable native foundation and clipped last map corner preserves outward walls")
{
	for (auto slope:Slopes) for (auto foundation:Foundations) {
		const bool unique=slope==1 || slope==2 || slope==4 || slope==8 || (slope&16);
		if ((!unique && (foundation==Foundation::InclinedX || foundation==Foundation::InclinedY)) || (!(slope&16) && foundation==Foundation::SteepBoth)) continue;
		for (uint8_t edge=0;edge<4;++edge) { CAPTURE(slope,uint8_t(foundation),edge); REQUIRE(Pair(slope,0,4,4,edge,foundation)); }
	}
	for (auto slope:Slopes) for (uint8_t base:{0,255}) {
		std::array source{TopologyTile(16,16,base,slope),TopologyTile(15,16,0,0),TopologyTile(16,15,0,0)}; source[1].tile_class=source[2].tile_class=Snapshot::TileClass::Void;
		const auto top=BuildTerrain(source,{1,1},17,17),skirts=BuildTerrainSkirts(source,{1,1},17,17); REQUIRE(top); REQUIRE(skirts); CHECK(Audit(*top,false)); CHECK(Audit(*skirts,true));
	}
}
