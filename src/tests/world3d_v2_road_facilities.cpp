/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/road_facility_presenter.h"
#include "../world3d/picking/ray_geometry.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/backend/null_backend.h"
#include <filesystem>
#include <fstream>
#include "world3d_v2_info_fixture.h"
#include "world3d_v2_road_waypoint_sites.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../road_cmd.h"
#include "../road_map.h"
#include "../station_cmd.h"
#include "../station_map.h"
#include "../newgrf_roadstop.h"
#include "../landscape.h"
#include "../3rdparty/nlohmann/json.hpp"
using namespace World3D;
namespace {
Frontend::RoadFacilityAppearance RoadFacilityArt() {
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/facilities/road.vox.json");REQUIRE(file);const std::string bytes{std::istreambuf_iterator<char>(file),{}};
	const auto art=Frontend::ReadRoadFacilityAppearance(bytes);REQUIRE(art);return art.Value();
}
Frontend::RailFacilityAppearance JoinedRailArt() {
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/facilities/rail.vox.json");REQUIRE(file);const std::string bytes{std::istreambuf_iterator<char>(file),{}};const auto art=Frontend::ReadRailFacilityAppearance(bytes);REQUIRE(art);return art.Value();
}
class RoadFacilitySource final:public Snapshot::WorldSource {
public:
	uint8_t gfx=0,mode=0;uint32_t type=3;bool depot=false;uint32_t width=1,length=1,map_size=64;bool hole=false,mixed=false;
	uint32_t Width()const override{return this->map_size;}uint32_t Height()const override{return this->map_size;}uint64_t Revision()const override{return 1;}Snapshot::EntitySnapshot ReadEntities()const override{return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress address)const override {
		Snapshot::ChunkSnapshot out;constexpr uint8_t connections[]{8,4,2,1,10,5};
		for(uint32_t y=address.y*16;y<address.y*16+16;++y)for(uint32_t x=address.x*16;x<address.x*16+16;++x) {
			Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,y*this->map_size+x,1},x,y};t.tile_class=Snapshot::TileClass::Clear;t.base_height=4;
			Snapshot::InfrastructureRecord road{};road.key=t.key;road.x=x;road.y=y;
			if(x>=14 && x<14+this->width && y>=14 && y<14+this->length && !(this->hole && x==15 && y==15)) {
				t.tile_class=this->depot?Snapshot::TileClass::Road:Snapshot::TileClass::Station;road.road_type=this->mode==1?63:0;road.tram_type=this->mode==0?63:1;
				road.road_connections=this->mode==1?0:this->gfx<6?connections[this->gfx]:0;road.tram_connections=this->mode==0?0:this->gfx<6?connections[this->gfx]:0;
				Snapshot::StructureRecord s{this->depot?t.key:RenderObjectKey{RenderObjectCategory::Station,9,17},x,y};s.kind=this->depot?Snapshot::StructureClass::RoadDepot:Snapshot::StructureClass::Station;s.type_id=this->type;s.orientation=this->gfx;out.structures.push_back(s);
			}
			if(this->mixed && x==14 && y==18){t.tile_class=Snapshot::TileClass::Station;Snapshot::StructureRecord rail{{RenderObjectCategory::Station,9,17},x,y};rail.kind=Snapshot::StructureClass::Station;rail.type_id=0;rail.orientation=0;out.structures.push_back(rail);road.rail_type=0;}
			out.terrain.push_back(t);out.infrastructure.push_back(road);
		}
		return out;
	}
};
auto RoadFacilityRoot(const RoadFacilitySource &source) {Snapshot::SnapshotBuilder builder;return builder.BuildAfterTick(source,{},{},{},1);}
double FirstRoadFacilityHit(const Scene::MeshDescriptor &mesh,const Ray3 &ray) {
	double nearest=INFINITY;for(size_t i=0;i<mesh.indices.size();i+=3)if(const auto hit=Picking::RayTriangle(ray,mesh.positions[mesh.indices[i]],mesh.positions[mesh.indices[i+1]],mesh.positions[mesh.indices[i+2]]))nearest=std::min(nearest,hit->distance);return nearest;
}
}
TEST_CASE("W43-002 native bay stop entrances remain open in all four directions") {
	const std::array<Vec3,4> outside{{{13.9f,1.25f,14.5f},{14.5f,1.25f,15.1f},{15.1f,1.25f,14.5f},{14.5f,1.25f,13.9f}}};const std::array<Vec3,4> inward{{{1,0,0},{0,0,-1},{-1,0,0},{0,0,1}}};
	for(uint32_t type:{2,3})for(uint8_t dir=0;dir<4;++dir) {
		RoadFacilitySource source;source.type=type;source.gfx=dir;const auto models=Frontend::BuildVoxelRoadFacilities(*RoadFacilityRoot(source),RoadFacilityArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &model=models->front();REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));
		CHECK(model.key==RenderObjectKey{RenderObjectCategory::Station,9,17});CHECK(model.mesh.bounds.min.x==14);CHECK(model.mesh.bounds.max.x==15);CHECK(model.mesh.bounds.min.z==14);CHECK(model.mesh.bounds.max.z==15);CHECK(model.mesh.bounds.min.y==1);CHECK(model.mesh.bounds.max.y<=1.5f);
		const auto hit=FirstRoadFacilityHit(model.mesh,{outside[dir],inward[dir]});CHECK(hit>.7);CHECK(hit<1.2);
		for(const auto &colour:model.mesh.colours)CHECK(colour[3]==1);
	}
}
TEST_CASE("W43-002 drive through road tram and shared stops leave both native entries open") {
	const std::array<Vec3,2> outside{{{13.9f,1.25f,14.5f},{14.5f,1.25f,15.1f}}};const std::array<Vec3,2> inward{{{1,0,0},{0,0,-1}}};
	for(uint32_t type:{2,3})for(uint8_t axis=0;axis<2;++axis)for(uint8_t mode=0;mode<3;++mode) {
		RoadFacilitySource source;source.type=type;source.gfx=4+axis;source.mode=mode;const auto models=Frontend::BuildVoxelRoadFacilities(*RoadFacilityRoot(source),RoadFacilityArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &mesh=models->front().mesh;REQUIRE(Scene::ValidateMeshDescriptor(mesh));CHECK(mesh.bounds.max.y<=1.5f);
		CHECK(std::isinf(FirstRoadFacilityHit(mesh,{outside[axis],inward[axis]})));
		const auto other=axis?Vec3{14.5f,1.25f,13.9f}:Vec3{15.1f,1.25f,14.5f};const auto reverse=axis?Vec3{0,0,1}:Vec3{-1,0,0};CHECK(std::isinf(FirstRoadFacilityHit(mesh,{other,reverse})));
		// Centre of a native tram rail, independent literal world coordinates.
		const auto rail=axis?Vec3{14.359375f,3,14.5f}:Vec3{14.5f,3,14.359375f};const auto rail_hit=FirstRoadFacilityHit(mesh,{rail,{0,-1,0}});CHECK(rail_hit==Approx(mode?1.90625:1.9375));
	}
}
TEST_CASE("W43-002 road and tram depots preserve all four native open entrances") {
	const std::array<Vec3,4> outside{{{13.9f,1.375f,14.5f},{14.5f,1.375f,15.1f},{15.1f,1.375f,14.5f},{14.5f,1.375f,13.9f}}};const std::array<Vec3,4> inward{{{1,0,0},{0,0,-1},{-1,0,0},{0,0,1}}};
	for(uint8_t mode=0;mode<2;++mode)for(uint8_t dir=0;dir<4;++dir) {
		RoadFacilitySource source;source.depot=true;source.mode=mode;source.gfx=dir;const auto models=Frontend::BuildVoxelRoadFacilities(*RoadFacilityRoot(source),RoadFacilityArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &model=models->front();REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));CHECK(model.key==RenderObjectKey{RenderObjectCategory::Tile,14*64+14,1});CHECK(model.mesh.bounds.min.y==1);CHECK(model.mesh.bounds.max.y>1.5f);
		const auto hit=FirstRoadFacilityHit(model.mesh,{outside[dir],inward[dir]});CHECK(hit>.7);CHECK(hit<1.2);
		// Native road_land.h depot sprite volume is20OpenTTD height units.
		CHECK(model.mesh.bounds.max.y<=1.625f);
	}
}
TEST_CASE("W43-002 native commands publish exact facility connections without render mutation", "[.world3d-ni]") {
	AutoRestoreBackup settings(_settings_game);InfoFixture fixture;struct Cleanup{~Cleanup(){Snapshot::StopTickSnapshotSource();PoolBase::Clean(PoolType::Normal);}}cleanup;
	REQUIRE(Company::GetNumItems());auto *owner=*Company::Iterate().begin();AutoRestoreBackup company(_current_company,owner->index),local(_local_company,owner->index);AutoRestoreBackup types(owner->avail_roadtypes,RoadTypes{ROADTYPE_ROAD,ROADTYPE_TRAM});
	std::vector<TileIndex> sites;
	const auto place=[&](auto command){for(TileIndex tile:Map::Iterate())if(IsTileType(tile,TileType::Clear) && TileX(tile)>3 && TileY(tile)>3 && std::ranges::none_of(sites,[&](auto used){return std::abs(int(TileX(tile))-int(TileX(used)))<4 && std::abs(int(TileY(tile))-int(TileY(used)))<4;}) && command(DoCommandFlags{},tile).Succeeded()){REQUIRE(command(DoCommandFlag::Execute,tile).Succeeded());sites.push_back(tile);return tile;}FAIL("no native road facility site");return INVALID_TILE;};
	for(const auto type:{RoadStopType::Bus,RoadStopType::Truck})for(uint8_t gfx=0;gfx<6;++gfx)place([&](auto flags,auto tile){return Command<Commands::BuildRoadStop>::Do(flags,tile,1,1,type,gfx>=4,static_cast<DiagDirection>(gfx>=4?gfx-4:gfx),ROADTYPE_ROAD,RoadStopClassID{0},0,NEW_STATION,true);});
	for(const auto type:{RoadStopType::Bus,RoadStopType::Truck})for(uint8_t axis=0;axis<2;++axis)place([&](auto flags,auto tile){return Command<Commands::BuildRoadStop>::Do(flags,tile,1,1,type,true,static_cast<DiagDirection>(axis),ROADTYPE_TRAM,RoadStopClassID{0},0,NEW_STATION,true);});
	for(const auto type:{ROADTYPE_ROAD,ROADTYPE_TRAM})for(uint8_t dir=0;dir<4;++dir)place([&](auto flags,auto tile){return Command<Commands::BuildRoadDepot>::Do(flags,tile,type,static_cast<DiagDirection>(dir));});
	REQUIRE(sites.size()==24);REQUIRE(Snapshot::PublishAfterGameTick());const auto root=Snapshot::LatestTickSnapshot();REQUIRE(root);const auto before=InfoMapBytes();const auto money=owner->money;
	for(auto tile:sites){const auto &chunk=root->chunks->at({TileX(tile)/16,TileY(tile)/16});const auto &records=*chunk.infrastructure;const auto found=std::ranges::find_if(records,[&](const auto &r){return r.x==TileX(tile) && r.y==TileY(tile);});REQUIRE(found!=records.end());CHECK(found->road_connections==GetAnyRoadBits(tile,RoadTramType::Road).base());CHECK(found->tram_connections==GetAnyRoadBits(tile,RoadTramType::Tram).base());}
	const auto models=Frontend::BuildVoxelRoadFacilities(*root,RoadFacilityArt());REQUIRE(models);
	for(auto tile:sites){const auto key=IsRoadDepotTile(tile)?Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,tile.base()):Snapshot::CurrentSourceKey(RenderObjectCategory::Station,GetStationIndex(tile).base());const auto model=std::ranges::find(*models,key,&Frontend::FacilityModel::key);REQUIRE(model!=models->end());const auto [slope,height]=GetFoundationSlope(tile);CHECK(model->mesh.bounds.min.y==Approx(height*.25f));CHECK(model->mesh.bounds.min.x==TileX(tile));CHECK(model->mesh.bounds.max.x==TileX(tile)+1);CHECK(model->mesh.bounds.min.z==TileY(tile));CHECK(model->mesh.bounds.max.z==TileY(tile)+1);}
	CHECK(InfoMapBytes()==before);CHECK(owner->money==money);
}
TEST_CASE("W43-002 a joined rail road station is one sparse owned scene root without ghost meshes") {
	RoadFacilitySource source;source.gfx=4;source.width=3;source.length=2;source.hole=true;source.mixed=true;auto root=RoadFacilityRoot(source);const auto road=Frontend::BuildVoxelRoadFacilities(*root,RoadFacilityArt());const auto rail=Frontend::BuildVoxelRailFacilities(*root,JoinedRailArt());REQUIRE(road);REQUIRE(rail);REQUIRE(road->size()==1);REQUIRE(rail->size()==1);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,JoinedRailArt(),RoadFacilityArt());REQUIRE(scene.Update(root,false));const auto first=scene.View();REQUIRE(first.size()==1);REQUIRE(first.front().actor.geometry);const auto &mesh=*first.front().actor.geometry;
	CHECK(first.front().actor.key==RenderObjectKey{RenderObjectCategory::Station,9,17});CHECK(mesh.indices.size()==road->front().mesh.indices.size()+rail->front().mesh.indices.size());CHECK(std::isfinite(FirstRoadFacilityHit(mesh,{{14.5f,5,14.5f},{0,-1,0}})));CHECK(std::isfinite(FirstRoadFacilityHit(mesh,{{14.5f,5,18.5f},{0,-1,0}})));CHECK(std::isinf(FirstRoadFacilityHit(mesh,{{15.5f,5,15.5f},{0,-1,0}})));CHECK(std::isinf(FirstRoadFacilityHit(mesh,{{14.5f,5,17.5f},{0,-1,0}})));
	CHECK(backend.Objects()->LiveCount()==1);CHECK(backend.Meshes()->LiveCount()==1);
	auto next=std::make_shared<Snapshot::WorldSnapshot>(*root);next->revision=2;REQUIRE(scene.Update(next,false));CHECK(scene.View().front().actor.geometry==first.front().actor.geometry);CHECK(scene.View().front().object==first.front().object);
	REQUIRE(scene.Update(next,true));CHECK(scene.View().size()==1);CHECK(scene.View().front().actor.geometry==first.front().actor.geometry);CHECK(backend.Meshes()->LiveCount()==1);
	source.gfx=5;auto changed=std::make_shared<Snapshot::WorldSnapshot>(*RoadFacilityRoot(source));changed->revision=3;REQUIRE(scene.Update(changed,false));CHECK(scene.View().front().actor.geometry!=first.front().actor.geometry);CHECK(backend.Objects()->LiveCount()==1);CHECK(backend.Meshes()->LiveCount()==1);CHECK_FALSE(scene.Update(root,false));REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);
}
TEST_CASE("W43-002 road only authored scene respects visibility hover and resource lifetime") {
	RoadFacilitySource source;source.depot=true;auto root=RoadFacilityRoot(source);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,{},RoadFacilityArt());REQUIRE(scene.Update(root,false));REQUIRE(scene.View().size()==1);CHECK(scene.View().front().actor.geometry);
	const auto key=scene.View().front().actor.key;Picking::HoverRenderItem hover{key,Scene::RenderLayer::Selection,{.25f,.8f,1.f}};REQUIRE(scene.Update(root,false,hover));CHECK(backend.Objects()->LiveCount()==1);CHECK(backend.Meshes()->LiveCount()==1);
	auto hidden=std::make_shared<Snapshot::WorldSnapshot>(*root);auto prefs=std::make_shared<Snapshot::PresentationState>(*root->presentation);prefs->transparency=prefs->invisibility=1u<<uint8_t(Picking::PickTransparency::Buildings);hidden->presentation=prefs;hidden->revision=2;REQUIRE(scene.Update(hidden,false));CHECK(scene.View().empty());CHECK(backend.Objects()->LiveCount()==0);
	REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);
}
TEST_CASE("W43-002 invalid facility art and impossible native combinations are rejected") {
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/facilities/road.vox.json");REQUIRE(file);const std::string bytes{std::istreambuf_iterator<char>(file),{}};const auto valid=nlohmann::json::parse(bytes);
	for(unsigned field=0;field<6;++field){auto bad=valid;if(field==0)bad["schema_version"]=2;if(field==1)bad["colours"][0][3]=0;if(field==2)bad["colours"][0][0]=-1;if(field==3)bad["colours"].erase(7);if(field==4)bad["extra"]=1;if(field==5)bad["colours"][0][0]=1.5;CHECK_FALSE(Frontend::ReadRoadFacilityAppearance(bad.dump()));}CHECK_FALSE(Frontend::ReadRoadFacilityAppearance(std::string(65537,' ')));
	const auto art=RoadFacilityArt();for(unsigned field=0;field<4;++field){RoadFacilitySource source;if(field==0)source.gfx=6;if(field==1){source.depot=true;source.gfx=4;}if(field==2)source.mode=1;if(field==3){source.depot=true;source.mode=2;}CHECK_FALSE(Frontend::BuildVoxelRoadFacilities(*RoadFacilityRoot(source),art));}
	RoadFacilitySource other;other.type=0;const auto ignored=Frontend::BuildVoxelRoadFacilities(*RoadFacilityRoot(other),art);REQUIRE(ignored);CHECK(ignored->empty());
}
TEST_CASE("W43-008 base road tram and shared waypoints have explicit low opaque markers and open lanes") {
	const auto art=RoadFacilityArt();
	for(uint8_t axis=0;axis<2;++axis)for(uint8_t mode=0;mode<3;++mode) {
		RoadFacilitySource source;source.type=8;source.gfx=4+axis;source.mode=mode;const auto root=RoadFacilityRoot(source);const auto &s=root->chunks->at({0,0}).structures->front();CHECK(Frontend::IsVoxelRoadFacility(s));const auto models=Frontend::BuildVoxelRoadFacilities(*root,art);REQUIRE(models);REQUIRE(models->size()==1);const auto &mesh=models->front().mesh;
		CHECK(mesh.bounds.min.x==14);CHECK(mesh.bounds.max.x==15);CHECK(mesh.bounds.min.z==14);CHECK(mesh.bounds.max.z==15);CHECK(mesh.bounds.max.y>1.2f);CHECK(mesh.bounds.max.y<=1+9.f/32);REQUIRE(Scene::ValidateMeshDescriptor(mesh));
		const auto outside=axis?Vec3{14.5f,1.25f,13.9f}:Vec3{13.9f,1.25f,14.5f};const auto inward=axis?Vec3{0,0,1}:Vec3{1,0,0};CHECK(std::isinf(FirstRoadFacilityHit(mesh,{outside,inward})));const auto other=axis?Vec3{14.5f,1.25f,15.1f}:Vec3{15.1f,1.25f,14.5f};CHECK(std::isinf(FirstRoadFacilityHit(mesh,{other,{-inward.x,-inward.y,-inward.z}})));
		for(const auto &colour:mesh.colours)CHECK(colour[3]==1);
	}
}
TEST_CASE("W43-008 waypoint lane counts cross chunks without duplicated roots or filled holes") {
	const auto art=RoadFacilityArt();
	for(uint32_t count:{1u,2u,16u,64u})for(uint8_t axis=0;axis<2;++axis)for(uint8_t mode=0;mode<3;++mode) {
		RoadFacilitySource source;source.type=8;source.gfx=4+axis;source.mode=mode;source.map_size=128;source.width=axis?count:1;source.length=axis?1:count;const auto models=Frontend::BuildVoxelRoadFacilities(*RoadFacilityRoot(source),art);REQUIRE(models);REQUIRE(models->size()==1);CHECK(models->front().key==RenderObjectKey{RenderObjectCategory::Station,9,17});CHECK(models->front().mesh.bounds.max.x==14+source.width);CHECK(models->front().mesh.bounds.max.z==14+source.length);
	}
	RoadFacilitySource sparse;sparse.type=8;sparse.gfx=4;sparse.width=3;sparse.length=2;sparse.hole=true;const auto models=Frontend::BuildVoxelRoadFacilities(*RoadFacilityRoot(sparse),art);REQUIRE(models);REQUIRE(models->size()==1);CHECK(std::isinf(FirstRoadFacilityHit(models->front().mesh,{{15.5f,4,15.5f},{0,-1,0}})));
	for(uint8_t gfx=0;gfx<4;++gfx){RoadFacilitySource invalid;invalid.type=8;invalid.gfx=gfx;CHECK_FALSE(Frontend::BuildVoxelRoadFacilities(*RoadFacilityRoot(invalid),art));}
}
TEST_CASE("W43-008 native road tram shared waypoint roots retain sparse geometry through removal", "[.world3d-ni]") {
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *owner=*Company::Iterate().begin();AutoRestoreBackup company(_current_company,owner->index),local(_local_company,owner->index);AutoRestoreBackup funds(owner->money,Money{1'000'000'000});
	const auto sites=TestFixture::CreateRoadWaypointSites([](bool value,const char *why){INFO(why);REQUIRE(value);});REQUIRE(sites.size()==6);auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);const auto map=InfoMapBytes();const auto money=owner->money;
	const auto art=RoadFacilityArt();const auto models=Frontend::BuildVoxelRoadFacilities(*root,art);
	for(const auto &site:sites) {
		CAPTURE(site.mode,site.axis);
		for(const auto tile:{site.head,site.middle,site.last}) {
			REQUIRE(IsRoadWaypointTile(tile));CHECK(GetStationGfx(tile)==4+site.axis);CHECK(GetStationIndex(tile)==GetStationIndex(site.head));const auto &chunk=root->chunks->at({TileX(tile)/16,TileY(tile)/16});const auto source=std::ranges::find_if(*chunk.structures,[&](const auto &s){return s.x==TileX(tile) && s.y==TileY(tile);});REQUIRE(source!=chunk.structures->end());CHECK(source->type_id==8);CHECK(source->orientation==4+site.axis);
			const auto support=std::ranges::find_if(*chunk.infrastructure,[&](const auto &s){return s.x==TileX(tile) && s.y==TileY(tile);});REQUIRE(support!=chunk.infrastructure->end());CHECK(support->road_connections==GetAnyRoadBits(tile,RoadTramType::Road).base());CHECK(support->tram_connections==GetAnyRoadBits(tile,RoadTramType::Tram).base());
		}
	}
	REQUIRE(models);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,{},art);REQUIRE(scene.Update(root,false));
	for(const auto &site:sites){CAPTURE(site.mode,site.axis);const auto model=std::ranges::find(*models,site.key,&Frontend::FacilityModel::key);REQUIRE(model!=models->end());const auto [slope,height]=GetFoundationSlope(site.head);CHECK(model->mesh.bounds.min.y==height*.25f);CHECK(model->mesh.bounds.max.y<=height*.25f+9.f/32);const auto views=scene.View();CHECK(std::ranges::count_if(views,[&](const auto &v){return v.actor.key==site.key && v.actor.geometry;})==1);}
	CHECK(InfoMapBytes()==map);CHECK(owner->money==money);
	for(const auto &site:sites) {
		CAPTURE(site.mode,site.axis);REQUIRE(Command<Commands::RemoveFromRoadWaypoint>::Do(DoCommandFlag::Execute,site.middle,site.middle).Succeeded());REQUIRE(IsNormalRoadTile(site.middle));root=Snapshot::PublishAfterGameTick();REQUIRE(root);REQUIRE(scene.Update(root,false));const auto sparse=Frontend::BuildVoxelRoadFacilities(*root,art);REQUIRE(sparse);const auto model=std::ranges::find(*sparse,site.key,&Frontend::FacilityModel::key);REQUIRE(model!=sparse->end());CHECK(std::isinf(FirstRoadFacilityHit(model->mesh,{{TileX(site.middle)+.5f,10,TileY(site.middle)+.5f},{0,-1,0}})));
		for(const auto tile:{site.head,site.last})REQUIRE(Command<Commands::RemoveFromRoadWaypoint>::Do(DoCommandFlag::Execute,tile,tile).Succeeded());root=Snapshot::PublishAfterGameTick();REQUIRE(root);REQUIRE(scene.Update(root,false));CHECK(std::ranges::none_of(scene.View(),[&](const auto &v){return v.actor.key==site.key;}));
	}
	REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);
}
