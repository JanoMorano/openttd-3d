/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/terrain_inspection.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/landscape/terrain_mesher.h"
#include "../world3d/scene/indexed_coverage.h"
#include "../world3d/scene/render_transform.h"
#include <limits>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
namespace {
constexpr auto WorldRoute=Backend::PointerRoute{Backend::PointerConsumer::World};
constexpr Backend::SurfaceExtent Extent{600,500,1200,1000};
Snapshot::TerrainRecord Tile(uint32_t x,uint32_t y,uint8_t slope=0) {
	Snapshot::TerrainRecord tile;tile.key={RenderObjectCategory::Tile,y*4+x,0x123456789abcdef0ULL};
	tile.x=x;tile.y=y;tile.base_height=2;tile.slope=slope;tile.tile_class=Snapshot::TileClass::Clear;return tile;
}
std::shared_ptr<Snapshot::WorldSnapshot> Root(std::vector<Snapshot::TerrainRecord> tiles) {
	auto root=std::make_shared<Snapshot::WorldSnapshot>();root->world_epoch=77;root->width=4;root->height=4;root->revision=1;
	auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>();(*chunks)[{0,0}].terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::move(tiles));root->chunks=chunks;return root;
}
TerrainInspectionFrame Frame(std::vector<Snapshot::TerrainRecord> tiles) {
	TerrainInspectionFrame frame;frame.source=Root(tiles);frame.extent=Extent;frame.viewport={100,50,400,400};frame.generation=42;
	/* Independent top-down orthographic fixture: local screen100px=one tile.
	 * World y=50 is near plane and y=-50 far plane. */
	frame.camera.view.values={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};frame.camera.projection.values={.5f,0,0,0,0,0,-.01f,0,0,-.5f,0,0,-1,1,.5f,1};
	const auto mesh=Landscape::BuildTerrain(tiles,{0,0},4,4);REQUIRE(mesh);
	frame.meshes.push_back(std::make_shared<const Landscape::TerrainMesh>(*mesh));return frame;
}
std::optional<PickTile> Click(TerrainInspection &inspect,const std::shared_ptr<const Snapshot::WorldSnapshot> &root,
	Backend::DrawablePoint point={250,200},Backend::PointerRoute route=WorldRoute,bool blocked=false,uint64_t generation=42) {
	return inspect.Click(point,Extent,600,500,generation,root,route,blocked);
}
}
TEST_CASE("W10-009 plain terrain inspection selects exact tile for all nineteen slopes and four corners") {
	constexpr uint8_t slopes[]{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30};
	for(const auto slope:slopes) {
		auto frame=Frame({Tile(1,1,slope)});const auto root=frame.source;TerrainInspection inspect;inspect.Present(std::move(frame));
		for(const auto point:std::array<Backend::DrawablePoint,4>{{{201,151},{298,151},{201,248},{298,248}}}) {
			CAPTURE(slope,point.x,point.y);const auto hit=Click(inspect,root,point);REQUIRE(hit);CHECK(hit->x==1);CHECK(hit->y==1);
			REQUIRE(inspect.Selected());CHECK(inspect.Selected()->key==Tile(1,1).key);CHECK(inspect.Selected()->tile==PickTile{1,1});
		}
		frame=Frame({Tile(1,1,slope)});frame.viewport={100,50,256,256};
		frame.camera.projection.values[12]=-.998046875f;frame.camera.projection.values[13]=.998046875f;inspect.Present(frame);
		for(const auto point:std::array<Backend::DrawablePoint,4>{{{328,228},{456,228},{328,356},{456,356}}}) {
			const auto hit=inspect.Click(point,Extent,1200,1000,42,root,WorldRoute,false);REQUIRE(hit);CHECK(hit->x==1);CHECK(hit->y==1);
		}
	}
}
TEST_CASE("W10-009 GUI capture stale generations and missing authoritative tiles cannot inspect") {
	auto frame=Frame({Tile(1,1)});auto root=frame.source;TerrainInspection inspect;inspect.Present(frame);REQUIRE(Click(inspect,root));
	for(auto route:{Backend::PointerConsumer::Window,Backend::PointerConsumer::Transient,Backend::PointerConsumer::None}) CHECK_FALSE(Click(inspect,root,{250,200},{route}));
	Backend::WorldViewportEventRouter router;router.SetEligibleViewport({100,50,400,400});Backend::TransientOverlay transients;
	std::array windows{Backend::PointerWindow{9,{220,180,100,100},1,false,true}};
	CHECK_FALSE(Click(inspect,root,{250,200},router.Route(250,200,windows,transients)));
	windows[0].modal=true;CHECK_FALSE(Click(inspect,root,{210,160},router.Route(210,160,windows,transients)));
	/* Active tool,modal and camera capture each use the same fail-closed gate. */
	CHECK_FALSE(Click(inspect,root,{250,200},WorldRoute,true));CHECK_FALSE(Click(inspect,root,{250,200},WorldRoute,false,43));
	auto changed=std::make_shared<Snapshot::WorldSnapshot>(*root);changed->world_epoch=78;CHECK_FALSE(Click(inspect,changed));
	changed=Root({Tile(1,1)});auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>();auto reused=Tile(1,1);++reused.key.generation;
	(*chunks)[{0,0}].terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::vector{reused});changed->chunks=chunks;CHECK_FALSE(Click(inspect,changed));CHECK_FALSE(inspect.Selected());
	CHECK_FALSE(Click(inspect,Root({})));CHECK_FALSE(Click(inspect,{}));
	inspect.Present(frame);REQUIRE(Click(inspect,root));CHECK_FALSE(Click(inspect,root,{110,60}));CHECK_FALSE(inspect.Selected());
	CHECK_FALSE(Click(inspect,root,{99,200}));CHECK_FALSE(Click(inspect,root,{500,200}));
	CHECK_FALSE(inspect.Click({250,200},{600,500,600,500},600,500,42,root,WorldRoute,false));
	CHECK_FALSE(inspect.Click({250,200},Extent,700,500,42,root,WorldRoute,false));
	frame.meshes.clear();inspect.Present(frame);CHECK_FALSE(Click(inspect,root));
	frame=Frame({Tile(1,1)});auto malformed=std::make_shared<Landscape::TerrainMesh>(*frame.meshes[0]);malformed->indices[0]=UINT32_MAX;
	frame.meshes.push_back(malformed);inspect.Present(frame);REQUIRE(Click(inspect,root));
}
TEST_CASE("W10-009 displayed camera offset and logical versus HiDPI GUI canvas select the same tile") {
	auto frame=Frame({Tile(1,1),Tile(2,1)});auto root=frame.source;TerrainInspection inspect;inspect.Present(frame);
	auto hit=Click(inspect,root,{350,200});REQUIRE(hit);CHECK(hit->x==2);CHECK(hit->y==1);
	hit=inspect.Click({700,400},Extent,1200,1000,42,root,WorldRoute,false);REQUIRE(hit);CHECK(hit->x==2);CHECK(hit->y==1);
	/* Exact binary projection: viewport512drawable pixels,local pixel255 has
	 * centre255.5. Translation -1-1/512 puts that centre exactly on x=2.
	 * Lexical face ownership chooses tile1,not floor(point.x)=2. */
	frame.viewport={100,50,256,256};frame.camera.projection.values[12]=-1.001953125f;inspect.Present(frame);
	hit=inspect.Click({455,250},Extent,1200,1000,42,root,WorldRoute,false);REQUIRE(hit);CHECK(hit->x==1);
	/* Same shared edge across independently prepared batches,opposite order. */
	frame.meshes.clear();for(auto tile:{Tile(2,1),Tile(1,1)}) {const auto mesh=Landscape::BuildTerrain(std::array{tile},{0,0},4,4);REQUIRE(mesh);frame.meshes.push_back(std::make_shared<const Landscape::TerrainMesh>(*mesh));}
	inspect.Present(frame);hit=inspect.Click({455,250},Extent,1200,1000,42,root,WorldRoute,false);REQUIRE(hit);CHECK(hit->x==1);
	std::reverse(frame.meshes.begin(),frame.meshes.end());inspect.Present(frame);hit=inspect.Click({455,250},Extent,1200,1000,42,root,WorldRoute,false);REQUIRE(hit);CHECK(hit->x==1);
	/* A new presented epoch clears the owned selection. */
	auto next=Root({Tile(1,1)});next->world_epoch=78;frame.source=next;inspect.Present(frame);CHECK_FALSE(inspect.Selected());
}

