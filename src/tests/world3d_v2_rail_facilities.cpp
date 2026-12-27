/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/station_presenter.h"
#include "../world3d/picking/ray_geometry.h"
#include "../world3d/snapshot/content_hash.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include <fstream>
#include <filesystem>
#include "world3d_v2_info_fixture.h"
#include "world3d_v2_depot_bridge_sites.h"
#include "world3d_v2_facility_bridge_sites.h"
#include "../world3d/frontend/road_facility_presenter.h"
#include "../world3d/frontend/water_air_facility_presenter.h"
#include "../bridge.h"
#include "../tunnelbridge_map.h"
#include "../world3d/frontend/bridge_presenter.h"
#include "../station_cmd.h"
#include "../station_map.h"
#include "../newgrf_station.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../signal_func.h"
#include "../landscape.h"
#include "../3rdparty/nlohmann/json.hpp"
using namespace World3D;
namespace {
Frontend::RailFacilityAppearance FacilityArt() {
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/facilities/rail.vox.json");REQUIRE(file);
	const std::string bytes{std::istreambuf_iterator<char>(file),{}};const auto art=Frontend::ReadRailFacilityAppearance(bytes);REQUIRE(art);return art.Value();
}
class FacilitySource final:public Snapshot::WorldSource {
public:
	uint32_t width=3,length=2,map_size=64;uint8_t gfx=0,family=0;Snapshot::StructureClass kind=Snapshot::StructureClass::Station;uint32_t type=0;bool hole=false,mixed=false;uint64_t identity=1;
	uint32_t Width()const override{return this->map_size;}uint32_t Height()const override{return this->map_size;}uint64_t Revision()const override{return 1;}
	Snapshot::EntitySnapshot ReadEntities()const override{return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress address)const override {
		Snapshot::ChunkSnapshot out;
		for(uint32_t y=address.y*16;y<std::min(this->map_size,address.y*16+16);++y)for(uint32_t x=address.x*16;x<std::min(this->map_size,address.x*16+16);++x) {
			Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,y*this->map_size+x,1},x,y};t.tile_class=Snapshot::TileClass::Clear;t.base_height=4;
			Snapshot::InfrastructureRecord rail{};rail.key=t.key;rail.x=x;rail.y=y;rail.rail_type=this->family;
			if(x>=14 && x<14+this->width && y>=14 && y<14+this->length && !(this->hole && x==15 && y==15)) {
				t.tile_class=this->kind==Snapshot::StructureClass::RailDepot?Snapshot::TileClass::Railway:Snapshot::TileClass::Station;
				const RenderObjectKey key=this->kind==Snapshot::StructureClass::RailDepot?t.key:RenderObjectKey{RenderObjectCategory::Station,9,this->identity};
				Snapshot::StructureRecord s{key,x,y};s.kind=this->kind;s.type_id=this->type;s.orientation=this->gfx;out.structures.push_back(s);
			}
			if(this->mixed && x==14 && y==18){t.tile_class=Snapshot::TileClass::Station;Snapshot::StructureRecord bus{{RenderObjectCategory::Station,9,this->identity},x,y};bus.kind=Snapshot::StructureClass::Station;bus.type_id=3;out.structures.push_back(bus);}
			out.terrain.push_back(t);out.infrastructure.push_back(rail);
		}
		return out;
	}
};
auto FacilityRoot(const FacilitySource &source) {Snapshot::SnapshotBuilder builder;return builder.BuildAfterTick(source,{},{},{},1);}
bool RayMesh(const Scene::MeshDescriptor &mesh,const Ray3 &ray) {
	for(size_t i=0;i<mesh.indices.size();i+=3)if(Picking::RayTriangle(ray,mesh.positions[mesh.indices[i]],mesh.positions[mesh.indices[i+1]],mesh.positions[mesh.indices[i+2]]))return true;return false;
}
}
TEST_CASE("W43-001 base station variants and rail families form owned opaque volumes") {
	const auto art=FacilityArt();std::set<std::vector<float>> variants;
	for(uint8_t gfx=0;gfx<8;++gfx)for(uint8_t family=0;family<4;++family) {
		FacilitySource source;source.gfx=gfx;source.family=family;const auto models=Frontend::BuildVoxelRailFacilities(*FacilityRoot(source),art);REQUIRE(models);REQUIRE(models->size()==1);
		const auto &model=models->front();CHECK(model.key==RenderObjectKey{RenderObjectCategory::Station,9,1});REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));
		CHECK(model.mesh.bounds.min.x==14);CHECK(model.mesh.bounds.max.x==17);CHECK(model.mesh.bounds.min.z==14);CHECK(model.mesh.bounds.max.z==16);
		CHECK(model.mesh.bounds.min.y==1);CHECK(model.mesh.bounds.max.y>1);
		if(family==0 && !(gfx&1)){std::vector<float> positions;for(const auto p:model.mesh.positions){positions.push_back(p.x);positions.push_back(p.y);positions.push_back(p.z);}variants.insert(std::move(positions));}
		for(const auto &colour:model.mesh.colours)CHECK(colour[3]==1);
		bool bottom=false,wall=false;for(const auto n:model.mesh.normals){bottom|=n.y<-.9f;wall|=std::abs(n.y)<.1f;}CHECK(bottom);CHECK(wall);
	}CHECK(variants.size()==4);
}
TEST_CASE("W43-001 sparse station footprint stays one root without filling the missing tile") {
	FacilitySource source;source.hole=true;const auto models=Frontend::BuildVoxelRailFacilities(*FacilityRoot(source),FacilityArt());REQUIRE(models);REQUIRE(models->size()==1);
	CHECK_FALSE(RayMesh(models->front().mesh,{{15.5f,5,15.5f},{0,-1,0}}));
	CHECK(RayMesh(models->front().mesh,{{14.1f,5,14.1f},{0,-1,0}}));
}
TEST_CASE("W43-001 depot entrances face each native direction and stay open") {
	const auto art=FacilityArt();const std::array<Vec3,4> outside{{{13.9f,1.375f,14.5f},{14.5f,1.375f,15.1f},{15.1f,1.375f,14.5f},{14.5f,1.375f,13.9f}}};
	const std::array<Vec3,4> inward{{{1,0,0},{0,0,-1},{-1,0,0},{0,0,1}}};
	for(uint8_t dir=0;dir<4;++dir)for(uint8_t family=0;family<4;++family) {
		FacilitySource source;source.kind=Snapshot::StructureClass::RailDepot;source.width=source.length=1;source.gfx=dir;source.family=family;
		const auto models=Frontend::BuildVoxelRailFacilities(*FacilityRoot(source),art);REQUIRE(models);REQUIRE(models->size()==1);const auto &m=models->front();
		CHECK(m.key==RenderObjectKey{RenderObjectCategory::Tile,14*64+14,1});
		double first=INFINITY;for(size_t i=0;i<m.mesh.indices.size();i+=3)if(const auto hit=Picking::RayTriangle({outside[dir],inward[dir]},m.mesh.positions[m.mesh.indices[i]],m.mesh.positions[m.mesh.indices[i+1]],m.mesh.positions[m.mesh.indices[i+2]]))first=std::min(first,hit->distance);
		CHECK(first>.7f);CHECK(first<1.2f);REQUIRE(Scene::ValidateMeshDescriptor(m.mesh));
	}
}
TEST_CASE("W43-001 pooled generation stays distinct from map epoch") {
	FacilitySource source;source.identity=17;const auto models=Frontend::BuildVoxelRailFacilities(*FacilityRoot(source),FacilityArt());REQUIRE(models);REQUIRE(models->size()==1);CHECK(models->front().key.generation==17);
}
TEST_CASE("W43-007 native command-admitted low bridges never intersect depot volumes", "[.world3d-ni]") {
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *owner=*Company::Iterate().begin();AutoRestoreBackup company(_current_company,owner->index),local(_local_company,owner->index);
	const auto sites=TestFixture::CreateDepotBridgeSites([](bool value,const char *why){INFO(why);REQUIRE(value);});REQUIRE(sites.size()==16);const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);const auto map=InfoMapBytes();
	const auto models=Frontend::BuildVoxelRailFacilities(*root,FacilityArt());REQUIRE(models);
	const auto read=[](const char *relative,auto reader){std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2"/relative);REQUIRE(file);const auto art=reader(std::string{std::istreambuf_iterator<char>(file),{}});REQUIRE(art);return art.Value();};
	const auto bridges=read("bridges/base.vox.json",Frontend::ReadBridgeAppearance);const auto roads=read("roads/road.vox.json",Frontend::ReadRoadAppearance);const auto rails=read("rail/base.vox.json",Frontend::ReadRailAppearance);
	for(const auto &site:sites) {
		// Original depots suppress the whole raw pillar set, not individual bits.
		CHECK(GetBridgeTilePillarFlags(site.depot,site.head,GetOtherTunnelBridgeEnd(site.head),GetBridgeType(site.head),TransportType::Rail).base()==15);
		const auto &chunk=root->chunks->at({TileX(site.depot)/16,TileY(site.depot)/16});
		const auto copied=std::ranges::find_if(*chunk.infrastructure,[&](const auto &r){return r.x==TileX(site.depot) && r.y==TileY(site.depot);});REQUIRE(copied!=chunk.infrastructure->end());CHECK(copied->overhead.pillars==0);
		CAPTURE(site.family,site.direction);const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,site.depot.base());const auto model=std::ranges::find(*models,key,&Frontend::RailFacilityModel::key);REQUIRE(model!=models->end());const auto ground=GetTileMaxZ(site.depot)*.25f;CHECK(model->mesh.bounds.max.y<=ground+23.f/32);CHECK(model->mesh.bounds.max.y<ground+3*.25f-2.f/32);
		const auto input=Landscape::AssembleLandscapeChunk(root,{TileX(site.depot)/16,TileY(site.depot)/16});REQUIRE(input);const auto geometry=Frontend::BuildVoxelStructures(*input,bridges,roads,rails);REQUIRE(geometry);
		CHECK(TestFixture::CheckDepotBridgeSeparation(model->mesh,*geometry,TileX(site.depot),TileY(site.depot),[](bool value,const char *why){INFO(why);REQUIRE(value);})>0);
	}CHECK(InfoMapBytes()==map);
}
TEST_CASE("W43-007 all rail depot roofs clear the independently fixed three-level bridge deck") {
	const auto art=FacilityArt();
	for(uint8_t dir=0;dir<4;++dir)for(uint8_t family=0;family<4;++family) {
		FacilitySource source;source.kind=Snapshot::StructureClass::RailDepot;source.width=source.length=1;source.gfx=dir;source.family=family;
		const auto models=Frontend::BuildVoxelRailFacilities(*FacilityRoot(source),art);REQUIRE(models);REQUIRE(models->size()==1);const auto &mesh=models->front().mesh;CAPTURE(dir,family);
		CHECK(mesh.bounds.max.y<=1+23.f/32);CHECK(mesh.bounds.max.y<1+3*.25f-2.f/32);CHECK(mesh.bounds.min.y==1);CHECK(mesh.bounds.max.x<=15);CHECK(mesh.bounds.max.z<=15);REQUIRE(Scene::ValidateMeshDescriptor(mesh));
	}
}
TEST_CASE("W43-001 repeated base waypoint platforms support lengths and counts through64") {
	const auto art=FacilityArt();
	for(uint32_t count=1;count<=64;++count)for(bool axis:{false,true}) {
		FacilitySource source;source.map_size=128;source.width=axis?1:count;source.length=axis?count:1;source.type=7;source.gfx=axis;
		const auto models=Frontend::BuildVoxelRailFacilities(*FacilityRoot(source),art);REQUIRE(models);REQUIRE(models->size()==1);const auto &mesh=models->front().mesh;
		CHECK(mesh.bounds.max.x==14+source.width);CHECK(mesh.bounds.max.z==14+source.length);REQUIRE(Scene::ValidateMeshDescriptor(mesh));
	}
}
TEST_CASE("W43-001 original scene uses exact owned geometry with one mixed native root and no ghosts") {
	FacilitySource source;source.hole=true;source.mixed=true;auto root=FacilityRoot(source);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));
	Picking::InspectionProxyScene scene(backend,false,FacilityArt());REQUIRE(scene.Update(root,true));const auto first=scene.View();REQUIRE(first.size()==1);REQUIRE(first.front().actor.geometry);
	CHECK(first.front().actor.key==RenderObjectKey{RenderObjectCategory::Station,9,1});CHECK(first.front().actor.pick.bounds.max.z>=19);
	CHECK_FALSE(RayMesh(*first.front().actor.geometry,{{15.5f,5,15.5f},{0,-1,0}}));CHECK_FALSE(RayMesh(*first.front().actor.geometry,{{14.5f,5,17.5f},{0,-1,0}}));
	CHECK(RayMesh(*first.front().actor.geometry,{{14.5f,5,18.5f},{0,-1,0}}));CHECK(backend.Objects()->LiveCount()==1);CHECK(backend.Meshes()->LiveCount()==1);
	auto next=std::make_shared<Snapshot::WorldSnapshot>(*root);next->revision=2;REQUIRE(scene.Update(next,true));CHECK(scene.View().front().object==first.front().object);CHECK(scene.View().front().actor.geometry==first.front().actor.geometry);
	source.gfx=2;auto changed=std::make_shared<Snapshot::WorldSnapshot>(*FacilityRoot(source));changed->revision=3;REQUIRE(scene.Update(changed,true));CHECK(scene.View().front().actor.geometry!=first.front().actor.geometry);CHECK(backend.Objects()->LiveCount()==1);CHECK(backend.Meshes()->LiveCount()==1);
	CHECK_FALSE(scene.Update(root,true));REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);
}
TEST_CASE("W43-001 authored facilities render independently of diagnostic fixture mode") {
	FacilitySource source;source.mixed=true;const auto root=FacilityRoot(source);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,FacilityArt());
	REQUIRE(scene.Update(root,false));REQUIRE(scene.View().size()==1);CHECK(scene.View().front().actor.geometry->bounds.max.z==16);
	REQUIRE(scene.Update(root,true));REQUIRE(scene.View().size()==1);CHECK(scene.View().front().actor.geometry->bounds.max.z==19);
	REQUIRE(scene.Update(root,false));REQUIRE(scene.View().size()==1);CHECK(scene.View().front().actor.geometry->bounds.max.z==16);CHECK(backend.Objects()->LiveCount()==1);CHECK(backend.Meshes()->LiveCount()==1);
	REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);
}
TEST_CASE("W43-001 native station command publishes the exact owned footprint and pooled root", "[.world3d-ni]") {
	AutoRestoreBackup settings(_settings_game);InfoFixture fixture;struct Cleanup{~Cleanup(){Snapshot::StopTickSnapshotSource();PoolBase::Clean(PoolType::Normal);}}cleanup;
	REQUIRE(Company::GetNumItems());const auto company=(*Company::Iterate().begin())->index;AutoRestoreBackup actor(_current_company,company),local(_local_company,company);
	TileIndex entry=INVALID_TILE;
	for(auto tile:Map::Iterate())if(TileX(tile)>3 && TileY(tile)>3 && TileX(tile)+3<Map::SizeX() && TileY(tile)+2<Map::SizeY() && IsTileType(tile,TileType::Clear)) {
		if(Command<Commands::BuildRailStation>::Do(DoCommandFlags{},tile,RAILTYPE_RAIL,Axis::X,2,3,STAT_CLASS_DFLT,0,NEW_STATION,true).Succeeded()){entry=tile;break;}
	}
	REQUIRE(entry!=INVALID_TILE);REQUIRE(Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute,entry,RAILTYPE_RAIL,Axis::X,2,3,STAT_CLASS_DFLT,0,NEW_STATION,true).Succeeded());UpdateSignalsInBuffer();
	World3D::Invalidate();REQUIRE(Snapshot::PublishAfterGameTick());const auto root=Snapshot::LatestTickSnapshot();REQUIRE(root);
	const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Station,GetStationIndex(entry).base());const auto before=InfoMapBytes();const auto models=Frontend::BuildVoxelRailFacilities(*root,FacilityArt());REQUIRE(models);
	const auto found=std::ranges::find(*models,key,&Frontend::RailFacilityModel::key);REQUIRE(found!=models->end());CHECK(found->mesh.bounds.min.x==TileX(entry));CHECK(found->mesh.bounds.max.x==TileX(entry)+3);CHECK(found->mesh.bounds.min.z==TileY(entry));CHECK(found->mesh.bounds.max.z==TileY(entry)+2);
	const auto [slope,height]=GetFoundationSlope(entry);CHECK(found->mesh.bounds.min.y==Approx(height*.25f));CHECK(InfoMapBytes()==before);
}
TEST_CASE("W43-001 malformed appearance and unsupported base facility records fail visibly") {
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/facilities/rail.vox.json");REQUIRE(file);const std::string bytes{std::istreambuf_iterator<char>(file),{}};const auto valid=nlohmann::json::parse(bytes);
	for(unsigned field=0;field<5;++field){auto bad=valid;if(field==0)bad["schema_version"]=2;if(field==1)bad["colours"][0][3]=0;if(field==2)bad["colours"][0][0]=-1;if(field==3)bad["colours"].erase(8);if(field==4)bad["extra"]=1;CHECK_FALSE(Frontend::ReadRailFacilityAppearance(bad.dump()));}
	CHECK_FALSE(Frontend::ReadRailFacilityAppearance(std::string(65537,' ')));
	const auto art=FacilityArt();for(unsigned field=0;field<4;++field){FacilitySource source;if(field==0)source.gfx=8;if(field==1){source.kind=Snapshot::StructureClass::RailDepot;source.gfx=4;}if(field==2)source.family=4;if(field==3)source.identity=0;CHECK_FALSE(Frontend::BuildVoxelRailFacilities(*FacilityRoot(source),art));}
	FacilitySource road;road.type=3;const auto ignored=Frontend::BuildVoxelRailFacilities(*FacilityRoot(road),art);REQUIRE(ignored);CHECK(ignored->empty());
}
TEST_CASE("W43-001 base facilities respect native bridgeable height envelopes") {
	const auto art=FacilityArt();
	// station_land.h: bare/small-building/waypoint2levels, covered platforms5.
	for(uint8_t gfx=0;gfx<8;++gfx){FacilitySource source;source.width=source.length=1;source.gfx=gfx;const auto models=Frontend::BuildVoxelRailFacilities(*FacilityRoot(source),art);REQUIRE(models);REQUIRE(models->size()==1);CHECK(models->front().mesh.bounds.max.y<=1+(gfx<4?.5f:1.25f));}
	for(uint8_t axis=0;axis<2;++axis){FacilitySource source;source.width=source.length=1;source.type=7;source.gfx=axis;const auto models=Frontend::BuildVoxelRailFacilities(*FacilityRoot(source),art);REQUIRE(models);REQUIRE(models->size()==1);CHECK(models->front().mesh.bounds.max.y<=1.5f);}
}
TEST_CASE("W43-011 all native minimum bridge and facility combinations have disjoint occupied cuboids", "[.world3d-ni]") {
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *owner=*Company::Iterate().begin();AutoRestoreBackup company(_current_company,owner->index),local(_local_company,owner->index);
	const auto sites=TestFixture::CreateFacilityBridgeSites([](bool v,const char *why){INFO(why);REQUIRE(v);});REQUIRE(sites.size()==86);const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);const auto before=InfoMapBytes();const auto money=owner->money;const auto random=_random;
	const auto read=[](const char *relative,auto reader){std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2"/relative);REQUIRE(file);const auto art=reader(std::string{std::istreambuf_iterator<char>(file),{}});REQUIRE(art);return art.Value();};
	const auto rail=Frontend::BuildVoxelRailFacilities(*root,FacilityArt());const auto road=Frontend::BuildVoxelRoadFacilities(*root,read("facilities/road.vox.json",Frontend::ReadRoadFacilityAppearance));const auto water=Frontend::BuildVoxelWaterAirFacilities(*root,read("facilities/water-air.vox.json",Frontend::ReadWaterAirFacilityAppearance));REQUIRE(rail);REQUIRE(road);REQUIRE(water);
	const auto bridges=read("bridges/base.vox.json",Frontend::ReadBridgeAppearance);const auto roads=read("roads/road.vox.json",Frontend::ReadRoadAppearance);const auto rails=read("rail/base.vox.json",Frontend::ReadRailAppearance);
	for(const auto &site:sites){CAPTURE(site.kind,site.orientation,site.mode,site.axis,site.levels);const Scene::MeshDescriptor *mesh=nullptr;for(const auto *models:{&*rail,&*road,&*water}){const auto at=std::ranges::find(*models,site.key,&Frontend::FacilityModel::key);if(at!=models->end())mesh=&at->mesh;}REQUIRE(mesh);size_t checked=0;std::set<Snapshot::ChunkAddress> chunks;
		for(const auto p:mesh->positions)chunks.insert({uint32_t(std::min(p.x,float(root->width-1)))/16,uint32_t(std::min(p.z,float(root->height-1)))/16});
		for(const auto address:chunks){const auto input=Landscape::AssembleLandscapeChunk(root,address);REQUIRE(input);const auto geometry=Frontend::BuildVoxelStructures(*input,bridges,roads,rails);REQUIRE(geometry);checked+=TestFixture::CheckFacilityBridgeSeparation(*mesh,*geometry,site.head,[](bool v,const char *why){INFO(why);CHECK(v);});}CHECK(checked>0);
	}CHECK(InfoMapBytes()==before);CHECK(owner->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
}
