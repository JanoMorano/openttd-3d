/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/pick_result.h"
#include <numeric>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
namespace {
PickCandidate Candidate(PickLayer layer,double distance,uint32_t id=1) {
	return {{{RenderObjectCategory::Object,id,9},layer,distance,{1,2,3},{0,1,0},{2,3},0},true};
}
}
TEST_CASE("W10-001 closest visible hit blocks a more distant higher priority object")
{
	std::array hits{Candidate(PickLayer::Terrain,1),Candidate(PickLayer::Vehicle,3),Candidate(PickLayer::Gizmo,4)};
	const auto hit=SelectPick(hits,{Backend::PointerConsumer::World});REQUIRE(hit);CHECK(hit->layer==PickLayer::Terrain);CHECK(hit->distance==1);CHECK(hit->point.x==1);CHECK(hit->point.y==2);CHECK(hit->point.z==3);CHECK(hit->normal.x==0);CHECK(hit->normal.y==1);CHECK(hit->normal.z==0);CHECK(hit->tile==PickTile{2,3});CHECK(hit->key==RenderObjectKey{RenderObjectCategory::Object,1,9});
	for(auto route:{Backend::PointerRoute{Backend::PointerConsumer::Window,5},Backend::PointerRoute{Backend::PointerConsumer::Transient,6},Backend::PointerRoute{}})CHECK_FALSE(SelectPick(hits,route));
	hits[0].visible=false;REQUIRE(SelectPick(hits,{Backend::PointerConsumer::World}));CHECK(SelectPick(hits,{Backend::PointerConsumer::World})->layer==PickLayer::Vehicle);
}
TEST_CASE("W10-001 depth ties use all six layer priorities independent of candidate order")
{
	const std::array layers{PickLayer::Terrain,PickLayer::Infrastructure,PickLayer::Structure,PickLayer::Device,PickLayer::Vehicle,PickLayer::Gizmo};
	for(size_t count=1;count<=6;++count) {
		std::vector<unsigned> order(count);std::iota(order.begin(),order.end(),0);
		do {std::vector<PickCandidate> hits;for(unsigned i:order)hits.push_back(Candidate(layers[i],2,i));const auto hit=SelectPick(hits,{Backend::PointerConsumer::World});REQUIRE(hit);CHECK(hit->layer==layers[count-1]);}while(std::next_permutation(order.begin(),order.end()));
	}
	std::array hits{Candidate(PickLayer::Terrain,1,7),Candidate(PickLayer::Device,1+.75e-5,5),Candidate(PickLayer::Gizmo,1+1.5e-5,3)};
	std::sort(hits.begin(),hits.end(),[](const auto &a,const auto &b){return a.hit.key<b.hit.key;});
	do {const auto hit=SelectPick(hits,{Backend::PointerConsumer::World});REQUIRE(hit);CHECK(hit->key.authoritative_id==5);}while(std::next_permutation(hits.begin(),hits.end(),[](const auto &a,const auto &b){return a.hit.key<b.hit.key;}));
	std::array same{Candidate(PickLayer::Terrain,2,9),Candidate(PickLayer::Terrain,2,2)};same[1].hit.subobject=4;
	CHECK(SelectPick(same,{Backend::PointerConsumer::World})->key.authoritative_id==2);std::reverse(same.begin(),same.end());CHECK(SelectPick(same,{Backend::PointerConsumer::World})->key.authoritative_id==2);
}
TEST_CASE("W10-001 invalid invisible and over range hits cannot win selection")
{
	const auto valid=Candidate(PickLayer::Terrain,4096);const auto route=Backend::PointerRoute{Backend::PointerConsumer::World};
	const std::array single{valid};REQUIRE(SelectPick(single,route));CHECK(SelectPick(single,route)->distance==4096);CHECK_FALSE(SelectPick({},route));
	for(unsigned defect=0;defect<9;++defect) {
		auto invalid=Candidate(PickLayer::Gizmo,1);switch(defect) {
			case 0:invalid.hit.key.generation=0;break;case 1:invalid.hit.distance=-1;break;case 2:invalid.hit.distance=4096.01;break;
			case 3:invalid.hit.distance=NAN;break;case 4:invalid.hit.point.x=INFINITY;break;case 5:invalid.hit.normal={};break;
			case 6:invalid.hit.normal.y=2;break;case 7:invalid.visible=false;break;case 8:invalid.hit.layer=static_cast<PickLayer>(99);break;
		}const std::array pair{invalid,valid};const auto hit=SelectPick(pair,route);REQUIRE(hit);CHECK(hit->layer==PickLayer::Terrain);
	}
}