TEST_CASE("W39-001 original UI inspection uses displayed facets not object bounding boxes") {
	auto frame=Frame({Tile(1,1)});const auto root=frame.source;
	const RenderObjectKey key{RenderObjectCategory::Station,5,77};
	const PickBound object{key,PickLayer::Structure,{{1,1,1},{2,3,2}},{1,1}};
	frame.exact_objects=true;
	/* Only the left roof half exists. A ray through the empty right half
	 * must reach terrain, despite intersecting the object's broad bound. */
	frame.object_facets.push_back({key,PickLayer::Structure,{1,1},{{Vec3{1,3,1},{1,3,2},{1.5f,3,2}}}});
	frame.object_facets.push_back({key,PickLayer::Structure,{1,1},{{Vec3{1,3,1},{1.5f,3,2},{1.5f,3,1}}}});
	SECTION("owned legacy facets") {}
	SECTION("shared immutable facets") {
		frame.shared_object_facets=std::make_shared<const std::vector<InspectionFacet>>(std::move(frame.object_facets));
		CHECK(frame.object_facets.empty());
		CHECK(frame.ObjectFacets().data()==frame.shared_object_facets->data());
	}
	TerrainInspection inspect;inspect.Present(frame);
	auto hit=inspect.Pick({225,200},Extent,600,500,42,root,WorldRoute,false,{&object,1});REQUIRE(hit);CHECK(hit->key==key);
	hit=inspect.Pick({275,200},Extent,600,500,42,root,WorldRoute,false,{&object,1});REQUIRE(hit);CHECK(hit->key==Tile(1,1).key);
	hit=inspect.Pick({225,200},Extent,600,500,42,root,WorldRoute,false,{});REQUIRE(hit);CHECK(hit->key==Tile(1,1).key);
	CHECK_FALSE(inspect.Pick({225,200},Extent,600,500,43,root,WorldRoute,false,{&object,1}));
}

