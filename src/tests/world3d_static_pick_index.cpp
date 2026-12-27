/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/static_pick_index.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
namespace {
constexpr auto WorldRoute=Backend::PointerRoute{Backend::PointerConsumer::World};
PickBound Object(uint32_t id,float x,float z,uint64_t generation=9) {return {{RenderObjectCategory::Object,id,generation},PickLayer::Structure,{{x,0,z},{x+.08f,1,z+.08f}},{uint32_t(x),uint32_t(z)},0,true,true};}
}
TEST_CASE("W10-003 ten thousand static bounds update only one relevant chunk")
{
	StaticPickIndex index(7);std::array<std::vector<PickBound>,4> chunks;
	for(uint32_t id=0;id<10000;++id) {const uint32_t x=id%100,z=id/100;chunks[x/50+(z/50)*2].push_back(Object(id,(x%50)*.25f+(x>=50?16:0),(z%50)*.25f+(z>=50?16:0)));}
	for(uint32_t i=0;i<4;++i)REQUIRE(index.Update(7,{i%2,i/2},1,chunks[i]));
	const auto before=index.Statistics();CHECK(before.chunks==4);CHECK(before.objects==10000);CHECK(before.nodes<=20000);CHECK(before.builds==4);
	struct Sample {uint32_t id;float x,z;PickTile tile;};
	for(const auto sample:std::array{Sample{0,.04f,.04f,{0,0}},Sample{345,11.29f,.79f,{11,0}},Sample{4999,28.29f,12.29f,{28,12}},Sample{9999,28.29f,28.29f,{28,28}}}) {const auto hit=index.Cast({{sample.x,3,sample.z},{0,-1,0}},WorldRoute);REQUIRE(hit);CHECK(hit->key.authoritative_id==sample.id);CHECK(hit->key.generation==9);CHECK(hit->distance==2);CHECK(hit->normal.y==1);CHECK(hit->point.y==1);CHECK(hit->tile==sample.tile);}
	for(uint32_t i=0;i<4;++i)REQUIRE(index.Update(7,{i%2,i/2},1,chunks[i]));CHECK(index.Statistics().builds==4);
	chunks[0][0].bounds.min.y=2;chunks[0][0].bounds.max.y=3;const auto retained=index.Cast({{.04f,5,.04f},{0,-1,0}},WorldRoute);REQUIRE(retained);CHECK(retained->point.y==1);REQUIRE(index.Update(7,{0,0},2,chunks[0]));CHECK(index.Statistics().builds==5);const auto moved=index.Cast({{.04f,5,.04f},{0,-1,0}},WorldRoute);REQUIRE(moved);CHECK(moved->point.y==3);CHECK(moved->key.authoritative_id==0);
	const auto unchanged=index.Cast({{28.29f,5,28.29f},{0,-1,0}},WorldRoute);REQUIRE(unchanged);CHECK(unchanged->key.authoritative_id==9999);CHECK(unchanged->point.y==1);
	REQUIRE(index.Remove(7,{0,0}));CHECK(index.Statistics().objects==7500);CHECK_FALSE(index.Cast({{.04f,5,.04f},{0,-1,0}},WorldRoute));index.Clear();CHECK(index.Statistics().chunks==0);CHECK(index.Statistics().nodes==0);
}
TEST_CASE("W10-003 invalid replacements preserve old generation and visible nearest proxy")
{
	StaticPickIndex index(7,64);std::vector<PickBound> objects{Object(2,0,0),Object(1,0,0)};objects[0].bounds.max.y=2;REQUIRE(index.Update(7,{0,0},1,objects));
	const Ray3 ray{{.04f,4,.04f},{0,-1,0}};REQUIRE(index.Cast(ray,WorldRoute));CHECK(index.Cast(ray,WorldRoute)->key.authoritative_id==2);
	for(unsigned defect=0;defect<5;++defect) {auto bad=objects;switch(defect) {case 0:bad[0].key.generation=0;break;case 1:bad[0].bounds.min.x=INFINITY;break;case 2:bad[0].bounds.min.y=5;break;case 3:bad[0].key.category=RenderObjectCategory::Vehicle;break;case 4:bad.push_back(bad[0]);break;}CHECK_FALSE(index.Update(7,{0,0},2,bad));CHECK(index.Statistics().builds==1);CHECK(index.Cast(ray,WorldRoute)->key.generation==9);}
	CHECK_FALSE(index.Update(8,{0,0},2,objects));CHECK_FALSE(index.Update(7,{0,0},0,objects));CHECK_FALSE(index.Update(7,{256,0},2,objects));CHECK_FALSE(index.Remove(8,{0,0}));
	objects[0].visible=false;REQUIRE(index.Update(7,{0,0},2,objects));CHECK(index.Cast(ray,WorldRoute)->key.authoritative_id==1);objects[1].interactive=false;REQUIRE(index.Update(7,{0,0},3,objects));CHECK_FALSE(index.Cast(ray,WorldRoute));
	objects={Object(2,0,0,10)};REQUIRE(index.Update(7,{0,0},4,objects));CHECK(index.Cast(ray,WorldRoute)->key.generation==10);CHECK_FALSE(index.Update(7,{0,0},3,objects));CHECK_FALSE(index.Cast(ray,{Backend::PointerConsumer::Window,8}));
	for(uint32_t i=1;i<64;++i)REQUIRE(index.Update(7,{i,0},1,std::array{Object(i+100,float(i*16),0)}));CHECK(index.Statistics().chunks==64);CHECK_FALSE(index.Update(7,{64,0},1,objects));CHECK(index.Statistics().chunks==64);
}
