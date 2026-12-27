/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/bridge_presenter.h"
#include "../world3d/frontend/original_placement.h"
#include "../world3d/picking/terrain_picker.h"
#include "../world3d/picking/terrain_inspection.h"
#include "../world3d/picking/landscape_highlight.h"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/snapshot/snapshot_builder.h"
#include "../world3d/snapshot/openttd_world_source.h"
#include "../core/pool_type.hpp"
#include "../settings_type.h"
#include "world3d_v2_info_fixture.h"
#include "world3d_v2_multilevel_fixture.h"
#include <thread>
using namespace World3D;
namespace {
class Levels final:public Snapshot::WorldSource {
public:
	bool bridge=true,lower=false,tunnel=false;
	uint32_t Width() const override{return 128;}uint32_t Height() const override{return 128;}uint64_t Revision() const override{return 1;}
	Snapshot::EntitySnapshot ReadEntities() const override{return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress address) const override {
		Snapshot::ChunkSnapshot out;
		for(unsigned y=address.y*16?address.y*16-1:0;y<std::min(128u,address.y*16+17);++y)for(unsigned x=address.x*16?address.x*16-1:0;x<std::min(128u,address.x*16+17);++x) {
			Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,y*128+x,1},x,y};t.tile_class=Snapshot::TileClass::Clear;t.ground=Snapshot::GroundClass::Grass;
			Snapshot::InfrastructureRecord f{t.key,x,y};
			if(bridge && y==4 && x>=4 && x<=8) {
				Snapshot::RouteSpan span;span.start=4*128+4;span.end=4*128+8;span.height=4;span.type=0;span.transport=0;span.rail_type=0;span.direction=2;
				if(x==4 || x==8){f.portal=span;t.tile_class=Snapshot::TileClass::TunnelBridge;if(x==8){std::swap(f.portal.start,f.portal.end);f.portal.direction=0;}}
				else f.overhead=span;
			}
			if(lower && x==6 && y>=4 && y<=8) {
				Snapshot::RouteSpan span;span.start=4*128+6;span.end=8*128+6;span.height=tunnel?0:2;span.type=0;span.transport=0;span.rail_type=0;span.direction=1;span.tunnel=tunnel;
				if(y==4 || y==8){t.tile_class=Snapshot::TileClass::TunnelBridge;f.portal=span;if(y==8){std::swap(f.portal.start,f.portal.end);f.portal.direction=3;}}
				else if(!tunnel)f.overhead=span;
			}
			out.terrain.push_back(t);out.infrastructure.push_back(f);out.devices.push_back({t.key,x,y});
		}return out;
	}
};
Landscape::TerrainMesh Structures(Levels &source)
{
	Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},1);REQUIRE(root);const auto input=Landscape::AssembleLandscapeChunk(root,{0,0});REQUIRE(input);
	Frontend::BridgeAppearance art;art.forms.fill(Frontend::BridgeForm::Wood);for(auto &c:art.colours)for(auto &v:c)v={100,100,100,255};
	Frontend::RoadAppearance roads;Frontend::RailAppearance rails;for(auto &f:rails.colours)for(auto &c:f)c={120,120,120,255};
	const auto mesh=Frontend::BuildVoxelStructures(*input,art,roads,rails);REQUIRE(mesh);return *mesh;
}
}
TEST_CASE("W42-006 authored bridge facets retain infrastructure level for exact picking")
{
	Levels source;const auto mesh=std::make_shared<const Landscape::TerrainMesh>(Structures(source));const auto picker=Picking::TerrainPicker::Build(mesh);REQUIRE(picker);
	const auto hit=picker->Cast({{6.5f,10,4.5f+2.5f/32},{0,-1,0}},{Backend::PointerConsumer::World});REQUIRE(hit);
	CHECK(hit->layer==Picking::PickLayer::Infrastructure);CHECK(hit->point.y>1);CHECK(hit->tile==Picking::PickTile{6,4});
	source.bridge=false;const auto empty=Picking::TerrainPicker::Build(std::make_shared<const Landscape::TerrainMesh>(Structures(source)));REQUIRE(empty);CHECK_FALSE(empty->Cast({{6.5f,10,4.5f},{0,-1,0}},{Backend::PointerConsumer::World}));
}
TEST_CASE("W42-006 original bridge visibility and explicit under-selection preserve lower geometry")
{
	Levels source;const auto raw=Structures(source);const auto mesh=std::make_shared<const Landscape::TerrainMesh>(raw);const auto picker=Picking::TerrainPicker::Build(mesh);REQUIRE(picker);
	const Ray3 ray{{6.5f,10,4.5f+2.5f/32},{0,-1,0}};const Backend::PointerRoute route{Backend::PointerConsumer::World};Snapshot::PresentationState prefs;
	for(bool invisible:{false,true})for(bool transparent:{false,true})for(bool under:{false,true}) {
		prefs.transparency=transparent?1u<<5:0;prefs.invisibility=invisible?1u<<5:0;
		const auto hit=Picking::SelectPick(picker->Candidates(ray,route,&prefs,under),route);CHECK(bool(hit)==(!transparent || (!invisible && !under)));
	}
	const auto descriptor=Landscape::TerrainDescriptor(raw);REQUIRE(descriptor);const auto original=std::make_shared<const Scene::MeshDescriptor>(*descriptor);
	CHECK(Picking::PresentBridgeMesh(raw,original,0)==original);const auto transparent=Picking::PresentBridgeMesh(raw,original,1);REQUIRE(transparent);CHECK(transparent->indices.size()==original->indices.size());
	for(auto index:transparent->indices)CHECK(transparent->colours[index][3]==Approx(.35));CHECK_FALSE(Picking::PresentBridgeMesh(raw,original,2));
	auto combined=raw;combined.faces[0].role=Landscape::SurfaceRole::Ground;const auto hidden=Picking::PresentBridgeMesh(combined,original,2);REQUIRE(hidden);CHECK(hidden->indices.size()==3);CHECK(hidden->indices[0]==original->indices[0]);CHECK(hidden->colours==original->colours);CHECK(original->indices==raw.indices);
}
TEST_CASE("W42-006 hover tints only the selected level of one tile")
{
	Levels source;auto geometry=Structures(source);REQUIRE(geometry.faces.size()>1);geometry.faces[1].owner=geometry.faces[0].owner;geometry.faces[0].role=Landscape::SurfaceRole::Ground;
	const auto raw=Landscape::TerrainDescriptor(geometry);REQUIRE(raw);const auto mesh=std::make_shared<const Scene::MeshDescriptor>(*raw);
	Picking::PickResult hit{geometry.faces[0].owner,Picking::PickLayer::Infrastructure,1,geometry.vertices[geometry.indices[3]].position,{0,1,0},{4,4}};
	const auto effect=Picking::BuildHoverHighlight(hit);REQUIRE(effect);Scene::MaterialDescriptor material;
	const auto shown=Picking::HighlightLandscapeMesh(geometry,mesh,effect,material);REQUIRE(shown);REQUIRE(*shown);
	for(unsigned c=0;c<3;++c)CHECK((*shown)->indices[c]==mesh->indices[c]);
	CHECK((*shown)->colours[(*shown)->indices[3]]!=mesh->colours[mesh->indices[3]]);
}
TEST_CASE("W42-006 crossing routes on one tile retain distinct authoritative roots")
{
	for(bool tunnel:{false,true}) {
		Levels source;source.lower=true;source.tunnel=tunnel;const auto geometry=Structures(source);const auto owned=std::make_shared<const Landscape::TerrainMesh>(geometry);const auto picker=Picking::TerrainPicker::Build(owned);REQUIRE(picker);
		const Backend::PointerRoute route{Backend::PointerConsumer::World};const auto upper=picker->Cast({{6.5f,10,4.5f+2.5f/32},{0,-1,0}},route),lower=picker->Cast({{6.5f,.9f,4.5f+2.5f/32},{0,-1,0}},route);REQUIRE(upper);REQUIRE(lower);
		CHECK(upper->key.authoritative_id==4*128+4);CHECK(lower->key.authoritative_id==4*128+6);CHECK(upper->key!=lower->key);CHECK(upper->tile==lower->tile);
		const auto raw=Landscape::TerrainDescriptor(geometry);REQUIRE(raw);const auto mesh=std::make_shared<const Scene::MeshDescriptor>(*raw);const auto shown=Picking::HighlightLandscapeMesh(geometry,mesh,Picking::BuildHoverHighlight(upper),Scene::MaterialDescriptor{});REQUIRE(shown);REQUIRE(*shown);
		const auto face=std::ranges::find_if(geometry.faces,[](const auto &f){return f.x==6 && f.y==4;});REQUIRE(face!=geometry.faces.end());const auto index=std::distance(geometry.faces.begin(),face)*3;
		for(unsigned c=0;c<3;++c)CHECK((*shown)->indices[index+c]==mesh->indices[index+c]);
	}
}
TEST_CASE("W42-006 native permits independently selectable bridge above tunnel portal", "[.world3d-ni]")
{
	AutoRestoreBackup settings(_settings_game);InfoFixture fixture;struct Cleanup{~Cleanup(){Snapshot::StopTickSnapshotSource();PoolBase::Clean(PoolType::Normal);}}cleanup;
	auto *company=*Company::Iterate().begin();AutoRestoreBackup actor(_current_company,company->index),local(_local_company,company->index);
	const auto need=[](bool value,const std::string &why){INFO(why);REQUIRE(value);};PrepareBridgeSites(need);const auto upper=PrepareStackedTunnelSite(need);const auto before=InfoMapBytes();REQUIRE(Snapshot::PublishAfterGameTick());const auto root=Snapshot::LatestTickSnapshot();REQUIRE(root);
	const auto input=Landscape::AssembleLandscapeChunk(root,{1,3});REQUIRE(input);Frontend::BridgeAppearance art;art.forms.fill(Frontend::BridgeForm::Wood);for(auto &c:art.colours)for(auto &v:c)v={100,100,100,255};
	const auto geometry=Frontend::BuildVoxelStructures(*input,art,Frontend::RoadAppearance{},Frontend::RailAppearance{});REQUIRE(geometry);const auto picker=Picking::TerrainPicker::Build(std::make_shared<const Landscape::TerrainMesh>(*geometry));REQUIRE(picker);
	const auto hit=picker->Cast({{27.5f+2.5f/32,100,50.5f},{0,-1,0}},{Backend::PointerConsumer::World});REQUIRE(hit);CHECK(hit->key.authoritative_id==upper.base());CHECK(InfoMapBytes()==before);
}
TEST_CASE("W42-006 route selection survives culling but not replacement by lower route")
{
	Levels source;source.lower=true;source.tunnel=true;Snapshot::SnapshotBuilder builder;auto root=builder.BuildAfterTick(source,{},{},{},1);REQUIRE(root);
	const auto mesh=std::make_shared<const Landscape::TerrainMesh>(Structures(source));const auto picker=Picking::TerrainPicker::Build(mesh);REQUIRE(picker);const auto hit=picker->Cast({{6.5f,10,4.5f+2.5f/32},{0,-1,0}},{Backend::PointerConsumer::World});REQUIRE(hit);REQUIRE(hit->route_surface);
	Picking::TerrainInspection inspect;Picking::TerrainInspectionFrame frame;frame.source=root;frame.meshes={mesh};inspect.Present(frame);REQUIRE(inspect.SelectRoute(1,*hit));REQUIRE(inspect.Selected());const auto bound=*inspect.Selected();CHECK(bound.route_surface);
	frame.meshes.clear();inspect.Present(frame);REQUIRE(inspect.Selected());CHECK(inspect.Selected()->key==hit->key);CHECK(inspect.Selected()->bounds.min.y==bound.bounds.min.y);CHECK(inspect.Selected()->bounds.max.y==bound.bounds.max.y);
	source.bridge=false;const std::array<Snapshot::WorldDirtyEvent,1> dirty{{{Snapshot::DirtyCategory::Terrain,Snapshot::TileDirtyRectangle{4,4,5,1}}}};frame.source=builder.BuildAfterTick(source,dirty,{},{},1);REQUIRE(frame.source);frame.meshes={std::make_shared<const Landscape::TerrainMesh>(Structures(source))};inspect.Present(frame);CHECK_FALSE(inspect.Selected());
	Picking::PickBound depot{hit->key,Picking::PickLayer::Infrastructure,{{6,0,4},{7,1,5}},{6,4}};auto legacy=*hit;legacy.route_surface=false;REQUIRE(inspect.SelectPresentedBound(1,legacy,depot));frame.meshes.clear();inspect.Present(frame);REQUIRE(inspect.Selected());CHECK_FALSE(inspect.Selected()->route_surface);
}
TEST_CASE("W42-006 original placement addresses the picked route not its lower tile")
{
	Picking::PickResult hit{{RenderObjectCategory::Tile,45*128+27,1},Picking::PickLayer::Infrastructure,1,{27.578125f,1.25f,50.5f},{0,1,0},{27,50}};
	const auto ground=Frontend::OriginalPlacementPosition(hit,128);CHECK(ground.x==hit.point.x);CHECK(ground.y==hit.point.y);CHECK(ground.z==hit.point.z);
	hit.route_surface=true;const auto upper=Frontend::OriginalPlacementPosition(hit,128);CHECK(upper.x==27.578125f);CHECK(upper.y==hit.point.y);CHECK(upper.z==45.5f);
	hit.key.authoritative_id=45*1024+1000;hit.point.x=std::nextafter(1011.f,0.f);hit.tile={1010,50};CHECK(Frontend::OriginalPlacementPosition(hit,1024).x==std::nextafter(1001.f,0.f));
}
TEST_CASE("W42-006 cached bridge preference changes rebuild no source component and removal leaves no geometry")
{
	Levels source;Snapshot::SnapshotBuilder builder;auto root=builder.BuildAfterTick(source,{},{},{},1);REQUIRE(root);
	const CameraDomain domain{{{0,0,0},{128,8,128}},1};auto state=InitialCameraState(domain);REQUIRE(state);state->target={6,1,4};state->distance=8;const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));
	Landscape::RoadPainter painter{[](const auto &input)->std::optional<Landscape::RoadProxy>{Frontend::BridgeAppearance art;art.forms.fill(Frontend::BridgeForm::Wood);for(auto &c:art.colours)for(auto &v:c)v={100,100,100,255};const auto mesh=Frontend::BuildVoxelStructures(input,art,Frontend::RoadAppearance{},Frontend::RailAppearance{});if(!mesh)return {};return Landscape::RoadProxy{*mesh,{}};},Landscape::RoadProxyMaterial()};
	Landscape::LandscapeScene scene(backend,root,256,{},{},{},painter);
	for(unsigned i=0;i<30000;++i){REQUIRE(scene.Update(root,*camera));const auto s=scene.Statistics();if(s.render_batches && s.ready_batches==s.render_batches && !s.pending_jobs)break;std::this_thread::sleep_for(std::chrono::milliseconds(1));}
	REQUIRE(scene.Statistics().ready_batches==scene.Statistics().render_batches);const auto before=scene.Statistics();
	for(unsigned mode:{1u,2u,0u}) {
		Snapshot::PresentationState prefs;prefs.transparency=mode?1u<<5:0;prefs.invisibility=mode==2?1u<<5:0;root=builder.BuildAfterTick(source,{},{},prefs,1);REQUIRE(root);REQUIRE(scene.Update(root,*camera));
		CHECK(scene.Statistics().component_builds==before.component_builds);CHECK(scene.Statistics().component_uploads==before.component_uploads);
		bool found=false;for(const auto &batch:scene.View())if(Landscape::Contains(batch.batch,{0,0})) {
			found=true;REQUIRE(batch.geometry[2]);CHECK_FALSE(batch.geometry[2]->indices.empty());CHECK(bool(batch.gpu[2])==(mode!=2));
		}
		CHECK(found);
	}
	source.bridge=false;const std::array<Snapshot::WorldDirtyEvent,1> dirty{{{Snapshot::DirtyCategory::Terrain,Snapshot::TileDirtyRectangle{4,4,5,1}}}};root=builder.BuildAfterTick(source,dirty,{},{},1);REQUIRE(root);REQUIRE(scene.UpdateEdits(root,*camera));
	for(const auto &batch:scene.View())if(Landscape::Contains(batch.batch,{0,0})){REQUIRE(batch.geometry[2]);CHECK(batch.geometry[2]->indices.empty());CHECK_FALSE(batch.gpu[2]);}
	REQUIRE(scene.Clear());REQUIRE(backend.Shutdown());
}