TEST_CASE("W44-005 exact facet picking preserves eligibility for misses and duplicate bounds") {
	auto frame=Frame({Tile(1,1)});const auto root=frame.source;frame.exact_objects=true;
	const RenderObjectKey key{RenderObjectCategory::Industry,8,104},owner=Tile(1,1).key;
	PickBound eligible{key,PickLayer::Structure,{{1,3,1},{1.5f,3,2}},{1,1}};eligible.render_key=owner;
	frame.object_facets.push_back({key,PickLayer::Structure,{1,1},{{Vec3{1,3,1},{1,3,2},{1.5f,3,2}}},owner});
	frame.object_facets.push_back({key,PickLayer::Structure,{1,1},{{Vec3{1,3,1},{1.5f,3,2},{1.5f,3,1}}},owner});
	TerrainInspection inspect;inspect.Present(frame);const auto expected=inspect.Pick({225,200},Extent,600,500,42,root,WorldRoute,false,{&eligible,1});REQUIRE(expected);CHECK(expected->key==key);CHECK(expected->point.y==3);
	const auto miss=inspect.Pick({275,200},Extent,600,500,42,root,WorldRoute,false,{&eligible,1});REQUIRE(miss);CHECK(miss->key==Tile(1,1).key);
	std::array rejected{eligible,eligible,eligible,eligible};rejected[0].visible=false;rejected[1].interactive=false;rejected[2].render_key={RenderObjectCategory::Object,17,88};++rejected[3].key.generation;
	for(const auto &object:rejected){const auto hit=inspect.Pick({225,200},Extent,600,500,42,root,WorldRoute,false,{&object,1});REQUIRE(hit);CHECK(hit->key==Tile(1,1).key);}
	std::array duplicates{rejected[0],rejected[1],rejected[2],eligible,eligible};for(unsigned order=0;order<2;++order){const auto hit=inspect.Pick({225,200},Extent,600,500,42,root,WorldRoute,false,duplicates);REQUIRE(hit);CHECK(hit->key==expected->key);CHECK(hit->layer==expected->layer);CHECK(hit->tile==expected->tile);CHECK(hit->distance==expected->distance);CHECK(hit->point.x==expected->point.x);CHECK(hit->point.y==expected->point.y);CHECK(hit->point.z==expected->point.z);std::reverse(duplicates.begin(),duplicates.end());}
	for(auto &facet:frame.object_facets)facet.render_key={};eligible.render_key={};inspect.Present(frame);const auto fallback=inspect.Pick({225,200},Extent,600,500,42,root,WorldRoute,false,{&eligible,1});REQUIRE(fallback);CHECK(fallback->key==key);CHECK(fallback->point.y==expected->point.y);
}

