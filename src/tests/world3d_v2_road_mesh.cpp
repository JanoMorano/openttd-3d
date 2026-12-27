/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/road_presenter.h"
#include "../world3d/snapshot/snapshot_builder.h"
#include "../world3d/picking/ray_geometry.h"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/snapshot/openttd_world_source.h"
#include "../road.h"
#include "../road_map.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../landscape.h"
#include <filesystem>
#include <fstream>
using namespace World3D;
using namespace World3D::Frontend;
namespace {
class RoadSource final : public Snapshot::WorldSource {
public:
	uint8_t bits=5,tram=1,road=63,slope=0,road_bits=255,tram_bits=255,disallowed=0; bool foundation=false,works=false;
	uint32_t Width() const override {return 1;} uint32_t Height() const override {return 1;} uint64_t Revision() const override {return 1;}
	Snapshot::EntitySnapshot ReadEntities() const override {return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress) const override {
		Snapshot::ChunkSnapshot out; Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,0,1},0,0};
		t.tile_class=Snapshot::TileClass::Road;t.base_height=4;t.slope=this->slope;
		Snapshot::InfrastructureRecord r{t.key,0,0};r.road_bits=this->bits;r.road_type=this->road;r.tram_type=this->tram;
		r.road_connections=this->road==63?0:this->road_bits==255?this->bits:this->road_bits;
		r.tram_connections=this->tram==63?0:this->tram_bits==255?this->bits:this->tram_bits;
		r.road_bits=r.road_connections|r.tram_connections;
		r.road_disallowed=this->disallowed;r.roadworks=this->works;
		r.surface_base_height=this->foundation?5:4;r.surface_slope=this->foundation?0:this->slope;r.has_foundation=this->foundation;
		out.terrain.push_back(t);out.infrastructure.push_back(r);out.devices.push_back({t.key,0,0});return out;
	}
};
auto MeshRoad(const RoadSource &source,const RoadAppearance &art) {
	Snapshot::SnapshotBuilder b;auto root=b.BuildAfterTick(source,{},{},{},1);
	const auto input=Landscape::AssembleLandscapeChunk(root,{0,0});REQUIRE(input);return BuildVoxelRoads(*input,art);
}
RoadAppearance BaselineArt();
TEST_CASE("W41-002 exposed road side winding faces out of the solid")
{
	RoadSource source;source.road=0;source.tram=63;source.bits=15;
	const auto mesh=MeshRoad(source,BaselineArt());REQUIRE(mesh);
	for(size_t f=0;f<mesh->mesh.faces.size();++f) {
		const auto &a=mesh->mesh.vertices[mesh->mesh.indices[f*3]];
		const auto &b=mesh->mesh.vertices[mesh->mesh.indices[f*3+1]];
		const auto &c=mesh->mesh.vertices[mesh->mesh.indices[f*3+2]];
		const auto normal=Landscape::UnpackTerrainNormal(a.normal);REQUIRE(normal);
		const float x=(a.position.x+b.position.x+c.position.x)/3,z=(a.position.z+b.position.z+c.position.z)/3;
		if(mesh->mesh.faces[f].wall && std::abs(normal->y)<.01f &&
			((std::abs(normal->x)>.9f && (std::abs(x-.125f)<1e-5f || std::abs(x-.875f)<1e-5f)) ||
			(std::abs(normal->z)>.9f && (std::abs(z-.125f)<1e-5f || std::abs(z-.875f)<1e-5f))))
			CHECK(normal->x*(x-.5f)+normal->z*(z-.5f)>0);
	}
}

