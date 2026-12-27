/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/picking/static_pick_index.h"
#include "../world3d/picking/dynamic_pick_index.h"
#include "../world3d/backend/null_backend.h"
#include <bit>
#include <filesystem>
#include <fstream>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
namespace {
std::shared_ptr<Snapshot::WorldSnapshot> ProxyRoot(uint64_t revision=1,uint64_t epoch=77) {
	auto root=std::make_shared<Snapshot::WorldSnapshot>();root->world_epoch=epoch;root->revision=revision;root->width=root->height=64;
	auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>();
	std::vector<Snapshot::TerrainRecord> terrain;
	for(auto point:std::array<PickTile,3>{{{10,11},{11,11},{20,21}}}) {Snapshot::TerrainRecord t;t.x=point.x;t.y=point.y;t.base_height=4;t.key={RenderObjectCategory::Tile,t.y*64+t.x,epoch};t.tile_class=Snapshot::TileClass::Clear;terrain.push_back(t);}
	const std::vector<Snapshot::StructureRecord> structures{
		{{RenderObjectCategory::Industry,8,104},10,11,Snapshot::StructureClass::Industry},
		{{RenderObjectCategory::Industry,8,104},11,11,Snapshot::StructureClass::Industry},
		{{RenderObjectCategory::Station,9,108},20,21,Snapshot::StructureClass::Station}};
	Snapshot::ChunkDomains domains;domains.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(terrain);domains.structures=std::make_shared<const std::vector<Snapshot::StructureRecord>>(structures);
	(*chunks)[{0,0}]=domains;(*chunks)[{1,0}]=domains;root->chunks=chunks;
	std::vector<Snapshot::VehicleRecord> vehicles;
	for(unsigned i=0;i<4;++i) {Snapshot::VehicleRecord v;v.key={RenderObjectCategory::Vehicle,i,200+i};v.kind=Snapshot::VehicleClass(i);v.position={int32_t((30+2*i)*16),31*16,32};vehicles.push_back(v);}
	root->vehicles=std::make_shared<const std::vector<Snapshot::VehicleRecord>>(std::move(vehicles));return root;
}
void Near(Vec3 point,Vec3 expected) {CHECK(point.x==Approx(expected.x).margin(1e-5));CHECK(point.y==Approx(expected.y).margin(1e-5));CHECK(point.z==Approx(expected.z).margin(1e-5));}
void SameCaptureFacets(const std::vector<InspectionFacet> &actual,const std::vector<InspectionFacet> &expected) {
	REQUIRE(actual.size()==expected.size());
	for(size_t i=0;i<actual.size();++i) {
		const auto &a=actual[i],&b=expected[i];CHECK(a.key==b.key);CHECK(a.render_key==b.render_key);CHECK(a.layer==b.layer);CHECK(a.tile==b.tile);CHECK(a.coverage==b.coverage);CHECK(a.uv0==b.uv0);
		for(unsigned c=0;c<3;++c)CHECK(std::bit_cast<std::array<uint32_t,3>>(a.positions[c])==std::bit_cast<std::array<uint32_t,3>>(b.positions[c]));
	}
}
std::vector<InspectionFacet> LegacyCaptureFacets(const std::vector<InspectionProxyView> &views) {
	std::vector<InspectionFacet> expected;
	for(const auto &view:views){const auto part=BuildInspectionFacets(view);REQUIRE(part);expected.insert(expected.end(),part.Value().begin(),part.Value().end());}
	return expected;
}
}
TEST_CASE("W10-019 owned proxy actors deduplicate footprints and retain exact four vehicle class identities") {
	const auto root=ProxyRoot();const auto actors=BuildInspectionProxyActors(*root);REQUIRE(actors);REQUIRE(actors->size()==6);
	const auto &industry=(*actors)[0];CHECK(industry.key==RenderObjectKey{RenderObjectCategory::Station,9,108});
	const auto found=std::find_if(actors->begin(),actors->end(),[](const auto &actor){return actor.key.category==RenderObjectCategory::Industry;});REQUIRE(found!=actors->end());
	Near(found->pick.bounds.min,{10,1,11});Near(found->pick.bounds.max,{12,2.4f,12});CHECK(found->pick.tile==PickTile{10,11});
	unsigned vehicles=0;for(const auto &actor:*actors)if(actor.key.category==RenderObjectCategory::Vehicle) {
		const auto id=actor.key.authoritative_id;CHECK(actor.key.generation==200+id);Near(actor.transform.translation,{float(30+2*id),1,31});
		Near(actor.pick.bounds.min,{float(30+2*id)-.45f,1,30.4f});Near(actor.pick.bounds.max,{float(30+2*id)+.45f,1.5f,31.6f});CHECK(actor.pick.layer==PickLayer::Vehicle);++vehicles;
	}CHECK(vehicles==4);
}
TEST_CASE("W10-019 actual registry submission and authored picking agree through deletion reuse movement and reset") {
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({640,480,1280,960}));
	InspectionProxyScene scene(backend);auto root=ProxyRoot();REQUIRE(scene.Update(root,true));auto views=scene.View();REQUIRE(views.size()==6);CHECK(backend.Objects()->LiveCount()==6);
	StaticPickIndex statics(77);DynamicPickIndex dynamics(77);std::vector<PickBound> a,b;
	for(const auto &view:views) {
		const auto submitted=backend.Objects()->Info(view.object);REQUIRE(submitted);CHECK(submitted.Value().key==view.actor.key);
		Near(submitted.Value().transform.translation,view.actor.transform.translation);
		const auto mesh=backend.Meshes()->Info(submitted.Value().mesh);REQUIRE(mesh);
		const auto transformed=Scene::BuildRenderBounds(mesh.Value().bounds,submitted.Value().transform);REQUIRE(transformed);
		Near(transformed->world.min,view.actor.pick.bounds.min);Near(transformed->world.max,view.actor.pick.bounds.max);
		(view.actor.pick.layer==PickLayer::Vehicle?b:a).push_back(view.actor.pick);
	}
	REQUIRE(statics.Update(77,{0,0},1,a));REQUIRE(dynamics.Update(77,1,b));
	const auto hit=statics.Cast({{11,10,11.5f},{0,-1,0}},{Backend::PointerConsumer::World});REQUIRE(hit);CHECK(hit->key==RenderObjectKey{RenderObjectCategory::Industry,8,104});
	const auto vehicle=dynamics.Cast({{30,5,31},{0,-1,0}},{Backend::PointerConsumer::World});REQUIRE(vehicle);CHECK(vehicle->key==RenderObjectKey{RenderObjectCategory::Vehicle,0,200});
	const auto old=std::find_if(views.begin(),views.end(),[](const auto &view){return view.actor.key.authoritative_id==0;});REQUIRE(old!=views.end());const auto handle=old->object;
	auto moved=ProxyRoot(2);auto records=*moved->vehicles;records[0].position.x+=16;records.erase(records.begin()+1);moved->vehicles=std::make_shared<const std::vector<Snapshot::VehicleRecord>>(records);
	REQUIRE(scene.Update(moved,true));CHECK(scene.View().size()==5);CHECK(backend.Objects()->LiveCount()==5);REQUIRE(backend.Objects()->Info(handle));Near(backend.Objects()->Info(handle).Value().transform.translation,{31,1,31});
	records[0].key.generation=500;moved->revision=3;moved->vehicles=std::make_shared<const std::vector<Snapshot::VehicleRecord>>(records);REQUIRE(scene.Update(moved,true));CHECK_FALSE(backend.Objects()->Info(handle));
	CHECK_FALSE(scene.Update(root,true));CHECK(scene.View().size()==5);
	REQUIRE(scene.Update(ProxyRoot(1,78),true));CHECK(scene.View().size()==6);
	REQUIRE(scene.Update({},false));CHECK(scene.View().empty());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);REQUIRE(backend.Shutdown());
}
TEST_CASE("W10-019 disabled malformed and empty roots never create phantom proxy identities") {
	CHECK(InspectionFixtureEnabled("inspection-v1",false));CHECK_FALSE(InspectionFixtureEnabled("inspection-v1",true));
	CHECK_FALSE(InspectionFixtureEnabled("",false));CHECK_FALSE(InspectionFixtureEnabled("inspection-v10",false));
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));InspectionProxyScene scene(backend);
	REQUIRE(scene.Update(ProxyRoot(),false));CHECK(scene.View().empty());CHECK(backend.Objects()->LiveCount()==0);
	CHECK_FALSE(scene.Update({},true));auto bad=ProxyRoot();bad->world_epoch=0;CHECK_FALSE(scene.Update(bad,true));
	bad=ProxyRoot();auto vehicles=*bad->vehicles;vehicles[0].key.generation=0;bad->vehicles=std::make_shared<const std::vector<Snapshot::VehicleRecord>>(vehicles);CHECK_FALSE(scene.Update(bad,true));CHECK(scene.View().empty());
	REQUIRE(scene.Clear());REQUIRE(backend.Shutdown());
}
TEST_CASE("W10-019 anchor-only houses and objects retain their full source footprint") {
	auto root=ProxyRoot();auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*root->chunks);
	for(auto &[address,domains]:*chunks) {
		Snapshot::StructureRecord house{{RenderObjectCategory::House,714,400},10,11,Snapshot::StructureClass::House};house.footprint_x=2;house.footprint_y=3;
		domains.structures=std::make_shared<const std::vector<Snapshot::StructureRecord>>(std::vector{house});
	}root->chunks=chunks;root->vehicles=std::make_shared<const std::vector<Snapshot::VehicleRecord>>();
	const auto actors=BuildInspectionProxyActors(*root);REQUIRE(actors);REQUIRE(actors->size()==1);Near(actors->front().pick.bounds.min,{10,1,11});Near(actors->front().pick.bounds.max,{12,2.4f,14});
}