TEST_CASE("W39-001 original inspection rejects geometry beyond the presented far plane") {
	auto frame=Frame({Tile(1,1)});const auto root=frame.source;frame.meshes.clear();
	const RenderObjectKey key{RenderObjectCategory::Station,5,77};
	const PickBound outside{key,PickLayer::Structure,{{1,-52,1},{2,-51,2}},{1,1}};
	TerrainInspection inspect;inspect.Present(frame);
	CHECK_FALSE(inspect.Pick({250,200},Extent,600,500,42,root,WorldRoute,false,{&outside,1}));
	frame.exact_objects=true;
	frame.object_facets.push_back({key,PickLayer::Structure,{1,1},{{Vec3{1,-51,1},{1,-51,2},{2,-51,2}}}});
	inspect.Present(frame);
	CHECK_FALSE(inspect.Pick({250,200},Extent,600,500,42,root,WorldRoute,false,{&outside,1}));
}
TEST_CASE("W44-003 exact under picking cannot re-admit transparent upper through its opaque logical root") {
	auto frame=Frame({Tile(1,1)});const auto root=frame.source;frame.meshes.clear();frame.exact_objects=true;
	const RenderObjectKey key{RenderObjectCategory::Industry,8,104};
	PickBound floor{key,PickLayer::Structure,{{1,1,1},{2,1,2}},{1,1}};floor.render_key=Tile(1,1).key;
	const PickBound upper{key,PickLayer::Structure,{{1,3,1},{2,3,2}},{1,1}};
	frame.object_facets.push_back({key,PickLayer::Structure,{1,1},{{Vec3{1,1,1},{1,1,2},{2,1,2}}},floor.render_key});
	frame.object_facets.push_back({key,PickLayer::Structure,{1,1},{{Vec3{1,3,1},{1,3,2},{2,3,2}}}});
	TerrainInspection inspect;inspect.Present(frame);const std::array both{floor,upper};
	const auto normal=inspect.Pick({225,200},Extent,600,500,42,root,WorldRoute,false,both);REQUIRE(normal);CHECK(normal->point.y==3);
	const auto under=inspect.Pick({225,200},Extent,600,500,42,root,WorldRoute,false,{&floor,1},true);REQUIRE(under);CHECK(under->key==key);CHECK(under->point.y==1);
}
TEST_CASE("W10-010 displayed static objects compose globally with terrain and preserve single owned selection") {
	auto frame=Frame({Tile(1,1)});const auto root=frame.source;TerrainInspection inspect;inspect.Present(frame);
	PickBound object{{RenderObjectCategory::Industry,8,104},PickLayer::Structure,{{1,1,1},{2,3,2}},{1,1}};
	const auto hit=inspect.Pick({250,200},Extent,600,500,42,root,WorldRoute,false,std::span{&object,1});REQUIRE(hit);CHECK(hit->key==object.key);CHECK(hit->distance==Approx(47).margin(1e-4));
	REQUIRE(inspect.SelectPresentedBound(77,*hit,object));REQUIRE(inspect.Selected());CHECK(inspect.Selected()->key==object.key);
	auto reused=object;++reused.key.generation;CHECK_FALSE(inspect.SelectPresentedBound(77,*hit,reused));
	CHECK_FALSE(inspect.Pick({250,200},Extent,600,500,42,root,{Backend::PointerConsumer::Window},false,std::span{&object,1}));
	CHECK_FALSE(inspect.Pick({250,200},Extent,600,500,42,root,WorldRoute,true,std::span{&object,1}));
	/* Static shape is behind the presented opaque terrain,so cannot win. */
	object.bounds={{1,0,1},{2,.25f,2}};const auto foreground=inspect.Pick({250,200},Extent,600,500,42,root,WorldRoute,false,std::span{&object,1});REQUIRE(foreground);CHECK(foreground->layer==PickLayer::Terrain);CHECK(foreground->key==Tile(1,1).key);
}
TEST_CASE("W10-011 moving displayed vehicle composes with static and opaque terrain without GUI click-through") {
	auto frame=Frame({Tile(1,1)});const auto root=frame.source;TerrainInspection inspect;inspect.Present(frame);
	std::array actors{PickBound{{RenderObjectCategory::Industry,8,104},PickLayer::Structure,{{1,1,1},{2,3,2}},{1,1}},
		PickBound{{RenderObjectCategory::Vehicle,3,105},PickLayer::Vehicle,{{1,4,1},{2,5,2}},{1,1}}};
	for(const float x:{1.0f,2.0f,1.0f}) {
		actors[1].bounds.min.x=x;actors[1].bounds.max.x=x+1;
		const auto hit=inspect.Pick({250,200},Extent,600,500,42,root,WorldRoute,false,actors);REQUIRE(hit);CHECK(hit->key==actors[x==1?1:0].key);
		CHECK_FALSE(inspect.Pick({250,200},Extent,600,500,42,root,{Backend::PointerConsumer::Window},false,actors));
	}
	actors[0].bounds={{1,-3,1},{2,-2,2}};actors[1].bounds={{1,-2,1},{2,-1,2}};
	const auto hit=inspect.Pick({250,200},Extent,600,500,42,root,WorldRoute,false,actors);REQUIRE(hit);CHECK(hit->layer==PickLayer::Terrain);
}