TEST_CASE("W41-002 sixteen native masks expose exactly their connected tile edges")
{
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/roads/road.vox.json");REQUIRE(file);
	const std::string bytes{std::istreambuf_iterator<char>(file),{}};const auto art=ReadRoadAppearance(bytes);REQUIRE(art);CHECK(art.Value().extended);
	for(unsigned family=0;family<2;++family)for(uint8_t bits=0;bits<16;++bits) {
		RoadSource source;source.bits=bits;source.road=family?63:0;source.tram=family?1:63;
		const auto mesh=MeshRoad(source,art.Value());REQUIRE(mesh);
		const std::array<Vec3,4> edges{{{.3125f,1.3f,.001f},{.999f,1.3f,.3125f},{.3125f,1.3f,.999f},{.001f,1.3f,.3125f}}};
		for(unsigned edge=0;edge<4;++edge) {
			bool hit=false;
			for(size_t f=0;f<mesh->mesh.faces.size();++f) {
				const auto &a=mesh->mesh.vertices[mesh->mesh.indices[3*f]].position,&b=mesh->mesh.vertices[mesh->mesh.indices[3*f+1]].position,&c=mesh->mesh.vertices[mesh->mesh.indices[3*f+2]].position;
				hit|=bool(Picking::RayTriangle({edges[edge],{0,-1,0}},a,b,c));
			}
			CAPTURE(family,bits,edge);CHECK(hit==bool(bits&(1<<edge)));
		}
	}
	auto bad=nlohmann::json::parse(bytes);bad["details"][0][3]=0;CHECK_FALSE(ReadRoadAppearance(bad.dump()));
}
RoadAppearance BaselineArt() {
	std::ifstream f(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/m1/road.vox.json");
	REQUIRE(f);const std::string bytes{std::istreambuf_iterator<char>(f),{}};
	const auto art=ReadRoadAppearance(bytes);REQUIRE(art);return art.Value();
}
}
TEST_CASE("W41-002 native tram topology produces opaque volumes rather than rejecting the chunk")
{
	// Missing tram support previously made the entire live landscape disappear.
	const auto art=BaselineArt();
	for(uint8_t bits=1;bits<16;++bits) {
		RoadSource source;source.bits=bits;const auto mesh=MeshRoad(source,art);REQUIRE(mesh);
		REQUIRE_FALSE(mesh->mesh.indices.empty());CHECK(mesh->unsupported.empty());
		bool wall=false,bottom=false,overhead=false;
		for(const auto &v:mesh->mesh.vertices) {
			CHECK(v.tint[3]==255);const auto normal=Landscape::UnpackTerrainNormal(v.normal);REQUIRE(normal);
			wall|=std::abs(normal->y)<.1f;bottom|=normal->y<-.9f;overhead|=v.position.y>1.5f;
		}
		CHECK(wall);CHECK(bottom);CHECK(overhead);
	}
}
TEST_CASE("W41-002 road ramps share exact inclined top planes rather than cell-height steps")
{
	const auto art=BaselineArt();
	for(uint8_t slope:{3,6,9,12}) {
		RoadSource source;source.road=0;source.tram=63;source.slope=slope;source.bits=(slope==3 || slope==12)?5:10;
		const auto road=MeshRoad(source,art);REQUIRE(road);
		for(size_t f=0;f<road->mesh.faces.size();++f) if(!road->mesh.faces[f].wall) {
			const auto normal=Landscape::UnpackTerrainNormal(road->mesh.vertices[road->mesh.indices[f*3]].normal);REQUIRE(normal);
			CHECK(std::abs(normal->x)+std::abs(normal->z)>.1f);
		}
	}
}