TEST_CASE("W10-020 native groups control actual submitted material and visible pick membership") {
	using S=Snapshot::StructureClass;using P=PickTransparency;
	for(const auto &[kind,group]:std::array<std::pair<S,P>,8>{{{S::House,P::Houses},{S::Industry,P::Industries},{S::Object,P::Structures},{S::Station,P::Buildings},{S::Airport,P::Buildings},{S::RailDepot,P::Buildings},{S::RoadDepot,P::Buildings},{S::TunnelPortal,P::None}}}) {
		CHECK(InspectionTransparency(kind)==group);
		auto root=ProxyRoot();auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*root->chunks);
		for(auto &[address,domains]:*chunks)domains.structures=std::make_shared<const std::vector<Snapshot::StructureRecord>>(std::vector{Snapshot::StructureRecord{{RenderObjectCategory::House,714,400},10,11,kind}});
		root->chunks=chunks;root->vehicles=std::make_shared<const std::vector<Snapshot::VehicleRecord>>();
		auto prefs=std::make_shared<Snapshot::PresentationState>();root->presentation=prefs;
		Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));InspectionProxyScene scene(backend);
		REQUIRE(scene.Update(root,true));auto view=scene.View();REQUIRE(view.size()==1);CHECK(view[0].actor.transparency==group);
		const auto old_object=view[0].object;const auto old=backend.Objects()->Info(old_object);REQUIRE(old);
		const auto base=backend.Materials()->Info(old.Value().material);REQUIRE(base);
		if(group!=P::None)prefs->transparency=1u<<uint8_t(group);
		REQUIRE(scene.Update(root,true));view=scene.View();REQUIRE(view.size()==1);const auto draw=backend.Objects()->Info(view[0].object);REQUIRE(draw);
		const auto material=backend.Materials()->Info(draw.Value().material);REQUIRE(material);
		if(group!=P::None) {
			CHECK(draw.Value().layer==Scene::RenderLayer::Transparent);CHECK(material.Value().descriptor.mode==Scene::MaterialMode::Transparent);CHECK(material.Value().descriptor.base_colour[3]==Approx(.35f));
			CHECK(AdmitVisiblePick(view[0].actor.pick,group,*prefs));CHECK_FALSE(AdmitVisiblePick(view[0].actor.pick,group,*prefs,true));
			prefs->invisibility=prefs->transparency;REQUIRE(scene.Update(root,true));CHECK(scene.View().empty());CHECK(backend.Objects()->LiveCount()==0);
		} else {CHECK(draw.Value().layer==Scene::RenderLayer::OpaqueObjects);CHECK(view[0].object==old_object);}
		prefs->transparency=prefs->invisibility=0;REQUIRE(scene.Update(root,true));REQUIRE(scene.View().size()==1);
		const auto restored=backend.Objects()->Info(scene.View()[0].object);REQUIRE(restored);const auto restored_material=backend.Materials()->Info(restored.Value().material);REQUIRE(restored_material);
		CHECK(restored_material.Value().descriptor.base_colour==base.Value().descriptor.base_colour);
		REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);REQUIRE(backend.Shutdown());
	}
}
TEST_CASE("W10-020 hover rebinds only full selected key with finite immutable material variants") {
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));InspectionProxyScene scene(backend);auto root=ProxyRoot();
	REQUIRE(scene.Update(root,true));const auto base=scene.View();REQUIRE(base.size()==6);
	const auto selected=base[0].actor.key;const auto other=base[1].actor.key;
	PickResult hit{selected,PickLayer::Structure,1,{20,1,21},{0,1,0},{20,21},0};
	const auto effect=BuildHoverHighlight(hit);REQUIRE(effect);REQUIRE(scene.Update(root,true,effect));
	for(const auto &view:scene.View()) {
		const auto old=std::find_if(base.begin(),base.end(),[&](const auto &b){return b.actor.key==view.actor.key;});REQUIRE(old!=base.end());
		const auto draw=backend.Objects()->Info(view.object);REQUIRE(draw);const auto material=backend.Materials()->Info(draw.Value().material);REQUIRE(material);
		const auto proxy=Scene::BuildDiagnosticProxy(view.actor.kind);REQUIRE(proxy);
		if(view.actor.key==selected) {CHECK(view.object!=old->object);CHECK(material.Value().descriptor.base_colour==ApplyHoverTint(*effect,selected,proxy->material)->base_colour);}
		else {CHECK(view.object==old->object);CHECK(material.Value().descriptor.base_colour==proxy->material.base_colour);}
	}
	const auto stable=scene.View()[0].object;REQUIRE(scene.Update(root,true,effect));CHECK(scene.View()[0].object==stable);
	for(unsigned i=0;i<1000;++i) {hit.key=i%2?selected:other;hit.layer=PickLayer(i%6);REQUIRE(scene.Update(root,true,BuildHoverHighlight(hit,true,i%7!=0)));CHECK(backend.Materials()->LiveCount()<=3*16);CHECK(backend.Meshes()->LiveCount()==3);}
	REQUIRE(scene.Update(root,true));const auto cleared=scene.View();for(const auto &view:cleared) {const auto draw=backend.Objects()->Info(view.object);REQUIRE(draw);CHECK(backend.Materials()->Info(draw.Value().material).Value().descriptor.base_colour==Scene::BuildDiagnosticProxy(view.actor.kind)->material.base_colour);}
	hit.key.generation++;REQUIRE(scene.Update(root,true,BuildHoverHighlight(hit)));for(const auto &view:scene.View()) {const auto old=std::find_if(cleared.begin(),cleared.end(),[&](const auto &v){return v.actor.key==view.actor.key;});REQUIRE(old!=cleared.end());CHECK(view.object==old->object);}
	REQUIRE(scene.Update({},false));CHECK(backend.Materials()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-010 inspection capture reuses unchanged exact facets and healthy rejected input") {
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));InspectionProxyScene scene(backend);CHECK_FALSE(scene.Capture());const auto root=ProxyRoot(2);
	REQUIRE(scene.Update(root,true));const auto first=scene.Capture();REQUIRE(first);REQUIRE(first.Value());REQUIRE(first.Value()->views.size()==6);REQUIRE_FALSE(first.Value()->facets.empty());const auto expected=LegacyCaptureFacets(scene.View());SameCaptureFacets(first.Value()->facets,expected);
	for(unsigned i=0;i<3;++i){REQUIRE(scene.Update(root,true));const auto repeated=scene.Capture();REQUIRE(repeated);CHECK(repeated.Value()==first.Value());CHECK(repeated.Value()->facets.data()==first.Value()->facets.data());SameCaptureFacets(repeated.Value()->facets,expected);}
	CHECK_FALSE(scene.Update(ProxyRoot(1),true));const auto preserved=scene.Capture();REQUIRE(preserved);CHECK(preserved.Value()==first.Value());SameCaptureFacets(preserved.Value()->facets,expected);
	REQUIRE(backend.Suspend());CHECK_FALSE(scene.Capture());REQUIRE(backend.Resume());const auto resumed=scene.Capture();REQUIRE(resumed);CHECK(resumed.Value()==first.Value());
	REQUIRE(scene.Clear());const auto cleared=scene.Capture();if(cleared){CHECK(cleared.Value()!=first.Value());CHECK(cleared.Value()->views.empty());CHECK(cleared.Value()->facets.empty());}SameCaptureFacets(first.Value()->facets,expected);REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-010 inspection capture edits deletion generations and epoch retain immutable old owners") {
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));InspectionProxyScene scene(backend);const auto root=ProxyRoot();REQUIRE(scene.Update(root,true));const auto first=scene.Capture();REQUIRE(first);const auto expected=first.Value()->facets;const auto geometry=first.Value()->views.front().component_geometry[0];REQUIRE(geometry);const auto old_object=first.Value()->views.front().object;
	auto moved=ProxyRoot(2);auto vehicles=*moved->vehicles;vehicles[0].position.x+=16;vehicles.erase(vehicles.begin()+1);vehicles[1].key.generation=500;moved->vehicles=std::make_shared<const std::vector<Snapshot::VehicleRecord>>(vehicles);REQUIRE(scene.Update(moved,true));const auto next=scene.Capture();REQUIRE(next);CHECK(next.Value()!=first.Value());CHECK(next.Value()->views.size()==5);SameCaptureFacets(next.Value()->facets,LegacyCaptureFacets(scene.View()));SameCaptureFacets(first.Value()->facets,expected);
	const auto vehicle=std::ranges::find_if(next.Value()->views,[](const auto &v){return v.actor.key.category==RenderObjectCategory::Vehicle && v.actor.key.authoritative_id==0;});REQUIRE(vehicle!=next.Value()->views.end());Near(vehicle->actor.transform.translation,{31,1,31});
	CHECK(std::none_of(next.Value()->facets.begin(),next.Value()->facets.end(),[](const auto &f){return f.key==RenderObjectKey{RenderObjectCategory::Vehicle,1,201} || f.key==RenderObjectKey{RenderObjectCategory::Vehicle,2,202};}));CHECK(std::any_of(next.Value()->facets.begin(),next.Value()->facets.end(),[](const auto &f){return f.key==RenderObjectKey{RenderObjectCategory::Vehicle,2,500};}));
	REQUIRE(scene.Update(ProxyRoot(1,78),true));const auto epoch=scene.Capture();REQUIRE(epoch);CHECK(epoch.Value()!=next.Value());CHECK(epoch.Value()->views.size()==6);SameCaptureFacets(epoch.Value()->facets,LegacyCaptureFacets(scene.View()));
	REQUIRE(scene.Clear());CHECK_FALSE(backend.Objects()->Info(old_object));CHECK(first.Value()->views.front().component_geometry[0]==geometry);REQUIRE_FALSE(geometry->positions.empty());SameCaptureFacets(first.Value()->facets,expected);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-010 inspection capture invalidates hover transparency geometry detail and camera LOD") {
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));InspectionProxyScene scene(backend);const auto root=ProxyRoot();auto prefs=std::make_shared<Snapshot::PresentationState>();root->presentation=prefs;Frontend::GeometryView near;near.camera=Vec3{8,16,8};REQUIRE(scene.Update(root,true,{},nullptr,near));const auto first=scene.Capture();REQUIRE(first);const auto expected=first.Value()->facets;
	const auto selected=first.Value()->views.front().actor.key;const HoverRenderItem hover{selected,Scene::RenderLayer::Selection,{.65f,1.f,.25f}};REQUIRE(scene.Update(root,true,hover,nullptr,near));const auto highlighted=scene.Capture();REQUIRE(highlighted);CHECK(highlighted.Value()!=first.Value());SameCaptureFacets(highlighted.Value()->facets,LegacyCaptureFacets(scene.View()));
	prefs->transparency=1u<<uint8_t(PickTransparency::Industries);REQUIRE(scene.Update(root,true,hover,nullptr,near));const auto transparent=scene.Capture();REQUIRE(transparent);CHECK(transparent.Value()!=highlighted.Value());SameCaptureFacets(transparent.Value()->facets,LegacyCaptureFacets(scene.View()));
	prefs->invisibility=prefs->transparency;REQUIRE(scene.Update(root,true,hover,nullptr,near));const auto hidden=scene.Capture();REQUIRE(hidden);CHECK(hidden.Value()!=transparent.Value());CHECK(hidden.Value()->views.size()==5);CHECK(std::none_of(hidden.Value()->facets.begin(),hidden.Value()->facets.end(),[](const auto &f){return f.key.category==RenderObjectCategory::Industry;}));
	prefs->voxel_detail=1;REQUIRE(scene.Update(root,true,hover,nullptr,near));const auto detail=scene.Capture();REQUIRE(detail);CHECK(detail.Value()!=hidden.Value());
	Frontend::GeometryView far;far.camera=Vec3{8,160,8};REQUIRE(scene.Update(root,true,hover,nullptr,far));const auto distant=scene.Capture();REQUIRE(distant);CHECK(distant.Value()!=detail.Value());SameCaptureFacets(distant.Value()->facets,LegacyCaptureFacets(scene.View()));
	REQUIRE(scene.Update(root,true,hover,nullptr,far));const auto stable=scene.Capture();REQUIRE(stable);CHECK(stable.Value()==distant.Value());SameCaptureFacets(first.Value()->facets,expected);REQUIRE(scene.Clear());REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-010 inspection authored join preserves original diagnostic order exact ownership and removal") {
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/facilities/road.vox.json");REQUIRE(file);const auto art=Frontend::ReadRoadFacilityAppearance(std::string{std::istreambuf_iterator<char>(file),{}});REQUIRE(art);
	const RenderObjectKey station{RenderObjectCategory::Station,9,108};const auto root=ProxyRoot();auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*root->chunks);
	for(auto &[address,domains]:*chunks) {
		domains.structures=std::make_shared<const std::vector<Snapshot::StructureRecord>>(std::vector<Snapshot::StructureRecord>{{station,10,11,Snapshot::StructureClass::Station,3,0},{station,11,11,Snapshot::StructureClass::Station,0,0},{{RenderObjectCategory::Industry,8,104},20,21,Snapshot::StructureClass::Industry}});
		auto terrain=*domains.terrain;std::vector<Snapshot::InfrastructureRecord> roads;for(auto &tile:terrain){if(tile.x<12)tile.tile_class=Snapshot::TileClass::Station;Snapshot::InfrastructureRecord road;road.key=tile.key;road.x=tile.x;road.y=tile.y;if(tile.x==10){road.road_type=0;road.road_connections=8;}roads.push_back(road);}domains.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::move(terrain));domains.infrastructure=std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(std::move(roads));
	}root->chunks=chunks;const auto authored=Frontend::BuildVoxelRoadFacilities(*root,art.Value());REQUIRE(authored);REQUIRE(authored->size()==1);const auto diagnostic=Scene::BuildDiagnosticProxy(Scene::ProxyClass::Station);REQUIRE(diagnostic);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));InspectionProxyScene scene(backend,false,{},art.Value());REQUIRE(scene.Update(root,true));const auto first=scene.Capture();REQUIRE(first);REQUIRE(first.Value()->views.size()==6);
	const std::vector<RenderObjectKey> order{{RenderObjectCategory::Industry,8,104},{RenderObjectCategory::Vehicle,0,200},{RenderObjectCategory::Vehicle,1,201},{RenderObjectCategory::Vehicle,2,202},{RenderObjectCategory::Vehicle,3,203},station};for(size_t i=0;i<order.size();++i)CHECK(first.Value()->views[i].actor.key==order[i]);
	const auto &joined=first.Value()->views.back();REQUIRE(joined.actor.geometry);CHECK(joined.actor.geometry->indices.size()==authored->front().mesh.indices.size()+diagnostic->mesh.indices.size());Near(joined.actor.pick.bounds.min,{10,1,11});Near(joined.actor.pick.bounds.max,{12,2,12});CHECK(backend.Objects()->LiveCount()==6);SameCaptureFacets(first.Value()->facets,LegacyCaptureFacets(scene.View()));
	auto next=std::make_shared<Snapshot::WorldSnapshot>(*root);next->revision=2;REQUIRE(scene.Update(next,true));const auto repeated=scene.Capture();REQUIRE(repeated);SameCaptureFacets(repeated.Value()->facets,first.Value()->facets);CHECK(repeated.Value()->views.back().object==joined.object);CHECK(repeated.Value()->views.back().actor.geometry==joined.actor.geometry);
	auto road_only=std::make_shared<Snapshot::ChunkDomainsMap>(*chunks);for(auto &[address,domains]:*road_only){auto structures=*domains.structures;structures.erase(structures.begin()+1);domains.structures=std::make_shared<const std::vector<Snapshot::StructureRecord>>(std::move(structures));}next=std::make_shared<Snapshot::WorldSnapshot>(*next);next->revision=3;next->chunks=road_only;REQUIRE(scene.Update(next,true));const auto removed=scene.Capture();REQUIRE(removed);REQUIRE(removed.Value()->views.size()==6);const auto &plain=removed.Value()->views.back();CHECK(plain.actor.key==station);CHECK(plain.actor.geometry->indices.size()==authored->front().mesh.indices.size());CHECK(plain.actor.geometry!=joined.actor.geometry);CHECK(backend.Objects()->LiveCount()==6);SameCaptureFacets(first.Value()->facets,LegacyCaptureFacets(first.Value()->views));
	REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);REQUIRE(backend.Shutdown());
}