TEST_CASE("W44-008 exact indexed picking interpolates transformed UV and preserves presented coverage") {
	auto frame=Frame({Tile(1,1)});const auto root=frame.source;frame.meshes.clear();frame.exact_objects=true;
	const RenderObjectKey near_key{RenderObjectCategory::Object,9,77},far_key{RenderObjectCategory::Industry,8,77};
	const std::array bounds{PickBound{near_key,PickLayer::Structure,{{1,3,1},{2,3,2}},{1,1}},PickBound{far_key,PickLayer::Structure,{{1,1,1},{2,1,2}},{1,1}}};
	Scene::TextureDescriptor indices{2,1,Scene::TextureFormat::R8_UNorm,{0,17}};Scene::IndexedPaletteLut lut;lut.source_epoch=77;lut.rgba[4*17+3]=255;
	Scene::MaterialDescriptor material;const auto created=Scene::CreateIndexedCoverage(indices,lut,material);REQUIRE(created);const auto coverage=std::make_shared<const Scene::IndexedCoverage>(created.Value());
	/* Local X maps to world Z; local Z maps to -world X. UV orientation
	 * therefore cannot be reconstructed from world-axis bounds. */
	Scene::RenderTransform transform;transform.translation={2,3,1};transform.rotation={0,-.70710678f,0,.70710678f};
	const auto matrix=Scene::BuildObjectMatrix(transform);REQUIRE(matrix);
	const std::array local{Vec3{0,0,0},Vec3{1,0,0},Vec3{1,0,1},Vec3{0,0,1}};
	const std::array<std::array<float,2>,4> uv{{{1,0},{1,1},{0,1},{0,0}}};
	const std::array<unsigned,6> corners{0,2,1,0,3,2};
	for(size_t face=0;face<corners.size();face+=3){
		InspectionFacet front{near_key,PickLayer::Structure,{1,1},{}};front.coverage=coverage;
		for(unsigned c=0;c<3;++c){const auto point=Scene::TransformPoint(*matrix,local[corners[face+c]]);REQUIRE(point);front.positions[c]=*point;front.uv0[c]=uv[corners[face+c]];}
		frame.object_facets.push_back(front);auto rear=front;rear.key=far_key;rear.coverage.reset();for(auto &p:rear.positions)p.y=1;frame.object_facets.push_back(rear);
	}
	TerrainInspection inspect;inspect.Present(frame);
	const auto pick=[&](Backend::DrawablePoint point){return inspect.Pick(point,Extent,600,500,42,root,WorldRoute,false,bounds);};
	const auto left=pick({225,200});REQUIRE(left);CHECK(left->key==far_key);CHECK(left->point.y==1);
	const auto right=pick({275,200});REQUIRE(right);CHECK(right->key==near_key);CHECK(right->point.y==3);
	/* Changing the producer cannot mutate the already presented frame. */
	indices.bytes={17,17};lut.remap_revision=1;const auto updated=Scene::CreateIndexedCoverage(indices,lut,material);REQUIRE(updated);
	CHECK(pick({225,200})->key==far_key);
	for(auto &facet:frame.object_facets)if(facet.key==near_key)facet.coverage=std::make_shared<const Scene::IndexedCoverage>(updated.Value());
	inspect.Present(frame);REQUIRE(pick({225,200}));CHECK(pick({225,200})->key==near_key);
	/* A nonzero source index remapped to0 is just as absent as source0. */
	lut.rgba[4*17+3]=0;const auto remapped=Scene::CreateIndexedCoverage(indices,lut,material);REQUIRE(remapped);
	for(auto &facet:frame.object_facets)if(facet.key==near_key)facet.coverage=std::make_shared<const Scene::IndexedCoverage>(remapped.Value());
	inspect.Present(frame);REQUIRE(pick({275,200}));CHECK(pick({275,200})->key==far_key);
}

TEST_CASE("W44-008 exact triangle hit retains barycentric corner order") {
	const Ray3 ray{{.25f,.25f,1},{0,0,-1}};
	const auto hit=RayTriangle(ray,{0,0,0},{1,0,0},{0,1,0});REQUIRE(hit);
	CHECK(hit->barycentric[0]==Approx(.5));CHECK(hit->barycentric[1]==Approx(.25));CHECK(hit->barycentric[2]==Approx(.25));
	CHECK(hit->distance==1);CHECK(hit->point.x==.25f);CHECK(hit->point.y==.25f);CHECK(hit->point.z==0);
}