TEST_CASE("W41-002 native roadwork and one-way states have distinct solid geometry")
{
	const auto art=BaselineArt();RoadSource source;source.road=0;source.tram=63;source.bits=10;
	const auto plain=MeshRoad(source,art);REQUIRE(plain);
	source.works=true;const auto works=MeshRoad(source,art);REQUIRE(works);
	CHECK(works->mesh.indices.size()>plain->mesh.indices.size());
	CHECK(std::ranges::any_of(works->mesh.vertices,[](const auto &v){return v.position.y==1.25f;}));
	source.works=false;source.disallowed=1;const auto one=MeshRoad(source,art);REQUIRE(one);
	source.disallowed=2;const auto other=MeshRoad(source,art);REQUIRE(other);
	CHECK(one->mesh.indices.size()>plain->mesh.indices.size());
	bool different=false;REQUIRE(one->mesh.vertices.size()==other->mesh.vertices.size());
	for(size_t i=0;i<one->mesh.vertices.size();++i) {
		const auto a=one->mesh.vertices[i].position,b=other->mesh.vertices[i].position;
		different|=a.x!=b.x || a.y!=b.y || a.z!=b.z;
	}
	CHECK(different);
	// Native drd1 retains X_SW/Y_NW; drd2 retains X_NE/Y_SE.
	// Thus the Y-axis arrow reverses relative to the X-axis mask encoding.
	source.bits=5;source.disallowed=1;const auto north=MeshRoad(source,art);REQUIRE(north);
	source.disallowed=2;const auto south=MeshRoad(source,art);REQUIRE(south);
	float north_min=INFINITY,south_max=-INFINITY;
	for(const auto &v:north->mesh.vertices)if(v.position.y==1.078125f)north_min=std::min(north_min,v.position.z);
	for(const auto &v:south->mesh.vertices)if(v.position.y==1.078125f)south_max=std::max(south_max,v.position.z);
	CHECK(north_min==.25f);CHECK(south_max==.75f);
}

TEST_CASE("W41-002 all nineteen native source slopes retain legal road foundation surfaces")
{
	Map::Allocate(64,64);ResetRoadTypes();
	for(auto tile:Map::Iterate()){if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,8);}
	Snapshot::SourceCaptureContext context;context.revision=1;
	for(auto tile:Map::Iterate())context.generations[{RenderObjectCategory::Tile,static_cast<TileIndex>(tile).base()}]=1;
	const auto art=BaselineArt();const auto tile=TileXY(8,8);
	// Literal existing-road cases: illegal corner/slope factories violate native
	// preconditions. Full16mask connectivity is tested independently on flat land.
	const std::vector<uint8_t> all{1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
	const std::array<std::pair<uint8_t,std::vector<uint8_t>>,19> legal{{
		{0,all},{1,{1,2,3,5,10}},{2,{2,4,6,5,10}},{3,{1,2,3,4,5,6,7,10}},
		{4,{4,8,12,5,10}},{5,all},{6,{2,4,6,8,10,12,14,5}},{7,all},
		{8,{1,8,9,5,10}},{9,{1,2,3,8,9,10,11,5}},{10,all},{11,all},
		{12,{1,4,5,8,9,12,13,10}},{13,all},{14,all},
		{23,{2,4,6,5,10}},{27,{4,8,12,5,10}},{29,{1,2,3,5,10}},{30,{1,8,9,5,10}}
	}};
	unsigned checked=0;
	for(const auto &[slope,masks]:legal) {
		const std::array corners{TileXY(9,8),TileXY(9,9),TileXY(8,9),TileXY(8,8)};
		for(unsigned i=0;i<4;++i)SetTileHeight(corners[i],8+GetSlopeZInCorner(static_cast<Slope>(slope),static_cast<Corner>(i)));
		CHECK(GetTileSlope(tile)==static_cast<Slope>(slope));
		for(uint8_t bits:masks) {
			CAPTURE(slope,bits);MakeRoadNormal(tile,static_cast<RoadBits>(bits),ROADTYPE_ROAD,ROADTYPE_TRAM,TownID::Invalid(),OWNER_NONE,OWNER_NONE);
			Snapshot::OpenTTDWorldSource native(context);Snapshot::SnapshotBuilder builder;
			const auto root=builder.BuildAfterTick(native,{},{},{},1);const auto input=Landscape::AssembleLandscapeChunk(root,{0,0});REQUIRE(input);
			const auto mesh=BuildVoxelRoads(*input,art);REQUIRE(mesh);REQUIRE_FALSE(mesh->mesh.indices.empty());
			const auto [surface,height]=GetFoundationSlope(tile);
			for(const auto &vertex:mesh->mesh.vertices) {
				const float x=vertex.position.x-8,z=vertex.position.z-8;
				// Native pixel heights round by at most1/32world; mesh vertices are continuous.
				CHECK(vertex.position.y>=height*.25f+GetPartialPixelZ(int(x*16),int(z*16),surface)/32.f-.03125f-1e-5f);
			}
			++checked;
		}
	}
	CHECK(checked==177);
}
