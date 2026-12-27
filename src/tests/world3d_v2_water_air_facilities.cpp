/* OpenTTD-3D, GNU GPL version 2. */
#include "../world3d/snapshot/openttd_world_source.h"
#include "../world3d/snapshot/content_hash.h"
#include "../world3d/adapter.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../clear_map.h"
#include "../void_map.h"
#include "../water_map.h"
#include "../station_map.h"
#include "../core/backup_type.hpp"
#include "../settings_type.h"
#include "../slope_func.h"
#include "../world3d/frontend/water_air_facility_presenter.h"
#include "../world3d/picking/ray_geometry.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/frontend/water_presenter.h"
#include "../world3d/landscape/chunk_input.h"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/snapshot/tile_dirty_events.h"
#include <filesystem>
#include <fstream>
#include <chrono>
#include <thread>
#include "world3d_v2_info_fixture.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../water_cmd.h"
#include "../station_cmd.h"
#include "../waypoint_cmd.h"
#include "../landscape.h"
#include "../newgrf_airport.h"
#include "../industry_cmd.h"
#include "../industry_map.h"
#include "../tile_cmd.h"
#include "world3d_v2_water_air_sites.h"
extern const AirportSpec _origin_airport_specs[NEW_AIRPORT_OFFSET];
using namespace World3D;
namespace {
Snapshot::SourceCaptureContext WaterFacilityMap() {
	Map::Allocate(64,64);Snapshot::SourceCaptureContext context;context.revision=9;
	for(TileIndex tile:Map::Iterate()){if(IsInnerTile(tile)){MakeClear(tile,ClearGround::Grass,3);SetTileHeight(tile,4);}else MakeVoid(tile);context.generations[{RenderObjectCategory::Tile,tile.base()}]=13;}return context;
}
Frontend::WaterAirFacilityAppearance WaterAirArt() {
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/facilities/water-air.vox.json");REQUIRE(file);const std::string bytes{std::istreambuf_iterator<char>(file),{}};const auto art=Frontend::ReadWaterAirFacilityAppearance(bytes);REQUIRE(art);return art.Value();
}
double FirstWaterFacilityHit(const Scene::MeshDescriptor &mesh,const Ray3 &ray) {
	double nearest=INFINITY;for(size_t i=0;i<mesh.indices.size();i+=3)if(const auto hit=Picking::RayTriangle(ray,mesh.positions[mesh.indices[i]],mesh.positions[mesh.indices[i+1]],mesh.positions[mesh.indices[i+2]]))nearest=std::min(nearest,hit->distance);return nearest;
}
class WaterIndustrySource final:public Snapshot::WorldSource {
public:
	bool wet=true;uint32_t Width()const override{return 1;}uint32_t Height()const override{return 1;}uint64_t Revision()const override{return 1;}Snapshot::EntitySnapshot ReadEntities()const override{return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress)const override {Snapshot::ChunkSnapshot out;Snapshot::TerrainRecord tile{{RenderObjectCategory::Tile,0,13},0,0};tile.tile_class=Snapshot::TileClass::Industry;tile.base_height=4;tile.water=this->wet?Snapshot::WaterClass::Sea:Snapshot::WaterClass::Unknown;out.terrain.push_back(tile);Snapshot::InfrastructureRecord support{};support.key=tile.key;out.infrastructure.push_back(support);return out;}
};
}
TEST_CASE("W43-003 native ship depot parts publish one canonical owned root for both axes") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);
	for(uint8_t axis=0;axis<2;++axis) {
		auto context=WaterFacilityMap();const auto north=TileXY(10,10),south=axis?TileXY(10,11):TileXY(11,10);
		MakeShipDepot(north,OWNER_NONE,DepotID{2},DepotPart::North,static_cast<Axis>(axis),::WaterClass::Canal);MakeShipDepot(south,OWNER_NONE,DepotID{2},DepotPart::South,static_cast<Axis>(axis),::WaterClass::River);
		const auto chunk=Snapshot::OpenTTDWorldSource(context).ReadChunk({0,0});REQUIRE(chunk.structures.size()==2);
		constexpr uint8_t directions[2][2]{{0,2},{3,1}};
		for(uint8_t part=0;part<2;++part){const auto tile=part?south:north;const auto found=std::ranges::find_if(chunk.structures,[&](const auto &s){return s.x==TileX(tile) && s.y==TileY(tile);});REQUIRE(found!=chunk.structures.end());CHECK(found->key==RenderObjectKey{RenderObjectCategory::Tile,650,13});CHECK(found->kind==Snapshot::StructureClass::ShipDepot);CHECK(found->type_id==part);CHECK(found->orientation==directions[axis][part]);CHECK(found->footprint_x==1);CHECK(found->footprint_y==1);}
		CHECK(GetWaterClass(north)==::WaterClass::Canal);CHECK(GetWaterClass(south)==::WaterClass::River);
	}
}
TEST_CASE("W43-003 native lock parts retain their middle root and four uphill directions") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);
	constexpr uint32_t lower[4][2]{{11,10},{10,9},{9,10},{10,11}},upper[4][2]{{9,10},{10,11},{11,10},{10,9}};
	for(uint8_t dir=0;dir<4;++dir) {
		auto context=WaterFacilityMap();MakeLock(TileXY(10,10),OWNER_NONE,static_cast<DiagDirection>(dir),::WaterClass::Sea,::WaterClass::Canal,::WaterClass::River);
		const auto chunk=Snapshot::OpenTTDWorldSource(context).ReadChunk({0,0});REQUIRE(chunk.structures.size()==3);
		for(uint8_t part=0;part<3;++part){const auto x=part==0?10:part==1?lower[dir][0]:upper[dir][0],y=part==0?10:part==1?lower[dir][1]:upper[dir][1];const auto found=std::ranges::find_if(chunk.structures,[&](const auto &s){return s.x==x && s.y==y;});REQUIRE(found!=chunk.structures.end());CHECK(found->key==RenderObjectKey{RenderObjectCategory::Tile,650,13});CHECK(found->kind==Snapshot::StructureClass::Lock);CHECK(found->type_id==part);CHECK(found->orientation==dir);CHECK(found->footprint_x==1);CHECK(found->footprint_y==1);}
		CHECK(GetWaterClass(TileXY(lower[dir][0],lower[dir][1]))==::WaterClass::Sea);CHECK(GetWaterClass(TileXY(upper[dir][0],upper[dir][1]))==::WaterClass::Canal);CHECK(GetWaterClass(TileXY(10,10))==::WaterClass::River);
	}
}
TEST_CASE("W43-003 ship depot volumes span both tiles while both native entrances stay open") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);
	for(uint8_t axis=0;axis<2;++axis) {
		auto context=WaterFacilityMap();const auto north=TileXY(10,10),south=axis?TileXY(10,11):TileXY(11,10);MakeShipDepot(north,OWNER_NONE,DepotID{2},DepotPart::North,static_cast<Axis>(axis),::WaterClass::Canal);MakeShipDepot(south,OWNER_NONE,DepotID{2},DepotPart::South,static_cast<Axis>(axis),::WaterClass::Canal);
		Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &model=models->front();REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));CHECK(model.key==RenderObjectKey{RenderObjectCategory::Tile,650,13});CHECK(model.mesh.bounds.min.x==10);CHECK(model.mesh.bounds.max.x==(axis?11:12));CHECK(model.mesh.bounds.min.z==10);CHECK(model.mesh.bounds.max.z==(axis?12:11));CHECK(model.mesh.bounds.min.y==1);CHECK(model.mesh.bounds.max.y<=1.625f);
		const auto entry=axis?Vec3{10.5f,1.25f,9.9f}:Vec3{9.9f,1.25f,10.5f},inward=axis?Vec3{0,0,1}:Vec3{1,0,0};const auto exit=axis?Vec3{10.5f,1.25f,12.1f}:Vec3{12.1f,1.25f,10.5f},reverse=axis?Vec3{0,0,-1}:Vec3{-1,0,0};CHECK(std::isinf(FirstWaterFacilityHit(model.mesh,{entry,inward})));CHECK(std::isinf(FirstWaterFacilityHit(model.mesh,{exit,reverse})));CHECK(std::isfinite(FirstWaterFacilityHit(model.mesh,{{10.5f,3,10.5f},{0,-1,0}})));for(const auto &colour:model.mesh.colours)CHECK(colour[3]==1);
	}
}
TEST_CASE("W43-003 lock walls follow native three part slope without covering the water channel") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);constexpr uint8_t slopes[]{12,6,3,9};
	for(uint8_t dir=0;dir<4;++dir) {
		auto context=WaterFacilityMap();const auto middle=TileXY(10,10),upper=middle+TileOffsByDiagDir(static_cast<DiagDirection>(dir));
		for(unsigned y=0;y<2;++y)for(unsigned x=0;x<2;++x)SetTileHeight(TileXY(TileX(upper)+x,TileY(upper)+y),5);
		REQUIRE(GetTileSlope(middle)==slopes[dir]);REQUIRE(GetInclinedSlopeDirection(GetTileSlope(middle))==static_cast<DiagDirection>(dir));MakeLock(middle,OWNER_NONE,static_cast<DiagDirection>(dir),::WaterClass::Canal,::WaterClass::Canal,::WaterClass::Canal);
		Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &model=models->front();REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));CHECK(model.key==RenderObjectKey{RenderObjectCategory::Tile,650,13});CHECK(model.mesh.bounds.min.y==1);CHECK(model.mesh.bounds.max.y==1.5625f);
		CHECK(model.mesh.bounds.min.x==(dir%2?10:9));CHECK(model.mesh.bounds.max.x==(dir%2?11:12));CHECK(model.mesh.bounds.min.z==(dir%2?9:10));CHECK(model.mesh.bounds.max.z==(dir%2?12:11));CHECK(std::isinf(FirstWaterFacilityHit(model.mesh,{{10.5f,3,10.5f},{0,-1,0}})));
		const auto bank=dir%2?Vec3{10.03125f,3,10.5f}:Vec3{10.5f,3,10.03125f};CHECK(FirstWaterFacilityHit(model.mesh,{bank,{0,-1,0}})==Approx(1.6875));
	}
}
TEST_CASE("W43-003 lock canal water keeps native lower middle upper levels and real beds") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/m1/water.vox.json");REQUIRE(file);const std::string bytes{std::istreambuf_iterator<char>(file),{}};const auto art=Frontend::ReadWaterAppearance(bytes);REQUIRE(art);
	for(uint8_t dir=0;dir<4;++dir) {
		auto context=WaterFacilityMap();const auto middle=TileXY(10,10);const auto delta=TileOffsByDiagDir(static_cast<DiagDirection>(dir));const auto upper=middle+delta,lower=middle-delta;
		for(unsigned y=0;y<2;++y)for(unsigned x=0;x<2;++x)SetTileHeight(TileXY(TileX(upper)+x,TileY(upper)+y),5);
		MakeLock(middle,OWNER_NONE,static_cast<DiagDirection>(dir),::WaterClass::Canal,::WaterClass::Canal,::WaterClass::Canal);Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);const auto input=Landscape::AssembleLandscapeChunk(root,{0,0});REQUIRE(input);
		const auto water=Frontend::BuildVoxelWater(*input,art.Value());REQUIRE(water);CHECK(std::ranges::count_if(water->faces,[](const auto &f){return !f.wall;})==6);const auto mesh=Landscape::TerrainDescriptor(*water);REQUIRE(mesh);
		CHECK(FirstWaterFacilityHit(*mesh,{{10.5f,3,10.5f},{0,-1,0}})==Approx(1.875));CHECK(FirstWaterFacilityHit(*mesh,{{TileX(lower)+.5f,3,TileY(lower)+.5f},{0,-1,0}})==Approx(2.0));CHECK(FirstWaterFacilityHit(*mesh,{{TileX(upper)+.5f,3,TileY(upper)+.5f},{0,-1,0}})==Approx(1.75));CHECK(mesh->bounds.min.y==.75f);
		const auto terrain=Landscape::BuildTerrain(input->Terrain(),{0,0},64,64,input->Foundations());REQUIRE(terrain);const auto masked=Frontend::MaskWetTerrain(*input,*terrain);REQUIRE(masked);
		for(const auto &face:masked->faces)if(face.owner.authoritative_id==middle.base() || face.owner.authoritative_id==lower.base() || face.owner.authoritative_id==upper.base())CHECK(face.wall);
	}
}
TEST_CASE("W43-003 removing a lock restores river water despite unchanged terrain records") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/m1/water.vox.json");REQUIRE(file);const std::string bytes{std::istreambuf_iterator<char>(file),{}};const auto art=Frontend::ReadWaterAppearance(bytes);REQUIRE(art);
	auto context=WaterFacilityMap();const auto middle=TileXY(10,10),upper=TileXY(9,10),lower=TileXY(11,10);for(unsigned y=0;y<2;++y)for(unsigned x=0;x<2;++x)SetTileHeight(TileXY(9+x,10+y),5);MakeLock(middle,OWNER_NONE,DiagDirection::NE,::WaterClass::River,::WaterClass::River,::WaterClass::River);
	Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({640,640,640,640}));
	Landscape::TerrainPainter paint=[](const auto &input,const auto &raw,uint8_t){return Frontend::MaskWetTerrain(input,raw);};Landscape::WaterPainter wet{[water=art.Value()](const auto &input){return Frontend::BuildVoxelWater(input,water);},Frontend::VoxelWaterMaterial()};Landscape::LandscapeScene scene(backend,root,256,paint,wet);
	const CameraDomain domain{{{0,0,0},{64,4,64}},1};auto state=InitialCameraState(domain);REQUIRE(state);state->target={10,1,10};state->distance=12;const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);
	const auto settle=[&](const auto &current){const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);for(;;){REQUIRE(scene.Update(current,*camera));const auto stats=scene.Statistics();if(stats.render_batches && stats.ready_batches==stats.render_batches && !stats.pending_jobs)return;REQUIRE(std::chrono::steady_clock::now()<deadline);std::this_thread::sleep_for(std::chrono::milliseconds(1));}};
	const auto colour=[&](const Landscape::TerrainMesh &mesh)->std::array<uint8_t,4>{for(size_t face=0;face<mesh.faces.size();++face)if(mesh.faces[face].owner.authoritative_id==650 && !mesh.faces[face].wall)return mesh.vertices[mesh.indices[face*3]].tint;FAIL("native middle water surface missing");return {};};
	const auto displayed=[&]()->std::shared_ptr<const Landscape::TerrainMesh>{for(const auto &view:scene.View())if(view.geometry[1] && std::ranges::any_of(view.geometry[1]->faces,[](const auto &face){return face.owner.authoritative_id==650;}))return view.geometry[1];FAIL("water scene batch missing");return {};};
	settle(root);const auto before=displayed();REQUIRE(before);const auto stats=scene.Statistics();for(auto tile:{middle,upper,lower})MakeRiver(tile,0);
	Snapshot::TileDirtyEvents dirty;dirty.Mark({8,8,6,6},64,64);auto changed=builder.BuildAfterTick(source,dirty.Drain(),{},{},13);REQUIRE(changed);CHECK(changed->chunks->at({0,0}).terrain==root->chunks->at({0,0}).terrain);CHECK(changed->chunks->at({0,0}).structures!=root->chunks->at({0,0}).structures);
	const auto input=Landscape::AssembleLandscapeChunk(changed,{0,0});REQUIRE(input);const auto expected=Frontend::BuildVoxelWater(*input,art.Value());REQUIRE(expected);CHECK(colour(*before)!=colour(*expected));settle(changed);const auto after=displayed();REQUIRE(after);CHECK(colour(*after)==colour(*expected));CHECK(scene.Statistics().component_uploads[1]==stats.component_uploads[1]+1);CHECK(scene.Statistics().component_uploads[0]==stats.component_uploads[0]);CHECK(scene.Statistics().component_uploads[2]==stats.component_uploads[2]);CHECK(scene.Statistics().component_uploads[3]==stats.component_uploads[3]);REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);
}
TEST_CASE("W43-003 docks retain dry shores wet piers and one exact sparse station mesh") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);constexpr uint8_t slopes[]{3,9,12,6};
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/m1/water.vox.json");REQUIRE(file);const std::string bytes{std::istreambuf_iterator<char>(file),{}};const auto art=Frontend::ReadWaterAppearance(bytes);REQUIRE(art);
	for(uint8_t dir=0;dir<4;++dir) {
		auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;const auto land=TileXY(10,10),wet=land+TileOffsByDiagDir(static_cast<DiagDirection>(dir)),high=land-TileOffsByDiagDir(static_cast<DiagDirection>(dir));
		for(unsigned y=0;y<2;++y)for(unsigned x=0;x<2;++x)SetTileHeight(TileXY(TileX(high)+x,TileY(high)+y),5);REQUIRE(GetTileSlope(land)==slopes[dir]);REQUIRE(GetTileSlope(wet)==SLOPE_FLAT);MakeDock(land,OWNER_NONE,StationID{9},static_cast<DiagDirection>(dir),::WaterClass::River);
		Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto input=Landscape::AssembleLandscapeChunk(root,{0,0});REQUIRE(input);const auto water=Frontend::BuildVoxelWater(*input,art.Value());REQUIRE(water);CHECK(std::ranges::count_if(water->faces,[](const auto &f){return !f.wall;})==2);for(const auto &f:water->faces)CHECK(f.owner.authoritative_id==wet.base());
		const auto terrain=Landscape::BuildTerrain(input->Terrain(),{0,0},64,64,input->Foundations());REQUIRE(terrain);const auto masked=Frontend::MaskWetTerrain(*input,*terrain);REQUIRE(masked);CHECK(std::ranges::count_if(masked->faces,[&](const auto &f){return !f.wall && f.owner.authoritative_id==land.base();})==2);CHECK(std::ranges::none_of(masked->faces,[&](const auto &f){return !f.wall && f.owner.authoritative_id==wet.base();}));
		const auto &records=*root->chunks->at({0,0}).structures;REQUIRE(records.size()==2);for(const auto &s:records){CHECK(s.key==RenderObjectKey{RenderObjectCategory::Station,9,17});CHECK(s.type_id==5);CHECK(s.orientation==(s.x==10 && s.y==10?dir:4+(dir&1)));}
		const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &model=models->front();CHECK(model.key==RenderObjectKey{RenderObjectCategory::Station,9,17});REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));CHECK(model.mesh.bounds.max.y==1.25f);CHECK(FirstWaterFacilityHit(model.mesh,{{TileX(wet)+.5f,3,TileY(wet)+.5f},{0,-1,0}})==Approx(1.75));const auto beside=dir%2?Vec3{TileX(wet)+.125f,3,TileY(wet)+.5f}:Vec3{TileX(wet)+.5f,3,TileY(wet)+.125f};CHECK(std::isinf(FirstWaterFacilityHit(model.mesh,{beside,{0,-1,0}})));
	}
}
TEST_CASE("W44 dock deck reaches the raised shore and retains authored thickness") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;
	const auto land=TileXY(10,10),wet=land+TileOffsByDiagDir(DiagDirection::NE),high=land-TileOffsByDiagDir(DiagDirection::NE);
	for(unsigned y=0;y<2;++y)for(unsigned x=0;x<2;++x)SetTileHeight(TileXY(TileX(high)+x,TileY(high)+y),5);
	REQUIRE(GetTileSlope(land)==3);MakeDock(land,OWNER_NONE,StationID{9},DiagDirection::NE,::WaterClass::River);
	CHECK_FALSE(World3D::OpenTTDMapAdapter{}.Read(TileX(land),TileY(land)).has_foundation); // It stands on piles, not on a levelled block.
	Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);
	const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &mesh=models->front().mesh;
	CHECK(mesh.bounds.max.y==1.25f);
	CHECK(FirstWaterFacilityHit(mesh,{{10.99f,10,10.5f},{0,-1,0}})==Approx(8.75f));
	CHECK(FirstWaterFacilityHit(mesh,{{TileX(wet)+.5f,10,TileY(wet)+.5f},{0,-1,0}})==Approx(8.75f));
	CHECK(std::ranges::any_of(mesh.positions,[](auto p){return p.y==1.25f-2.f/32;}));
}
TEST_CASE("W43-003 buoys stay small solid markers surrounded by native water") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/m1/water.vox.json");REQUIRE(file);const std::string bytes{std::istreambuf_iterator<char>(file),{}};const auto water_art=Frontend::ReadWaterAppearance(bytes);REQUIRE(water_art);
	for(const auto kind:{::WaterClass::Sea,::WaterClass::Canal,::WaterClass::River}) {
		auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;MakeBuoy(TileXY(10,10),StationID{9},kind);Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto input=Landscape::AssembleLandscapeChunk(root,{0,0});REQUIRE(input);const auto water=Frontend::BuildVoxelWater(*input,water_art.Value());REQUIRE(water);CHECK(std::ranges::count_if(water->faces,[](const auto &f){return !f.wall;})==2);const auto surface=Landscape::TerrainDescriptor(*water);REQUIRE(surface);CHECK(surface->bounds.min.y==.75f);CHECK(surface->bounds.max.y==1);
		const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &model=models->front();CHECK(model.key==RenderObjectKey{RenderObjectCategory::Station,9,17});REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));CHECK(model.mesh.bounds.max.x-model.mesh.bounds.min.x<=.375f);CHECK(model.mesh.bounds.max.z-model.mesh.bounds.min.z<=.375f);CHECK(model.mesh.bounds.min.y==1);CHECK(model.mesh.bounds.max.y>1);CHECK(model.mesh.bounds.max.y<=1+5.f/32);CHECK(model.mesh.bounds.max.y<1+8.f/32-2.f/32);CHECK(std::isfinite(FirstWaterFacilityHit(model.mesh,{{10.5f,3,10.5f},{0,-1,0}})));CHECK(std::isinf(FirstWaterFacilityHit(model.mesh,{{10.125f,3,10.125f},{0,-1,0}})));for(const auto &colour:model.mesh.colours)CHECK(colour[3]==1);
	}
}
TEST_CASE("W43-003 owned water facility scene survives chunk seams and rejects stale updates") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;MakeBuoy(TileXY(10,10),StationID{9},::WaterClass::Sea);MakeShipDepot(TileXY(15,15),OWNER_NONE,DepotID{2},DepotPart::North,Axis::X,::WaterClass::Canal);MakeShipDepot(TileXY(16,15),OWNER_NONE,DepotID{2},DepotPart::South,Axis::X,::WaterClass::Canal);
	Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,{},{},WaterAirArt());REQUIRE(scene.Update(root,false));const auto first=scene.View();REQUIRE(first.size()==2);
	for(const auto &view:first){REQUIRE(view.actor.geometry);REQUIRE(Scene::ValidateMeshDescriptor(*view.actor.geometry));CHECK(view.actor.transparency==Picking::PickTransparency::Buildings);}CHECK(backend.Objects()->LiveCount()==2);CHECK(backend.Meshes()->LiveCount()==2);const auto depot=std::ranges::find_if(first,[](const auto &v){return v.actor.key.category==RenderObjectCategory::Tile;});REQUIRE(depot!=first.end());CHECK(depot->actor.geometry->bounds.min.x==15);CHECK(depot->actor.geometry->bounds.max.x==17);
	auto next=std::make_shared<Snapshot::WorldSnapshot>(*root);next->revision=root->revision+1;REQUIRE(scene.Update(next,false));for(const auto &view:scene.View()){const auto original=std::ranges::find_if(first,[&](const auto &v){return v.actor.key==view.actor.key;});REQUIRE(original!=first.end());CHECK(view.object==original->object);CHECK(view.actor.geometry==original->actor.geometry);}REQUIRE(scene.Update(next,true));CHECK(scene.View().size()==2);CHECK(backend.Meshes()->LiveCount()==2);
	auto hidden=std::make_shared<Snapshot::WorldSnapshot>(*next);auto prefs=std::make_shared<Snapshot::PresentationState>(*root->presentation);prefs->transparency=prefs->invisibility=1u<<uint8_t(Picking::PickTransparency::Buildings);hidden->presentation=prefs;hidden->revision++;REQUIRE(scene.Update(hidden,false));CHECK(scene.View().empty());CHECK(backend.Objects()->LiveCount()==0);CHECK_FALSE(scene.Update(root,false));REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);
}
TEST_CASE("W43-003 native water commands publish authored parts without render mutation", "[.world3d-ni]") {
	AutoRestoreBackup settings(_settings_game);InfoFixture fixture;struct Cleanup{~Cleanup(){Snapshot::StopTickSnapshotSource();PoolBase::Clean(PoolType::Normal);}}cleanup;
	REQUIRE(Company::GetNumItems());auto *owner=*Company::Iterate().begin();AutoRestoreBackup company(_current_company,owner->index),local(_local_company,owner->index);std::vector<TileIndex> sites;std::vector<RenderObjectKey> keys;
	const auto place=[&](auto eligible,auto command){for(TileIndex tile:Map::Iterate())if(TileX(tile)>4 && TileY(tile)>4 && TileX(tile)+4<Map::MaxX() && TileY(tile)+4<Map::MaxY() && std::ranges::none_of(sites,[&](auto used){return std::abs(int(TileX(tile))-int(TileX(used)))<5 && std::abs(int(TileY(tile))-int(TileY(used)))<5;}) && eligible(tile) && command(DoCommandFlags{},tile).Succeeded()){REQUIRE(command(DoCommandFlag::Execute,tile).Succeeded());sites.push_back(tile);return tile;}FAIL("no native water facility command-valid site");return INVALID_TILE;};
	for(uint8_t axis=0;axis<2;++axis){const auto tile=place([](auto){return true;},[&](auto flags,auto tile){return Command<Commands::BuildShipDepot>::Do(flags,tile,static_cast<Axis>(axis));});keys.push_back(Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,GetShipDepotNorthTile(tile).base()));}
	const auto buoy=place([](auto){return true;},[](auto flags,auto tile){return Command<Commands::BuildBuoy>::Do(flags,tile);});keys.push_back(Snapshot::CurrentSourceKey(RenderObjectCategory::Station,GetStationIndex(buoy).base()));
	for(uint8_t dir=0;dir<4;++dir){const auto tile=place([&](auto tile){const auto slope=GetInclinedSlopeDirection(GetTileSlope(tile));return slope!=DiagDirection::Invalid && to_underlying(ReverseDiagDir(slope))==dir;},[](auto flags,auto tile){return Command<Commands::BuildDock>::Do(flags,tile,NEW_STATION,true);});REQUIRE(to_underlying(GetDockDirection(tile))==dir);keys.push_back(Snapshot::CurrentSourceKey(RenderObjectCategory::Station,GetStationIndex(tile).base()));}
	for(uint8_t dir=0;dir<4;++dir){const auto tile=place([&](auto tile){return to_underlying(GetInclinedSlopeDirection(GetTileSlope(tile)))==dir;},[](auto flags,auto tile){return Command<Commands::BuildLock>::Do(flags,tile);});REQUIRE(to_underlying(GetLockDirection(tile))==dir);keys.push_back(Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,tile.base()));}
	REQUIRE(sites.size()==11);REQUIRE(Snapshot::PublishAfterGameTick());const auto root=Snapshot::LatestTickSnapshot();REQUIRE(root);const auto before=InfoMapBytes();const auto money=owner->money;const auto art=WaterAirArt();const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,art);REQUIRE(models);
	for(size_t i=0;i<sites.size();++i){const auto tile=sites[i];const auto model=std::ranges::find(*models,keys[i],&Frontend::FacilityModel::key);REQUIRE(model!=models->end());REQUIRE(Scene::ValidateMeshDescriptor(model->mesh));const auto &chunk=root->chunks->at({TileX(tile)/16,TileY(tile)/16});const auto count=std::ranges::count(*chunk.structures,keys[i],&Snapshot::StructureRecord::key);CHECK(count>0);}
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,{},{},art);REQUIRE(scene.Update(root,false));CHECK(scene.View().size()==models->size());for(const auto &view:scene.View())CHECK(view.actor.geometry);CHECK(InfoMapBytes()==before);CHECK(owner->money==money);REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);
}
TEST_CASE("W43-003 heliport keeps native rooftop height and owned station identity") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;MakeAirport(TileXY(10,10),OWNER_NONE,StationID{9},44,::WaterClass::Invalid);
	Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto &records=*root->chunks->at({0,0}).structures;REQUIRE(records.size()==1);CHECK(records.front().kind==Snapshot::StructureClass::Airport);CHECK(records.front().type_id==1);CHECK(records.front().orientation==44);
	const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &model=models->front();CHECK(model.key==RenderObjectKey{RenderObjectCategory::Station,9,17});REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));CHECK(model.mesh.bounds.min.x==10);CHECK(model.mesh.bounds.max.x==11);CHECK(model.mesh.bounds.min.z==10);CHECK(model.mesh.bounds.max.z==11);CHECK(model.mesh.bounds.min.y==1);CHECK(model.mesh.bounds.max.y==2.875f);CHECK(FirstWaterFacilityHit(model.mesh,{{10.5f,5,10.5f},{0,-1,0}})==Approx(2.125));CHECK(model.mesh.positions.size()>36);for(const auto &colour:model.mesh.colours)CHECK(colour[3]==1);
}
TEST_CASE("W43-003 heliport stands on the native leveled foundation not low terrain") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;SetTileHeight(TileXY(10,10),5);MakeAirport(TileXY(10,10),OWNER_NONE,StationID{9},44,::WaterClass::Invalid);const auto [slope,height]=GetFoundationSlope(TileXY(10,10));REQUIRE(slope==SLOPE_FLAT);REQUIRE(height==5);
	Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);CHECK(models->front().key==RenderObjectKey{RenderObjectCategory::Station,9,17});CHECK(models->front().mesh.bounds.min.y==1.25f);CHECK(models->front().mesh.bounds.max.y==3.125f);
}
TEST_CASE("W43-003 both native base airport hangars leave their SE approach open") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);
	for(uint8_t gfx:{24,43}){auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;MakeAirport(TileXY(10,10),OWNER_NONE,StationID{9},gfx,::WaterClass::Invalid);Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &model=models->front();CHECK(model.key==RenderObjectKey{RenderObjectCategory::Station,9,17});REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));CHECK(model.mesh.bounds.min.x==10);CHECK(model.mesh.bounds.max.x==11);CHECK(model.mesh.bounds.min.z==10);CHECK(model.mesh.bounds.max.z==11);CHECK(model.mesh.bounds.min.y==1);CHECK(model.mesh.bounds.max.y==1.875f);const auto entry=FirstWaterFacilityHit(model.mesh,{{10.5f,1.375f,11.1f},{0,0,-1}});CHECK(entry>.9);CHECK(entry<1.2);CHECK(std::isfinite(FirstWaterFacilityHit(model.mesh,{{10.5f,3,10.5f},{0,-1,0}})));for(const auto &colour:model.mesh.colours)CHECK(colour[3]==1);}
}
TEST_CASE("W43-003 base airport surface tiles have owned floors markings and native fence edges") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);
	for(uint8_t gfx:{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,29,30,36,37,38,40,41,42,45,46,48,49,50,56,57,58,59,60,62,65,70,71,72}) {
		auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;MakeAirport(TileXY(10,10),OWNER_NONE,StationID{9},gfx,::WaterClass::Invalid);Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &model=models->front();CHECK(model.key==RenderObjectKey{RenderObjectCategory::Station,9,17});REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));CHECK(model.mesh.bounds.min.x==10);CHECK(model.mesh.bounds.max.x==11);CHECK(model.mesh.bounds.min.z==10);CHECK(model.mesh.bounds.max.z==11);CHECK(model.mesh.bounds.min.y==1);CHECK(model.mesh.bounds.max.y<=1.1875f);
		if(gfx==0 || gfx==29)CHECK(model.mesh.bounds.max.y==1.015625f);
		if(gfx==1){CHECK(FirstWaterFacilityHit(model.mesh,{{10.5f,3,10.015625f},{0,-1,0}})==Approx(1.8125));CHECK(FirstWaterFacilityHit(model.mesh,{{10.5f,3,10.5f},{0,-1,0}})==Approx(1.984375));}
		if(gfx==2)CHECK(FirstWaterFacilityHit(model.mesh,{{10.984375f,3,10.5f},{0,-1,0}})==Approx(1.8125));
		if(gfx==40 || gfx==45){CHECK(FirstWaterFacilityHit(model.mesh,{{10.5625f,3,10.5f},{0,-1,0}})==Approx(1.96875));CHECK(FirstWaterFacilityHit(model.mesh,{{10.5625f,3,10.25f},{0,-1,0}})==Approx(1.984375));}
		for(const auto &colour:model.mesh.colours)CHECK(colour[3]==1);
	}
}
TEST_CASE("W43-003 airport terminal families use distinct closed bodies roofs and window bands") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);
	for(const auto &[gfx,top]:std::array<std::pair<uint8_t,float>,7>{{{19,2.25f},{21,1.9375f},{22,2.09375f},{23,2.25f},{33,1.5f},{34,1.375f},{35,1.9375f}}}) {
		auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;MakeAirport(TileXY(10,10),OWNER_NONE,StationID{9},gfx,::WaterClass::Invalid);Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &model=models->front();CHECK(model.key==RenderObjectKey{RenderObjectCategory::Station,9,17});REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));CHECK(model.mesh.bounds.min.x==10);CHECK(model.mesh.bounds.max.x==11);CHECK(model.mesh.bounds.min.z==10);CHECK(model.mesh.bounds.max.z==11);CHECK(model.mesh.bounds.min.y==1);CHECK(model.mesh.bounds.max.y==top);CHECK(model.mesh.positions.size()>108);CHECK(std::isfinite(FirstWaterFacilityHit(model.mesh,{{10.5f,5,10.5f},{0,-1,0}})));for(const auto &colour:model.mesh.colours)CHECK(colour[3]==1);
	}
}
TEST_CASE("W43-003 airport control towers and low offices keep native envelope and perimeter") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);
	for(uint8_t gfx:{20,47,63,64,69}){auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;MakeAirport(TileXY(10,10),OWNER_NONE,StationID{9},gfx,::WaterClass::Invalid);Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &mesh=models->front().mesh;REQUIRE(Scene::ValidateMeshDescriptor(mesh));CHECK(mesh.bounds.min.y==1);CHECK(mesh.bounds.max.y==(gfx==20 || gfx==47?2.875f:1.5f));CHECK(mesh.bounds.min.x==10);CHECK(mesh.bounds.max.x==11);CHECK(mesh.bounds.min.z==10);CHECK(mesh.bounds.max.z==11);if(gfx==20)CHECK(FirstWaterFacilityHit(mesh,{{10.984375f,3,10.5f},{0,-1,0}})==Approx(1.8125));if(gfx==63 || gfx==64)CHECK(FirstWaterFacilityHit(mesh,{{10.5f,3,10.015625f},{0,-1,0}})==Approx(1.8125));}
}
TEST_CASE("W43-003 airport radar transmitter and windsock are bounded opaque equipment") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);
	for(uint8_t gfx:{31,32,39,51,52,73}){auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;MakeAirport(TileXY(10,10),OWNER_NONE,StationID{9},gfx,::WaterClass::Invalid);Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &mesh=models->front().mesh;REQUIRE(Scene::ValidateMeshDescriptor(mesh));CHECK(mesh.bounds.min.y==1);CHECK(mesh.bounds.max.y==(gfx==32?3.1875f:gfx==39 || gfx==73?1.625f:1.25f));CHECK(mesh.bounds.min.x==10);CHECK(mesh.bounds.max.x==11);CHECK(mesh.bounds.min.z==10);CHECK(mesh.bounds.max.z==11);CHECK(mesh.positions.size()>108);if(gfx==31 || gfx==51)CHECK(FirstWaterFacilityHit(mesh,{{10.984375f,3,10.5f},{0,-1,0}})==Approx(1.8125));else CHECK(FirstWaterFacilityHit(mesh,{{10.015625f,3,10.5f},{0,-1,0}})==Approx(1.8125));for(const auto &colour:mesh.colours)CHECK(colour[3]==1);}
}
TEST_CASE("W43-003 ground helipad markings keep native contact height despite sprite offsets") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);
	for(uint8_t gfx:{53,54,55,61,66,67,68}){auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;MakeAirport(TileXY(10,10),OWNER_NONE,StationID{9},gfx,::WaterClass::Invalid);Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &mesh=models->front().mesh;REQUIRE(Scene::ValidateMeshDescriptor(mesh));CHECK(mesh.bounds.min.y==1);CHECK(mesh.bounds.max.y==(gfx==55?1.03125f:1.1875f));CHECK(mesh.bounds.min.x==10);CHECK(mesh.bounds.max.x==11);CHECK(mesh.bounds.min.z==10);CHECK(mesh.bounds.max.z==11);CHECK(FirstWaterFacilityHit(mesh,{{10.5f,3,10.5f},{0,-1,0}})==Approx(1.96875));if(gfx==53)CHECK(FirstWaterFacilityHit(mesh,{{10.984375f,3,10.5f},{0,-1,0}})==Approx(1.8125));if(gfx==61)CHECK(FirstWaterFacilityHit(mesh,{{10.015625f,3,10.5f},{0,-1,0}})==Approx(1.8125));}
}
TEST_CASE("W43-003 airport jetways and passenger pier retain sparse native cabin positions") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);constexpr std::array<Vec3,4> cabins{{{10.53125f,3,10.78125f},{10.21875f,3,10.53125f},{10.28125f,3,10.21875f},{10.4375f,3,10.59375f}}};
	for(uint8_t gfx=25;gfx<=28;++gfx){auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;MakeAirport(TileXY(10,10),OWNER_NONE,StationID{9},gfx,::WaterClass::Invalid);Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &mesh=models->front().mesh;REQUIRE(Scene::ValidateMeshDescriptor(mesh));CHECK(mesh.bounds.min.y==1);CHECK(mesh.bounds.max.y==1.4375f);CHECK(mesh.bounds.min.x==10);CHECK(mesh.bounds.max.x==11);CHECK(mesh.bounds.min.z==10);CHECK(mesh.bounds.max.z==11);CHECK(FirstWaterFacilityHit(mesh,{cabins[gfx-25],{0,-1,0}})==Approx(1.5625));CHECK(FirstWaterFacilityHit(mesh,{{10.9375f,3,10.5f},{0,-1,0}})==Approx(1.984375));if(gfx==25)CHECK(FirstWaterFacilityHit(mesh,{{10.5f,3,10.015625f},{0,-1,0}})==Approx(1.8125));}
}
TEST_CASE("W43-003 all nine native base layouts publish exact per tile gfx and one owned scene root") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);constexpr unsigned widths[]{4,6,1,6,7,5,2,9,4},heights[]{3,6,1,6,7,4,2,11,2};
	for(unsigned type=0;type<9;++type) {
		const auto &spec=_origin_airport_specs[type];REQUIRE(spec.enabled);REQUIRE(spec.size_x==widths[type]);REQUIRE(spec.size_y==heights[type]);REQUIRE(spec.layouts.size()==1);const auto &tiles=spec.layouts.front().tiles;REQUIRE_FALSE(tiles.empty());
		auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;for(const auto &part:tiles)MakeAirport(TileXY(14,14)+ToTileIndexDiff(part.ti),OWNER_NONE,StationID{9},part.gfx,::WaterClass::Invalid);Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);
		size_t copied=0;for(const auto &[address,chunk]:*root->chunks)for(const auto &s:*chunk.structures)if(s.x/16==address.x && s.y/16==address.y){++copied;CHECK(s.key==RenderObjectKey{RenderObjectCategory::Station,9,17});CHECK(s.kind==Snapshot::StructureClass::Airport);CHECK(s.footprint_x==1);CHECK(s.footprint_y==1);const auto part=std::ranges::find_if(tiles,[&](const auto &v){return int(s.x)==14+v.ti.x && int(s.y)==14+v.ti.y;});REQUIRE(part!=tiles.end());CHECK(s.orientation==part->gfx);}
		CHECK(copied==tiles.size());const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);REQUIRE(models->size()==1);const auto &model=models->front();REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));CHECK(model.mesh.bounds.min.x==14);CHECK(model.mesh.bounds.max.x==14+widths[type]);CHECK(model.mesh.bounds.min.z==14);CHECK(model.mesh.bounds.max.z==14+heights[type]);
		Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,{},{},WaterAirArt());REQUIRE(scene.Update(root,false));REQUIRE(scene.View().size()==1);CHECK(scene.View().front().actor.geometry);CHECK(scene.View().front().actor.key==RenderObjectKey{RenderObjectCategory::Station,9,17});CHECK(scene.View().front().actor.geometry->indices.size()==model.mesh.indices.size());CHECK(backend.Meshes()->LiveCount()==1);REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);
	}
}
TEST_CASE("W43-003 water bearing industry keeps sea and bed while dry industry stays dry") {
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/m1/water.vox.json");REQUIRE(file);const std::string bytes{std::istreambuf_iterator<char>(file),{}};const auto art=Frontend::ReadWaterAppearance(bytes);REQUIRE(art);
	for(bool wet:{false,true}){WaterIndustrySource source;source.wet=wet;Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto original=root->chunks->at({0,0}).terrain;const auto input=Landscape::AssembleLandscapeChunk(root,{0,0});REQUIRE(input);const auto water=Frontend::BuildVoxelWater(*input,art.Value());REQUIRE(water);CHECK(std::ranges::count_if(water->faces,[](const auto &f){return !f.wall;})==(wet?2:0));if(wet){const auto mesh=Landscape::TerrainDescriptor(*water);REQUIRE(mesh);CHECK(mesh->bounds.min.y==.75f);CHECK(mesh->bounds.max.y==1);}const auto terrain=Landscape::BuildTerrain(input->Terrain(),{0,0},1,1,input->Foundations());REQUIRE(terrain);const auto masked=Frontend::MaskWetTerrain(*input,*terrain);REQUIRE(masked);CHECK(std::ranges::count_if(masked->faces,[](const auto &f){return !f.wall;})==(wet?0:2));CHECK(root->chunks->at({0,0}).terrain==original);CHECK(original->front().tile_class==Snapshot::TileClass::Industry);}
}
TEST_CASE("W43-003 oilrig transport deck preserves native water footprint landing height and industry visibility") {
	AutoRestoreBackup edges(_settings_game.construction.freeform_edges,false);auto context=WaterFacilityMap();context.generations[{RenderObjectCategory::Station,9}]=17;MakeOilrig(TileXY(10,10),StationID{9},::WaterClass::Sea);Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},13);REQUIRE(root);const auto &records=*root->chunks->at({0,0}).structures;REQUIRE(records.size()==1);CHECK(records.front().type_id==4);CHECK(records.front().footprint_x==1);CHECK(records.front().footprint_y==1);
	const auto art=WaterAirArt();const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,art);REQUIRE(models);REQUIRE(models->size()==1);const auto &model=models->front();REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));CHECK(model.key==RenderObjectKey{RenderObjectCategory::Station,9,17});CHECK(model.mesh.bounds.min.x==11);CHECK(model.mesh.bounds.max.x==12);CHECK(model.mesh.bounds.min.z==10);CHECK(model.mesh.bounds.max.z==11);CHECK(model.mesh.bounds.min.y==1);CHECK(model.mesh.bounds.max.y==2.6875f);CHECK(FirstWaterFacilityHit(model.mesh,{{11.4375f,3,10.5625f},{0,-1,0}})==Approx(.3125));CHECK(FirstWaterFacilityHit(model.mesh,{{11.9375f,3,10.5625f},{0,-1,0}})==Approx(.3125));CHECK(std::isinf(FirstWaterFacilityHit(model.mesh,{{10.5f,3,10.5f},{0,-1,0}})));
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,{},{},art);REQUIRE(scene.Update(root,false));REQUIRE(scene.View().size()==1);CHECK(scene.View().front().actor.transparency==Picking::PickTransparency::Industries);auto hidden=std::make_shared<Snapshot::WorldSnapshot>(*root);auto prefs=std::make_shared<Snapshot::PresentationState>(*root->presentation);prefs->transparency=prefs->invisibility=1u<<uint8_t(Picking::PickTransparency::Buildings);hidden->presentation=prefs;hidden->revision++;REQUIRE(scene.Update(hidden,false));CHECK(scene.View().size()==1);auto next=std::make_shared<Snapshot::WorldSnapshot>(*hidden);auto industry=std::make_shared<Snapshot::PresentationState>(*prefs);industry->transparency=industry->invisibility=1u<<uint8_t(Picking::PickTransparency::Industries);next->presentation=industry;next->revision++;REQUIRE(scene.Update(next,false));CHECK(scene.View().empty());REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);
}
TEST_CASE("W43-003 nine actual native airport commands publish owned layout roots without render mutation", "[.world3d-ni]") {
	AutoRestoreBackup settings(_settings_game);InfoFixture fixture;struct Cleanup{~Cleanup(){Snapshot::StopTickSnapshotSource();PoolBase::Clean(PoolType::Normal);}}cleanup;REQUIRE(Company::GetNumItems());const auto *owner=*Company::Iterate().begin();AutoRestoreBackup company(_current_company,owner->index),local(_local_company,owner->index);const auto sites=TestFixture::CreateNativeAirportSites();REQUIRE(sites.size()==9);REQUIRE(Snapshot::PublishAfterGameTick());const auto root=Snapshot::LatestTickSnapshot();REQUIRE(root);const auto before=InfoMapBytes();const auto money=owner->money;const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);
	for(const auto &site:sites){REQUIRE(site.key.IsValid());const auto found=std::ranges::find(*models,site.key,&Frontend::FacilityModel::key);REQUIRE(found!=models->end());const auto *spec=AirportSpec::Get(site.type);CHECK(found->mesh.bounds.min.x==TileX(site.tile));CHECK(found->mesh.bounds.max.x==TileX(site.tile)+spec->size_x);CHECK(found->mesh.bounds.min.z==TileY(site.tile));CHECK(found->mesh.bounds.max.z==TileY(site.tile)+spec->size_y);REQUIRE(Scene::ValidateMeshDescriptor(found->mesh));}
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,{},{},WaterAirArt());REQUIRE(scene.Update(root,false));const auto views=scene.View();for(const auto &site:sites)CHECK(std::ranges::any_of(views,[&](const auto &v){return v.actor.key==site.key && v.actor.geometry;}));CHECK(InfoMapBytes()==before);CHECK(owner->money==money);REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);
}
TEST_CASE("W43-003 native oilrig creation publishes transport deck and wet industry without render mutation", "[.world3d-ni]") {
	AutoRestoreBackup settings(_settings_game);InfoFixture fixture;struct Cleanup{~Cleanup(){Snapshot::StopTickSnapshotSource();PoolBase::Clean(PoolType::Normal);}}cleanup;REQUIRE(Company::GetNumItems());const auto *owner=*Company::Iterate().begin();TileIndex anchor=INVALID_TILE;
	{AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup actor(_current_company,CompanyID{OWNER_NONE});
		for(TileIndex tile:Map::Iterate())if(TileX(tile)>5 && TileY(tile)>5 && TileX(tile)+6<Map::MaxX() && TileY(tile)+7<Map::MaxY() && IsTileType(tile,TileType::Water) && TileHeight(tile)==0 && Command<Commands::BuildIndustry>::Do({},tile,IndustryType{5},0,false,7).Succeeded()){REQUIRE(Command<Commands::BuildIndustry>::Do(DoCommandFlag::Execute,tile,IndustryType{5},0,false,7).Succeeded());anchor=tile;break;}REQUIRE(anchor!=INVALID_TILE);
		const auto ready=[&]{return IsTileType(anchor,TileType::Station) && GetStationType(anchor)==StationType::Oilrig;};for(unsigned pass=0;pass<16 && !ready();++pass)for(unsigned y=0;y<3;++y)for(unsigned x=0;x<2;++x){const auto tile=anchor+TileDiffXY(x,y);if(IsTileType(tile,TileType::Industry))_tile_type_procs[TileType::Industry]->tile_loop_proc(tile);}REQUIRE(ready());
	}
	REQUIRE(TileHeight(anchor)==0);REQUIRE(Snapshot::PublishAfterGameTick());const auto root=Snapshot::LatestTickSnapshot();REQUIRE(root);const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Station,GetStationIndex(anchor).base());REQUIRE(key.IsValid());const auto before=InfoMapBytes();const auto money=owner->money;const auto models=Frontend::BuildVoxelWaterAirFacilities(*root,WaterAirArt());REQUIRE(models);const auto found=std::ranges::find(*models,key,&Frontend::FacilityModel::key);REQUIRE(found!=models->end());CHECK(found->mesh.bounds.min.x==TileX(anchor)+1);CHECK(found->mesh.bounds.max.x==TileX(anchor)+2);CHECK(found->mesh.bounds.max.y==1.6875f);
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/m1/water.vox.json");REQUIRE(file);const std::string bytes{std::istreambuf_iterator<char>(file),{}};const auto art=Frontend::ReadWaterAppearance(bytes);REQUIRE(art);for(unsigned y=0;y<3;++y)for(unsigned x=0;x<2;++x){const auto tile=anchor+TileDiffXY(x,y);const auto input=Landscape::AssembleLandscapeChunk(root,{TileX(tile)/16,TileY(tile)/16});REQUIRE(input);const auto water=Frontend::BuildVoxelWater(*input,art.Value());REQUIRE(water);CHECK(std::ranges::count_if(water->faces,[&](const auto &f){return !f.wall && f.owner.authoritative_id==tile.base();})==2);}
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,{},{},WaterAirArt());REQUIRE(scene.Update(root,false));const auto views=scene.View();const auto view=std::ranges::find_if(views,[&](const auto &v){return v.actor.key==key;});REQUIRE(view!=views.end());CHECK(view->actor.geometry);CHECK(view->actor.transparency==Picking::PickTransparency::Industries);CHECK(InfoMapBytes()==before);CHECK(owner->money==money);REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);
}