namespace {
std::shared_ptr<const Landscape::TerrainMesh> IndexedGrassQuad(uint32_t x) {
	auto mesh=std::make_shared<Landscape::TerrainMesh>();
	for(const auto p:std::array{Vec3{float(x),3,1},Vec3{float(x+1),3,1},Vec3{float(x+1),3,2},Vec3{float(x),3,2}}){Landscape::TerrainVertex vertex;vertex.position=p;vertex.uv={p.x-x,p.z-1};mesh->vertices.push_back(vertex);}
	mesh->indices={0,2,1,0,3,2};mesh->faces.assign(2,{Tile(x,1).key,x,1,false});return mesh;
}
std::shared_ptr<const Scene::IndexedCoverage> GrassCoverage(uint8_t alpha,uint64_t source=91) {
	Scene::TextureDescriptor indices{2,1,Scene::TextureFormat::R8_UNorm,{17,18}};Scene::IndexedPaletteLut lut;lut.source_epoch=source;lut.palette_revision=1;lut.rgba[4*17+3]=alpha;lut.rgba[4*18+3]=255;
	const auto coverage=Scene::CreateIndexedCoverage(indices,lut,Scene::MaterialDescriptor{});REQUIRE(coverage);return std::make_shared<const Scene::IndexedCoverage>(coverage.Value());
}
TerrainInspectionFrame GrassFrame() {
	auto frame=Frame({Tile(1,1),Tile(2,1)});auto root=std::make_shared<Snapshot::WorldSnapshot>(*frame.source);root->indexed_source_epoch=91;frame.source=root;
	// Plain soil is below the grass; no duplicate opaque top is submitted.
	frame.indexed_terrain={{IndexedGrassQuad(1),GrassCoverage(0)},{IndexedGrassQuad(2),GrassCoverage(255)}};return frame;
}
}
TEST_CASE("W44-008 indexed terrain picking samples presented UV alpha without duplicate opaque tops") {
	auto frame=GrassFrame();const auto root=frame.source;TerrainInspection inspect;inspect.Present(frame);
	const auto pick=[&](Backend::DrawablePoint p){return inspect.Pick(p,Extent,600,500,42,root,WorldRoute,false,{});};
	const auto hole=pick({225,200}),solid=pick({275,200}),other=pick({325,200});REQUIRE(hole);REQUIRE(solid);REQUIRE(other);
	CHECK(hole->key==Tile(1,1).key);CHECK(hole->point.y==Approx(.5f));CHECK(solid->key==Tile(1,1).key);CHECK(solid->point.y==Approx(3));CHECK(other->key==Tile(2,1).key);CHECK(other->point.y==Approx(3));
	const auto retained=frame.indexed_terrain[0].coverage;const auto mesh=frame.indexed_terrain[0].mesh;frame.indexed_terrain[0].coverage=GrassCoverage(255);
	REQUIRE(pick({225,200}));CHECK(pick({225,200})->point.y==Approx(.5f));CHECK(inspect.Frame().indexed_terrain[0].coverage==retained);
	inspect.Present(frame);REQUIRE(pick({225,200}));CHECK(pick({225,200})->point.y==Approx(3));CHECK(inspect.Frame().indexed_terrain[0].mesh==mesh);
	frame.indexed_terrain[0].coverage=retained;inspect.Present(frame);REQUIRE(pick({225,200}));CHECK(pick({225,200})->point.y==Approx(.5f));
}
TEST_CASE("W44-008 indexed terrain rejects missing invalid coverage and stale source") {
	auto frame=GrassFrame();frame.indexed_terrain.resize(1);frame.meshes.clear();const auto root=frame.source;
	SECTION("missing coverage"){frame.indexed_terrain[0].coverage.reset();}
	SECTION("wrong coverage source"){frame.indexed_terrain[0].coverage=GrassCoverage(255,92);}
	SECTION("malformed coverage"){auto bad=std::make_shared<Scene::IndexedCoverage>(*GrassCoverage(255));bad->indices.bytes.clear();frame.indexed_terrain[0].coverage=bad;}
	SECTION("nonfinite sampled UV"){auto bad=std::make_shared<Landscape::TerrainMesh>(*frame.indexed_terrain[0].mesh);for(auto &v:bad->vertices)v.uv[0]=std::numeric_limits<float>::quiet_NaN();frame.indexed_terrain[0].mesh=bad;}
	TerrainInspection inspect;inspect.Present(frame);CHECK_FALSE(inspect.Pick({275,200},Extent,600,500,42,root,WorldRoute,false,{}));
}
TEST_CASE("W44-008 indexed terrain rejects stale surface and reloaded source in the same world") {
	auto frame=GrassFrame();const auto root=frame.source;TerrainInspection inspect;inspect.Present(frame);
	CHECK_FALSE(inspect.Pick({275,200},Extent,600,500,43,root,WorldRoute,false,{}));
	auto changed=std::make_shared<Snapshot::WorldSnapshot>(*root);++changed->indexed_source_epoch;
	CHECK_FALSE(inspect.Pick({275,200},Extent,600,500,42,changed,WorldRoute,false,{}));
	++changed->world_epoch;CHECK_FALSE(inspect.Pick({275,200},Extent,600,500,42,changed,WorldRoute,false,{}));
}

namespace {
Scene::MeshDescriptor InspectionPartQuad(float height) {
	Scene::MeshDescriptor mesh;mesh.positions={{0,height,0},{1,height,0},{1,height,1},{0,height,1}};
	mesh.normals.assign(4,{0,1,0});mesh.uv0={{1,0},{1,1},{0,1},{0,0}};
	mesh.colours.assign(4,{1,1,1,1});mesh.company_mask.assign(4,0);mesh.indices={0,2,1,0,3,2};mesh.bounds={{0,height,0},{1,height,1}};return mesh;
}
std::shared_ptr<const Scene::IndexedCoverage> InspectionPartCoverage(std::vector<uint8_t> pixels) {
	Scene::TextureDescriptor indices{uint32_t(pixels.size()),1,Scene::TextureFormat::R8_UNorm,std::move(pixels)};
	Scene::IndexedPaletteLut lut;lut.source_epoch=77;lut.rgba[4*17+3]=255;lut.rgba[4*18+3]=255;
	const auto created=Scene::CreateIndexedCoverage(indices,lut,Scene::MaterialDescriptor{});REQUIRE(created);return std::make_shared<const Scene::IndexedCoverage>(created.Value());
}
InspectionProxyView InspectionParts() {
	InspectionProxyView view{};view.actor.kind=Scene::ProxyClass::Structure;view.actor.key=Tile(1,1).key;
	view.actor.pick={{RenderObjectCategory::Object,9,77},PickLayer::Structure,{{1,1,1},{2,3,2}},{1,1}};view.actor.pick.render_key=view.actor.key;
	view.actor.transform.translation={2,1,1};view.actor.transform.rotation={0,-.70710678f,0,.70710678f};
	view.owned_components[0]=Backend::ObjectHandle::FromValue(UINT64_C(0x100000001));view.owned_components[4]=Backend::ObjectHandle::FromValue(UINT64_C(0x100000002));view.object=view.owned_components[0];
	auto rear=InspectionPartQuad(0);rear.uv0.assign(4,{.25f,.5f});view.component_geometry[0]=std::make_shared<const Scene::MeshDescriptor>(std::move(rear));
	view.component_geometry[4]=std::make_shared<const Scene::MeshDescriptor>(InspectionPartQuad(2));
	// The aggregate is deliberately different: component geometry is authoritative.
	view.actor.geometry=std::make_shared<const Scene::MeshDescriptor>(InspectionPartQuad(20));return view;
}
}

