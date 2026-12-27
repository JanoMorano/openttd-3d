/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/frontend/road_presenter.h"
#include "../world3d/snapshot/snapshot_builder.h"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/picking/ray_geometry.h"
#include <filesystem>
#include <fstream>
#include <thread>
#include <chrono>
using namespace World3D; using namespace World3D::Frontend;
namespace {
std::string RoadBytes() { std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/m1/road.vox.json"); REQUIRE(file); return {std::istreambuf_iterator<char>(file),{}}; }
class VoxelRoadSource final : public Snapshot::WorldSource {
public:
	uint8_t bits=15,slope=0,type=0; uint32_t side=1;
	bool depot=false,foundation=false;
	uint32_t Width() const override {return this->side;} uint32_t Height() const override {return 1;} uint64_t Revision() const override {return 1;}
	Snapshot::EntitySnapshot ReadEntities() const override {return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress key) const override {
		Snapshot::ChunkSnapshot out; const auto b=Landscape::BuildChunkBounds(key,this->side,1);
		for(int64_t x=std::max<int64_t>(0,b->apron.x0);x<std::min<int64_t>(this->side,b->apron.x1);++x) {
			Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,uint32_t(x),1},uint32_t(x),0}; t.tile_class=Snapshot::TileClass::Road; t.base_height=4; t.slope=this->slope;
			Snapshot::InfrastructureRecord r{t.key,t.x,t.y}; r.road_type=this->type; r.road_bits=this->bits; r.road_connections=this->bits; r.surface_base_height=t.base_height; r.surface_slope=t.slope;
			if(this->foundation) {r.has_foundation=true;r.surface_base_height=5;r.surface_slope=0;}
			if(this->depot) out.structures.push_back({t.key,t.x,t.y,Snapshot::StructureClass::RoadDepot});
			out.terrain.push_back(t);out.infrastructure.push_back(r);out.devices.push_back({t.key,t.x,t.y});
		} return out;
	}
};
auto RoadInput(const VoxelRoadSource &source,Snapshot::ChunkAddress key={0,0}) { Snapshot::SnapshotBuilder b; return Landscape::AssembleLandscapeChunk(b.BuildAfterTick(source,{},{},{},1),key); }
}
TEST_CASE("W37-009 authored road appearance rejects invalid recipe")
{
	const auto bytes=RoadBytes(); REQUIRE(ReadRoadAppearance(bytes)); auto j=nlohmann::json::parse(bytes);
	for(int bad=0;bad<4;++bad) {auto v=j;if(bad==0)v["voxel_size"]=1;if(bad==1)v["colours"][0][3]=128;if(bad==2)v["extra"]=1;if(bad==3)v["kind"]="sprite";CHECK_FALSE(ReadRoadAppearance(v.dump()));}
}
TEST_CASE("W37-009 native road bits form opaque raised asphalt and curbs")
{
	const auto art=ReadRoadAppearance(RoadBytes()); REQUIRE(art);
	for(uint8_t bits=1;bits<16;++bits) {
		VoxelRoadSource source;source.bits=bits;const auto input=RoadInput(source); REQUIRE(input);
		const auto mesh=BuildVoxelRoads(*input,art.Value()); REQUIRE(mesh); CHECK(mesh->unsupported.empty());
		CHECK(mesh->mesh.faces.size()*3==mesh->mesh.indices.size());
		bool asphalt=false,curb=false,side=false;
		for(size_t f=0;f<mesh->mesh.faces.size();++f) {
			const auto &face=mesh->mesh.faces[f];CHECK(face.owner.authoritative_id==0);
			for(size_t c=0;c<3;++c) {const auto &v=mesh->mesh.vertices[mesh->mesh.indices[f*3+c]];CHECK(v.position.y>=1);CHECK(v.position.y<=1.125f);CHECK(v.tint[3]==255);const auto n=Landscape::UnpackTerrainNormal(v.normal);REQUIRE(n);asphalt|=!face.wall && v.position.y==1.0625f;curb|=!face.wall && v.position.y==1.125f;side|=face.wall && n->y==0;}
		}
		CHECK(asphalt);CHECK(curb);CHECK(side);
		for(int z=0;z<8;++z)for(int x=0;x<8;++x) {
			const float px=(x+.37f)*.125f,pz=(z+.29f)*.125f;const bool a=px>.25f && px<.75f,b=pz>.25f && pz<.75f;
			const bool expected=(a&&b) || ((bits&1)&&a&&pz<.25f) || ((bits&2)&&b&&px>.75f) || ((bits&4)&&a&&pz>.75f) || ((bits&8)&&b&&px<.25f);bool hit=false;
			for(size_t f=0;f<mesh->mesh.faces.size();++f)if(!mesh->mesh.faces[f].wall) {
				const auto p=mesh->mesh.vertices[mesh->mesh.indices[f*3]].position,q=mesh->mesh.vertices[mesh->mesh.indices[f*3+1]].position,r=mesh->mesh.vertices[mesh->mesh.indices[f*3+2]].position;
				if(p.y==1.0625f && Picking::RayTriangle({{px,3,pz},{0,-1,0}},p,q,r))hit=true;
			} CHECK(hit==expected);
		}
	}
	VoxelRoadSource bad;bad.slope=1;CHECK_FALSE(BuildVoxelRoads(*RoadInput(bad),art.Value()));bad.slope=0;bad.type=1;CHECK_FALSE(BuildVoxelRoads(*RoadInput(bad),art.Value()));
}
TEST_CASE("W37-009 joined roads omit internal tile and chunk boundary walls")
{
	const auto art=ReadRoadAppearance(RoadBytes());REQUIRE(art);VoxelRoadSource source;source.bits=10;source.side=17;
	for(uint32_t chunk : {0u,1u}) { const auto mesh=BuildVoxelRoads(*RoadInput(source,{chunk,0}),art.Value());REQUIRE(mesh);
		for(size_t f=0;f<mesh->mesh.faces.size();++f)if(mesh->mesh.faces[f].wall) {const auto &a=mesh->mesh.vertices[mesh->mesh.indices[f*3]],&b=mesh->mesh.vertices[mesh->mesh.indices[f*3+1]],&c=mesh->mesh.vertices[mesh->mesh.indices[f*3+2]];CHECK_FALSE((a.position.x==16 && b.position.x==16 && c.position.x==16));}
	}
}

