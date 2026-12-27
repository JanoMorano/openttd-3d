/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/static_pick_index.h"
#include "../world3d/picking/dynamic_pick_index.h"
#include "../world3d/picking/terrain_picker.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
namespace {
constexpr auto WorldRoute=Backend::PointerRoute{Backend::PointerConsumer::World};
PickBound Box(uint32_t id,Bounds3 bounds) {return {{RenderObjectCategory::Object,id,9},PickLayer::Structure,bounds,{0,0}};}
void CheckNormal(Vec3 actual,Vec3 expected) {CHECK(actual.x==expected.x);CHECK(actual.y==expected.y);CHECK(actual.z==expected.z);}
}
TEST_CASE("W10-018 bound normals come from the entry slab before point rounding")
{
	const Ray3 ray{{4094.199951171875f,1.6001f,.5f},{.8f,-.6f,0}};
	auto object=Box(1,{{4095,0,0},{4096,1,1}});REQUIRE(ValidPickRay(ray));
	const auto direct=CastPickBound(ray,object);REQUIRE(direct);CheckNormal(direct->hit.normal,{0,1,0});
	StaticPickIndex statics(7);REQUIRE(statics.Update(7,{255,0},1,std::array{object}));
	const auto fixed=statics.Cast(ray,WorldRoute);REQUIRE(fixed);CheckNormal(fixed->normal,{0,1,0});
	object.key.category=RenderObjectCategory::Vehicle;object.layer=PickLayer::Vehicle;
	DynamicPickIndex dynamics(7);REQUIRE(dynamics.Update(7,1,std::array{object}));
	const auto moving=dynamics.Cast(ray,WorldRoute);REQUIRE(moving);CheckNormal(moving->normal,{0,1,0});
}
TEST_CASE("W10-018 slab boundaries inside parallel and maximum range stay inclusive")
{
	const auto box=Box(1,{{0,0,0},{1,1,1}});
	struct Face {Ray3 ray;Vec3 normal;};
	for(const auto &face:std::array{
		Face{{{-1,.5f,.5f},{1,0,0}},{-1,0,0}},Face{{{2,.5f,.5f},{-1,0,0}},{1,0,0}},
		Face{{{.5f,-1,.5f},{0,1,0}},{0,-1,0}},Face{{{.5f,2,.5f},{0,-1,0}},{0,1,0}},
		Face{{{.5f,.5f,-1},{0,0,1}},{0,0,-1}},Face{{{.5f,.5f,2},{0,0,-1}},{0,0,1}}}) {
		const auto hit=CastPickBound(face.ray,box);REQUIRE(hit);CHECK(hit->hit.distance==1);CheckNormal(hit->hit.normal,face.normal);
	}
	const auto inside=CastPickBound({{.5f,.5f,.5f},{.8f,-.6f,0}},box);REQUIRE(inside);CHECK(inside->hit.distance==0);CheckNormal(inside->hit.normal,{-.8f,.6f,0});
	const auto surface=CastPickBound({{0,.5f,.5f},{1,0,0}},box);REQUIRE(surface);CHECK(surface->hit.distance==0);CheckNormal(surface->hit.normal,{-1,0,0});
	CHECK_FALSE(CastPickBound({{-1,2,.5f},{1,0,0}},box));
	const auto distant=CastPickBound({{-4096,.5f,.5f},{1,0,0}},box);REQUIRE(distant);CHECK(distant->hit.distance==4096);
	CHECK_FALSE(CastPickBound({{-4097,.5f,.5f},{1,0,0}},box));
	const auto corner=CastPickBound({{-1,-1,.5f},{float(std::sqrt(.5)),float(std::sqrt(.5)),0}},box);REQUIRE(corner);CheckNormal(corner->hit.normal,{-1,0,0});
}
TEST_CASE("W10-018 candidate composition preserves the global nearest window")
{
	const Ray3 ray{{0,.5f,.5f},{1,0,0}};
	for(bool terrain_anchor:std::array{false,true}) {
		StaticPickIndex statics(7);DynamicPickIndex dynamics(7);
		auto structure=Box(1,{{1,0,0},{2,1,1}}),device=Box(2,{{1.0000075f,0,0},{2,1,1}}),vehicle=Box(3,{{1.000015f,0,0},{2,1,1}});
		device.layer=PickLayer::Device;vehicle.key.category=RenderObjectCategory::Vehicle;vehicle.layer=PickLayer::Vehicle;
		const std::vector<PickBound> fixed=terrain_anchor?std::vector{device}:std::vector{structure,device};
		REQUIRE(statics.Update(7,{0,0},1,fixed));REQUIRE(dynamics.Update(7,1,std::array{vehicle}));
		auto mesh=std::make_shared<Landscape::TerrainMesh>();
		if(terrain_anchor) {mesh->vertices={{{1,0,0}},{{1,0,2}},{{1,2,0}}};mesh->indices={0,1,2};mesh->faces={{{RenderObjectCategory::Tile,40,9},0,0,false}};}
		const auto terrain=TerrainPicker::Build(mesh);REQUIRE(terrain);
		const std::array sources{terrain->Candidates(ray,WorldRoute),statics.Candidates(ray,WorldRoute),dynamics.Candidates(ray,WorldRoute)};
		CHECK(sources[0].size()==(terrain_anchor?1:0));CHECK(sources[1].size()==fixed.size());CHECK(sources[2].size()==1);
		std::array<unsigned,3> order{0,1,2};
		do {std::vector<PickCandidate> hits;for(auto i:order)hits.insert(hits.end(),sources[i].begin(),sources[i].end());
			const auto winner=SelectPick(hits,WorldRoute);REQUIRE(winner);CHECK(winner->key.authoritative_id==2);CHECK(winner->layer==PickLayer::Device);CHECK(winner->key.generation==9);
			std::reverse(hits.begin(),hits.end());REQUIRE(SelectPick(hits,WorldRoute));CHECK(SelectPick(hits,WorldRoute)->key.authoritative_id==2);
		}while(std::next_permutation(order.begin(),order.end()));
		for(const auto route:std::array{Backend::PointerRoute{Backend::PointerConsumer::Window,8},Backend::PointerRoute{Backend::PointerConsumer::None},Backend::PointerRoute{Backend::PointerConsumer::Transient,8}}) {
			CHECK(terrain->Candidates(ray,route).empty());CHECK(statics.Candidates(ray,route).empty());CHECK(dynamics.Candidates(ray,route).empty());
		}
		const Ray3 invalid{{0,0,0},{0,0,0}};CHECK(terrain->Candidates(invalid,WorldRoute).empty());CHECK(statics.Candidates(invalid,WorldRoute).empty());CHECK(dynamics.Candidates(invalid,WorldRoute).empty());
		vehicle.key.category=RenderObjectCategory::Effect;REQUIRE(dynamics.Update(7,2,std::array{vehicle}));CHECK(dynamics.Candidates(ray,WorldRoute).empty());CHECK(dynamics.Candidates(ray,WorldRoute,true).size()==1);
		vehicle.visible=false;REQUIRE(dynamics.Update(7,3,std::array{vehicle}));CHECK(dynamics.Candidates(ray,WorldRoute,true).empty());
		device.interactive=false;REQUIRE(statics.Update(7,{0,0},2,std::array{device}));CHECK(statics.Candidates(ray,WorldRoute).empty());
	}
}
TEST_CASE("W10-018 terrain candidates retain a nearer face than the local tie winner")
{
	auto mesh=std::make_shared<Landscape::TerrainMesh>();
	for(const auto [x,id]:std::array{std::pair{1.f,40u},std::pair{1.0000075f,1u}}) {
		const auto start=uint32_t(mesh->vertices.size());mesh->vertices.insert(mesh->vertices.end(),{{{x,0,0}},{{x,0,2}},{{x,2,0}}});
		mesh->indices.insert(mesh->indices.end(),{start,start+1,start+2});mesh->faces.push_back({{RenderObjectCategory::Tile,id,9},0,0,false});
	}
	const auto terrain=TerrainPicker::Build(mesh);REQUIRE(terrain);const Ray3 ray{{0,.5f,.5f},{1,0,0}};
	const auto local=terrain->Cast(ray,WorldRoute);REQUIRE(local);CHECK(local->key.authoritative_id==1);CHECK(local->distance>1);
	StaticPickIndex statics(7);auto device=Box(2,{{1.000015f,0,0},{2,1,1}});device.layer=PickLayer::Device;REQUIRE(statics.Update(7,{0,0},1,std::array{device}));
	auto hits=terrain->Candidates(ray,WorldRoute);REQUIRE(hits.size()==2);const auto objects=statics.Candidates(ray,WorldRoute);hits.insert(hits.end(),objects.begin(),objects.end());
	const auto global=SelectPick(hits,WorldRoute);REQUIRE(global);CHECK(global->key.category==RenderObjectCategory::Tile);CHECK(global->key.authoritative_id==1);
}