TEST_CASE("W44-008 inspection part facets retain transformed UV coverage and transparent holes") {
	auto view=InspectionParts();std::array<std::shared_ptr<const Scene::IndexedCoverage>,5> coverage{};
	coverage[0]=InspectionPartCoverage({18});coverage[4]=InspectionPartCoverage({0,17});
	const auto built=BuildInspectionFacets(view,coverage);REQUIRE(built);const auto &facets=built.Value();REQUIRE(facets.size()==4);
	for(size_t i=0;i<facets.size();++i){const auto &facet=facets[i];const size_t part=i<2?0:4;
		CHECK(facet.key==view.actor.pick.key);CHECK(facet.layer==view.actor.pick.layer);CHECK(facet.tile==view.actor.pick.tile);CHECK(facet.render_key==view.actor.key);CHECK(facet.coverage==coverage[part]);
		for(unsigned corner=0;corner<3;++corner){const auto index=view.component_geometry[part]->indices[(i%2)*3+corner];CHECK(facet.uv0[corner]==view.component_geometry[part]->uv0[index]);CHECK(facet.positions[corner].y==Approx(part==0?1.f:3.f));}
	}
	CHECK(facets[0].positions[0].x==Approx(2));CHECK(facets[0].positions[0].z==Approx(1));
	CHECK(facets[0].positions[1].x==Approx(1));CHECK(facets[0].positions[1].z==Approx(2));
	auto frame=Frame({Tile(1,1)});const auto root=frame.source;frame.meshes.clear();frame.exact_objects=true;frame.object_facets=facets;
	TerrainInspection inspect;inspect.Present(frame);const std::array bounds{view.actor.pick};
	const auto pick=[&](Backend::DrawablePoint point){return inspect.Pick(point,Extent,600,500,42,root,WorldRoute,false,bounds);};
	const auto left=pick({225,200}),right=pick({275,200});REQUIRE(left);REQUIRE(right);CHECK(left->key==view.actor.pick.key);CHECK(left->point.y==Approx(1));CHECK(right->point.y==Approx(3));
	// Producer replacement cannot alter already captured geometry or mask ownership.
	const auto held=coverage[4];coverage[4]=InspectionPartCoverage({17,17});view.component_geometry[4]=std::make_shared<const Scene::MeshDescriptor>(InspectionPartQuad(4));
	CHECK(facets[2].coverage==held);CHECK(facets[2].positions[0].y==Approx(3));CHECK(facets[2].uv0[0]==std::array<float,2>{1,0});
	const auto still_left=pick({225,200});REQUIRE(still_left);CHECK(still_left->point.y==Approx(1));
	const auto replacement=BuildInspectionFacets(view,coverage);REQUIRE(replacement);CHECK(replacement.Value()[2].coverage==coverage[4]);CHECK(replacement.Value()[2].positions[0].y==Approx(5));
}

TEST_CASE("W44-008 inspection part plain legacy geometry permits empty UV") {
	auto view=InspectionParts();auto plain=*view.component_geometry[4];plain.uv0.clear();view.component_geometry[4]=std::make_shared<const Scene::MeshDescriptor>(std::move(plain));
	const auto built=BuildInspectionFacets(view);REQUIRE(built);REQUIRE(built.Value().size()==4);
	for(const auto &facet:built.Value())CHECK_FALSE(facet.coverage);
	CHECK(built.Value()[2].positions[0].y==Approx(3));
}