TEST_CASE("W39-008 original planar road ramps remain opaque volumes above native heights")
{
	const auto art=ReadRoadAppearance(RoadBytes());REQUIRE(art);
	for(const uint8_t slope:{3,6,9,12}) {
		VoxelRoadSource source;source.slope=slope;source.bits=(slope==3 || slope==12)?5:10;
		const auto input=RoadInput(source);REQUIRE(input);
		const auto mesh=BuildVoxelRoads(*input,art.Value());REQUIRE(mesh);
		bool bottom=false,wall=false;float low=INFINITY,high=-INFINITY;
		for(size_t face=0;face<mesh->mesh.faces.size();++face) {
			const auto &f=mesh->mesh.faces[face];CHECK(f.owner==RenderObjectKey{RenderObjectCategory::Tile,0,1});
			for(unsigned corner=0;corner<3;++corner) {
				const auto &v=mesh->mesh.vertices[mesh->mesh.indices[face*3+corner]];CHECK(v.tint[3]==255);
				const auto normal=Landscape::UnpackTerrainNormal(v.normal);REQUIRE(normal);
				bottom|=normal->y<-.9f;wall|=std::abs(normal->y)<.1f;
				if(!f.wall) {low=std::min(low,v.position.y);high=std::max(high,v.position.y);}
			}
		}
		CHECK(bottom);CHECK(wall);CHECK(high-low>.1f);CHECK(low>1);CHECK(high<1.4f);
	}
}
TEST_CASE("W39-008 native flat road foundation and depot footprint are not rejected or invented")
{
	const auto art=ReadRoadAppearance(RoadBytes());REQUIRE(art);
	VoxelRoadSource source;source.slope=1;source.foundation=true;
	const auto raised=BuildVoxelRoads(*RoadInput(source),art.Value());REQUIRE(raised);
	for(size_t face=0;face<raised->mesh.faces.size();++face) if(!raised->mesh.faces[face].wall)
		for(unsigned corner=0;corner<3;++corner) CHECK(raised->mesh.vertices[raised->mesh.indices[face*3+corner]].position.y>=1.3125f);
	source.slope=0;source.foundation=false;source.bits=0;source.depot=true;
	const auto depot=BuildVoxelRoads(*RoadInput(source),art.Value());REQUIRE(depot);CHECK(depot->mesh.indices.empty());
	source.depot=false;CHECK_FALSE(BuildVoxelRoads(*RoadInput(source),art.Value()));
}
TEST_CASE("W37-009 bounded consumer uses authored road geometry material and admission")
{
	const auto art=ReadRoadAppearance(RoadBytes());REQUIRE(art);VoxelRoadSource source;Snapshot::SnapshotBuilder builder;
	const auto root=builder.BuildAfterTick(source,{},{},{},1);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));
	auto calls=std::make_shared<std::atomic<unsigned>>(0);Landscape::RoadPainter roads{[art=art.Value(),calls](const auto &input){++*calls;return BuildVoxelRoads(input,art);},{}};roads.material.roughness=.9f;
	Landscape::LandscapeScene scene(backend,root,256,{},{},{},roads);
	const CameraDomain domain{{{0,0,0},{1,2,1}},1};auto state=InitialCameraState(domain);REQUIRE(state);state->distance=3;const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);
	const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(10);
	for(;;) {REQUIRE(scene.Update(root,*camera));const auto stats=scene.Statistics();if(stats.render_batches && stats.ready_batches==stats.render_batches && !stats.pending_jobs)break;REQUIRE(std::chrono::steady_clock::now()<until);std::this_thread::sleep_for(std::chrono::milliseconds(1));}
	CHECK(calls->load()>0);const auto views=scene.View();REQUIRE(views.size()==1);REQUIRE(views[0].meshes[2]);REQUIRE(views[0].gpu[2]);
	CHECK(views[0].meshes[2]->bounds.max.y==1.125f);const auto material=backend.Materials()->Info(views[0].gpu[2]->material);REQUIRE(material);CHECK(material.Value().descriptor.roughness==.9f);
	REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);
	CHECK_THROWS_AS((Landscape::LandscapeScene(backend,root,256,{},{},{},Landscape::RoadPainter{})),std::invalid_argument);
}
