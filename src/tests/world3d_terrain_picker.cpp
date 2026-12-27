/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/terrain_picker.h"
#include "../world3d/landscape/terrain_skirts.h"
#include "../landscape.h"
#include "../slope_func.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
namespace {
Snapshot::TerrainRecord PickSource(uint32_t x=0,uint32_t y=0,uint8_t base=0,uint8_t slope=0) {Snapshot::TerrainRecord t;t.key={RenderObjectCategory::Tile,y*32+x,0x123456789abcdef0ULL};t.x=x;t.y=y;t.base_height=base;t.slope=slope;t.tile_class=Snapshot::TileClass::Clear;return t;}
constexpr auto WorldRoute=Backend::PointerRoute{Backend::PointerConsumer::World};
void Close(Vec3 value,Vec3 expected) {CHECK(value.x==Approx(expected.x).margin(1e-5));CHECK(value.y==Approx(expected.y).margin(1e-5));CHECK(value.z==Approx(expected.z).margin(1e-5));}
}
TEST_CASE("W10-002 literal terrain rays retain owner and reject backfaces range and GUI")
{
	const std::array source{PickSource()};const auto mesh=Landscape::BuildTerrain(source,{0,0},1,1);REQUIRE(mesh);auto owned=std::make_shared<const Landscape::TerrainMesh>(*mesh);auto picker=TerrainPicker::Build(owned);REQUIRE(picker);
	const auto hit=picker->Cast({{.25f,10,.75f},{0,-1,0}},WorldRoute);REQUIRE(hit);CHECK(hit->distance==10);Close(hit->point,{.25f,0,.75f});Close(hit->normal,{0,1,0});CHECK(hit->key==source[0].key);CHECK(hit->tile==PickTile{0,0});
	CHECK_FALSE(picker->Cast({{.25f,-1,.75f},{0,1,0}},WorldRoute));CHECK_FALSE(picker->Cast({{.25f,4097,.75f},{0,-1,0}},WorldRoute));REQUIRE(picker->Cast({{.25f,4096,.75f},{0,-1,0}},WorldRoute));
	for(const Ray3 ray:{Ray3{{.5f,1,.5f},{}},Ray3{{NAN,1,.5f},{0,-1,0}},Ray3{{.5f,1,.5f},{0,-2,0}},Ray3{{2,1,.5f},{0,-1,0}}})CHECK_FALSE(picker->Cast(ray,WorldRoute));
	CHECK_FALSE(picker->Cast({{.25f,10,.75f},{0,-1,0}},{Backend::PointerConsumer::Window,5}));
	CameraState state;state.target={.5f,0,.5f};state.pitch=85;state.distance=4;const auto matrices=BuildCameraMatrices(state,{{{0,0,0},{1,0,1}},1});REQUIRE(matrices);const auto ray=ScreenPointToRay(*matrices,101,101,50,50);REQUIRE(ray);const auto screen=picker->Cast(*ray,WorldRoute);REQUIRE(screen);Close(screen->point,{.5f,0,.5f});CHECK(screen->key==source[0].key);
	std::weak_ptr<const Landscape::TerrainMesh> weak=owned;owned.reset();CHECK_FALSE(weak.expired());picker.reset();CHECK(weak.expired());
}
TEST_CASE("W10-002 every slope and native foundation intersects exact prepared facets")
{
	constexpr std::array<uint8_t,19> slopes{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30};
	constexpr std::array<Foundation,13> foundations{Foundation::None,Foundation::Leveled,Foundation::InclinedX,Foundation::InclinedY,Foundation::HalfTileW,Foundation::HalfTileS,Foundation::HalfTileE,Foundation::HalfTileN,Foundation::RailW,Foundation::RailS,Foundation::RailE,Foundation::RailN,Foundation::SteepBoth};
	size_t checked=0;
	for(uint8_t base:{0,255})for(uint8_t slope:slopes)for(Foundation kind:foundations) {
		if(((kind==Foundation::InclinedX || kind==Foundation::InclinedY) && !HasSlopeHighestCorner(Slope(slope))) || (kind==Foundation::SteepBoth && !(slope&16)))continue;
		auto tile=PickSource(0,0,base,slope);Snapshot::InfrastructureRecord f;f.key=tile.key;f.x=0;f.y=0;f.has_foundation=kind!=Foundation::None;Slope transformed=Slope(slope);const auto delta=ApplyFoundationToSlope(kind,transformed);if(unsigned(base)+delta>UINT8_MAX)continue;f.surface_base_height=base+delta;f.surface_slope=transformed;
		const auto mesh=Landscape::BuildTerrain(std::array{tile},{0,0},1,1,std::array{f});REQUIRE(mesh);const auto picker=TerrainPicker::Build(std::make_shared<const Landscape::TerrainMesh>(*mesh));REQUIRE(picker);
		for(size_t face=0;face<mesh->faces.size();++face) {
			const auto a=mesh->vertices[mesh->indices[face*3]].position,b=mesh->vertices[mesh->indices[face*3+1]].position,c=mesh->vertices[mesh->indices[face*3+2]].position;
			const double nx=(double(b.y)-a.y)*(c.z-a.z)-(double(b.z)-a.z)*(c.y-a.y),ny=(double(b.z)-a.z)*(c.x-a.x)-(double(b.x)-a.x)*(c.z-a.z),nz=(double(b.x)-a.x)*(c.y-a.y)-(double(b.y)-a.y)*(c.x-a.x),length=std::hypot(nx,ny,nz);
			const Vec3 normal{float(nx/length),float(ny/length),float(nz/length)},point{(a.x+b.x+c.x)/3,(a.y+b.y+c.y)/3,(a.z+b.z+c.z)/3};
			const Ray3 ray{{point.x+normal.x*.01f,point.y+normal.y*.01f,point.z+normal.z*.01f},{-normal.x,-normal.y,-normal.z}};
			const auto hit=picker->Cast(ray,WorldRoute);REQUIRE(hit);Close(hit->point,point);Close(hit->normal,normal);CHECK(hit->key==tile.key);CHECK(hit->distance==Approx(.01).margin(1e-5));++checked;
		}
	}
	CHECK(checked>1000);
}
TEST_CASE("W10-002 exact shared edge skirt and malformed meshes have stable behavior")
{
	const std::array tiles{PickSource(0,0,1),PickSource(1,0,1)};const auto top=Landscape::BuildTerrain(tiles,{0,0},2,1);REQUIRE(top);const auto picker=TerrainPicker::Build(std::make_shared<const Landscape::TerrainMesh>(*top));REQUIRE(picker);const auto edge=picker->Cast({{1,5,.5f},{0,-1,0}},WorldRoute);REQUIRE(edge);CHECK(edge->key==tiles[0].key);CHECK(edge->distance==Approx(4.75));
	const auto skirts=Landscape::BuildTerrainSkirts(std::array{tiles[0]},{0,0},1,1);REQUIRE(skirts);const auto walls=TerrainPicker::Build(std::make_shared<const Landscape::TerrainMesh>(*skirts));REQUIRE(walls);const auto wall=walls->Cast({{2,.125f,.5f},{-1,0,0}},WorldRoute);REQUIRE(wall);Close(wall->point,{1,.125f,.5f});Close(wall->normal,{1,0,0});CHECK(wall->key==tiles[0].key);
	CHECK_FALSE(TerrainPicker::Build({}));auto bad=*top;bad.indices[0]=999;CHECK_FALSE(TerrainPicker::Build(std::make_shared<const Landscape::TerrainMesh>(bad)));bad=*top;bad.vertices[0].position.y=NAN;CHECK_FALSE(TerrainPicker::Build(std::make_shared<const Landscape::TerrainMesh>(bad)));bad=*top;bad.faces.pop_back();CHECK_FALSE(TerrainPicker::Build(std::make_shared<const Landscape::TerrainMesh>(bad)));
	bad=*top;bad.indices[1]=bad.indices[0];CHECK_FALSE(TerrainPicker::Build(std::make_shared<const Landscape::TerrainMesh>(bad)));
	const std::array invalid_bounds{Bounds3{{2,0,0},{1,1,1}}};CHECK_FALSE(PickBvh::Build(invalid_bounds));
	const auto empty=TerrainPicker::Build(std::make_shared<const Landscape::TerrainMesh>());REQUIRE(empty);CHECK_FALSE(empty->Cast({{0,1,0},{0,-1,0}},WorldRoute));
	std::vector<Bounds3> boxes;for(int i=0;i<1000;++i)boxes.push_back({{float(i),0,0},{float(i)+.5f,1,1}});const auto index=PickBvh::Build(boxes);REQUIRE(index);CHECK(index->NodeCount()<=2000);const auto candidates=index->Query({{345.25f,3,.5f},{0,-1,0}});REQUIRE(candidates.size()==1);CHECK(candidates[0]==345);
}
