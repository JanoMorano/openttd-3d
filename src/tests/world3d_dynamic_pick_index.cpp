/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/dynamic_pick_index.h"
#include "../world3d/snapshot/interpolation.h"
#include "../world3d/scene/render_transform.h"
#include "../world3d/coordinate.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
namespace {
constexpr auto WorldRoute=Backend::PointerRoute{Backend::PointerConsumer::World};
PickBound VehicleBound(RenderObjectKey key,Vec3 position,Quaternion rotation={}) {
	Scene::RenderTransform transform;transform.translation=position;transform.rotation=rotation;const auto bounds=Scene::BuildRenderBounds({{-.4f,0,-.1f},{.4f,.4f,.1f}},transform);REQUIRE(bounds);
	return {key,PickLayer::Vehicle,bounds->world,{uint32_t(position.x),uint32_t(position.z)},0,true,true};
}
}
TEST_CASE("W10-004 four vehicle classes stay selectable through every interpolated render phase")
{
	for(uint32_t kind=0;kind<4;++kind) {
		DynamicPickIndex index(9);Snapshot::VehicleRecord before,after;before.key=after.key={RenderObjectCategory::Vehicle,kind,17};before.kind=after.kind=static_cast<Snapshot::VehicleClass>(kind);before.position={0,int32_t((kind*2+2)*16),16};after.position={16,int32_t((kind*2+2)*16),32};
		const Snapshot::SnapshotTiming a{1,1000,false,100},b{2,2000,false,100};
		for(uint64_t phase=0;phase<=1000;++phase) {
			const auto interpolated=Snapshot::Interpolate(&before,&after,a,b,2000+phase);REQUIRE(interpolated);
			const auto position=WorldTransform::FromOpenTTD({float(interpolated->position[0]),float(interpolated->position[1]),float(interpolated->position[2])});const std::array objects{VehicleBound(after.key,position)};REQUIRE(index.Update(9,phase+1,objects));
			const auto hit=index.Cast({{float(phase/1000.0),5,float(kind*2+2)},{0,-1,0}},WorldRoute);REQUIRE(hit);CHECK(hit->key==after.key);CHECK(hit->point.x==Approx(phase/1000.0).margin(1e-5));CHECK(hit->point.y==Approx(.9+phase/2000.0).margin(1e-5));CHECK(hit->normal.y==1);CHECK(hit->tile==PickTile{phase==1000?1u:0u,kind*2+2});
		}CHECK(index.Statistics().builds==1);CHECK(index.Statistics().refits==1000);CHECK(index.Statistics().nodes<=2);REQUIRE(index.Update(9,1002,{}));CHECK_FALSE(index.Cast({{1,5,float(kind*2+2)},{0,-1,0}},WorldRoute));
		after.key.generation=18;const std::array reused{VehicleBound(after.key,{1,1,float(kind*2+2)})};REQUIRE(index.Update(9,1003,reused));const auto hit=index.Cast({{1,5,float(kind*2+2)},{0,-1,0}},WorldRoute);REQUIRE(hit);CHECK(hit->key.generation==18);
	}
}
TEST_CASE("W10-004 refits moving bounds while bad or stale frames preserve the prior frame")
{
	DynamicPickIndex index(9);std::vector<PickBound> objects{VehicleBound({RenderObjectCategory::Vehicle,1,4},{0,0,0}),VehicleBound({RenderObjectCategory::Vehicle,2,4},{10,0,0})};REQUIRE(index.Update(9,1,objects));
	objects[0]=VehicleBound(objects[0].key,{20,0,0},{0,.70710677f,0,.70710677f});objects[1]=VehicleBound(objects[1].key,{30,0,0});std::reverse(objects.begin(),objects.end());REQUIRE(index.Update(9,2,objects));CHECK(index.Statistics().builds==1);CHECK(index.Statistics().refits==1);CHECK_FALSE(index.Cast({{0,5,0},{0,-1,0}},WorldRoute));const auto moved=index.Cast({{20,5,.35f},{0,-1,0}},WorldRoute);REQUIRE(moved);CHECK(moved->key.authoritative_id==1);
	for(unsigned defect=0;defect<4;++defect) {auto bad=objects;switch(defect) {case 0:bad[0].bounds.max.y=NAN;break;case 1:bad[0].key.generation=0;break;case 2:bad[0].key.category=RenderObjectCategory::Object;break;case 3:bad.push_back(bad[0]);break;}CHECK_FALSE(index.Update(9,3,bad));CHECK(index.Statistics().frame==2);REQUIRE(index.Cast({{20,5,0},{0,-1,0}},WorldRoute));}
	CHECK_FALSE(index.Update(8,3,objects));CHECK_FALSE(index.Update(9,1,objects));CHECK_FALSE(index.Update(9,0,objects));CHECK_FALSE(index.Cast({{20,5,0},{0,-1,0}},{Backend::PointerConsumer::Window,1}));
	auto effect=VehicleBound({RenderObjectCategory::Effect,8,4},{0,0,0});effect.layer=PickLayer::Gizmo;const std::array effects{effect};REQUIRE(index.Update(9,3,effects));CHECK_FALSE(index.Cast({{0,5,0},{0,-1,0}},WorldRoute));REQUIRE(index.Cast({{0,5,0},{0,-1,0}},WorldRoute,true));effect.visible=false;REQUIRE(index.Update(9,4,std::array{effect}));CHECK_FALSE(index.Cast({{0,5,0},{0,-1,0}},WorldRoute,true));
}
TEST_CASE("W10-004 BVH refit changes spatial membership and rejects invalid data atomically")
{
	const std::array boxes{Bounds3{{0,0,0},{1,1,1}},Bounds3{{10,0,0},{11,1,1}}};auto bvh=PickBvh::Build(boxes);REQUIRE(bvh);const auto nodes=bvh->NodeCount();const std::array moved{Bounds3{{20,0,0},{21,1,1}},Bounds3{{30,0,0},{31,1,1}}};REQUIRE(bvh->Refit(moved));CHECK(bvh->NodeCount()==nodes);CHECK(bvh->Query({{.5f,3,.5f},{0,-1,0}}).empty());const auto hit=bvh->Query({{20.5f,3,.5f},{0,-1,0}});REQUIRE(hit.size()==1);CHECK(hit[0]==0);
	CHECK_FALSE(bvh->Refit({}));auto bad=moved;bad[0].min.x=INFINITY;CHECK_FALSE(bvh->Refit(bad));CHECK(bvh->Query({{20.5f,3,.5f},{0,-1,0}}).size()==1);
	std::vector<Bounds3> many,repositioned;for(unsigned i=0;i<32;++i) {many.push_back({{float(i),0,0},{float(i)+.5f,1,1}});repositioned.push_back({{100+float(i)*2,0,0},{100.5f+float(i)*2,1,1}});}auto tree=PickBvh::Build(many);REQUIRE(tree);CHECK(tree->NodeCount()>1);REQUIRE(tree->Refit(repositioned));const auto nested=tree->Query({{150.25f,3,.5f},{0,-1,0}});REQUIRE(nested.size()==1);CHECK(nested[0]==25);CHECK(tree->Query({{.25f,3,.5f},{0,-1,0}}).empty());
}