TEST_CASE("W44-008 inspection part rejects missing malformed or covered UV geometry") {
	auto view=InspectionParts();std::array<std::shared_ptr<const Scene::IndexedCoverage>,5> coverage{};coverage[4]=InspectionPartCoverage({0,17});auto broken=*view.component_geometry[4];
	SECTION("live component missing geometry"){view.component_geometry[4].reset();}
	SECTION("out of range corner"){broken.indices[0]=uint32_t(broken.positions.size());view.component_geometry[4]=std::make_shared<const Scene::MeshDescriptor>(broken);}
	SECTION("incomplete triangle"){broken.indices.pop_back();view.component_geometry[4]=std::make_shared<const Scene::MeshDescriptor>(broken);}
	SECTION("nonfinite position"){broken.positions[0].x=std::numeric_limits<float>::quiet_NaN();view.component_geometry[4]=std::make_shared<const Scene::MeshDescriptor>(broken);}
	SECTION("covered UV absent"){broken.uv0.clear();view.component_geometry[4]=std::make_shared<const Scene::MeshDescriptor>(broken);}
	SECTION("covered UV incomplete"){broken.uv0.pop_back();view.component_geometry[4]=std::make_shared<const Scene::MeshDescriptor>(broken);}
	SECTION("covered UV nonfinite"){broken.uv0[0][0]=std::numeric_limits<float>::infinity();view.component_geometry[4]=std::make_shared<const Scene::MeshDescriptor>(broken);}
	SECTION("invalid transform"){view.actor.transform.rotation={0,0,0,0};}
	SECTION("plain UV incomplete"){broken.uv0.pop_back();coverage[4].reset();view.component_geometry[4]=std::make_shared<const Scene::MeshDescriptor>(broken);}
	SECTION("geometry without component"){view.owned_components[4]={};coverage[4].reset();}
	SECTION("coverage without component"){view.owned_components[4]={};view.component_geometry[4].reset();}
	SECTION("primary component mismatch"){view.object=view.owned_components[4];}
	const auto built=BuildInspectionFacets(view,coverage);REQUIRE_FALSE(built);CHECK(built.GetError().Category()==Backend::ErrorCategory::InvalidData);
}
TEST_CASE("Trees sharing one model are picked exactly as if each had its own triangles") {
	auto model=std::make_shared<Scene::MeshDescriptor>();model->positions={{-.3f,0,-.3f},{.3f,0,-.3f},{.3f,0,.3f},{-.3f,0,.3f},{0,1,0}};model->indices={0,4,1,1,4,2,2,4,3,3,4,0};model->bounds={{-.3f,0,-.3f},{.3f,1,.3f}};
	auto frame=Frame({Tile(1,1),Tile(2,1)});const auto root=frame.source;auto expanded=std::make_shared<Landscape::TerrainMesh>();std::vector<InstancedPicker::Instance> trees;
	for(unsigned i=0;i<6;++i) {
		const uint32_t x=1+i%2;const float turn=.4f*i,size=.4f+.1f*i,c=std::cos(turn)*size,s=std::sin(turn)*size;
		trees.push_back({Tile(x,1).key,{x,1},{c,0,s,x+.2f+.1f*i,0,size,0,2,-s,0,c,1.2f+.1f*i}});const auto &m=trees.back().transform;const auto first=uint32_t(expanded->vertices.size());
		for(const auto p:model->positions)expanded->vertices.push_back({{m[0]*p.x+m[1]*p.y+m[2]*p.z+m[3],m[4]*p.x+m[5]*p.y+m[6]*p.z+m[7],m[8]*p.x+m[9]*p.y+m[10]*p.z+m[11]}});
		for(const auto index:model->indices)expanded->indices.push_back(first+index);
		for(size_t face=0;face<4;++face)expanded->faces.push_back({Tile(x,1).key,x,1,false});
	}
	auto separate=frame;separate.meshes.push_back(expanded);auto picker=InstancedPicker::Build(model,trees);REQUIRE(picker);frame.instanced.push_back(std::make_shared<const InstancedPicker>(std::move(*picker)));
	TerrainInspection a,b;a.Present(std::move(separate));b.Present(std::move(frame));size_t raised=0;
	for(int32_t y=151;y<250;y+=7)for(int32_t x=201;x<400;x+=7) {
		const auto one=a.Pick({x,y},Extent,600,500,42,root,WorldRoute,false,{}),two=b.Pick({x,y},Extent,600,500,42,root,WorldRoute,false,{});CAPTURE(x,y);REQUIRE(one);REQUIRE(two);
		CHECK(one->key==two->key);CHECK(one->tile==two->tile);CHECK(std::tie(one->point.x,one->point.y,one->point.z)==std::tie(two->point.x,two->point.y,two->point.z));raised+=one->point.y>2.01f;
		REQUIRE(Click(a,root,{x,y})==Click(b,root,{x,y}));const auto &p=a.Selected()->bounds,&q=b.Selected()->bounds;CHECK(std::tie(p.min.x,p.min.y,p.min.z,p.max.x,p.max.y,p.max.z)==std::tie(q.min.x,q.min.y,q.min.z,q.max.x,q.max.y,q.max.z));
	}
	CHECK(raised>10);
	CHECK_FALSE(InstancedPicker::Build(nullptr,{}));
}
