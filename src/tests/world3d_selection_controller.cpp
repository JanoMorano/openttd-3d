/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/selection_controller.h"
#include "../world3d/picking/dynamic_pick_index.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
namespace {
PickBound Target(RenderObjectCategory category=RenderObjectCategory::Object) {return {{category,0,0xfedcba9876543210ULL},PickLayer::Structure,{{0,0,0},{1,1,1}},{0,0}};}
PickResult Hit(const PickBound &target) {return {target.key,target.layer,2,{.5f,1,.5f},{0,1,0},target.tile,0};}
}
TEST_CASE("W10-008 selection replaces one owned full key and remains client local")
{
	SelectionController selection(9),other(9);
	for(unsigned category=1;category<=8;++category) {
		auto target=Target(RenderObjectCategory(category));const auto resolve=[&](RenderObjectKey key)->std::optional<PickBound> {CHECK(key==target.key);return target;};
		REQUIRE(selection.Select(9,Hit(target),resolve));REQUIRE(selection.Current());CHECK(selection.Current()->key==target.key);CHECK_FALSE(other.Current());
		target.bounds.min.x=20;CHECK(selection.Current()->bounds.min.x==0); // Owned,not an alias of resolver storage.
	}
	selection.Clear();CHECK_FALSE(selection.Current());
}
TEST_CASE("W10-008 deletion reuse and malformed resolution never redirect selection")
{
	auto target=Target();SelectionController selection(9);std::optional<PickBound> live=target;
	const auto resolve=[&](RenderObjectKey)->std::optional<PickBound> {return live;};
	for(unsigned defect=0;defect<7;++defect) {
		live=target;REQUIRE(selection.Select(9,Hit(target),resolve));
		switch(defect) {case 0:live.reset();break;case 1:++live->key.generation;break;case 2:++live->key.authoritative_id;break;case 3:live->key.category=RenderObjectCategory::Industry;break;case 4:live->bounds.max.y=NAN;break;case 5:live->bounds.min.x=2;break;case 6:live->key.generation=0;break;}
		CHECK_FALSE(selection.Refresh(9,resolve));CHECK_FALSE(selection.Current());live=target;CHECK_FALSE(selection.Refresh(9,resolve));CHECK_FALSE(selection.Current());
	}
	live=target;REQUIRE(selection.Select(9,Hit(target),resolve));CHECK_FALSE(selection.Select(9,{},resolve));CHECK_FALSE(selection.Current());
	for(unsigned defect=0;defect<3;++defect) {auto hit=Hit(target);if(defect==0)hit.key.generation=0;else if(defect==1)hit.distance=NAN;else hit.normal={};CHECK_FALSE(selection.Select(9,hit,resolve));CHECK_FALSE(selection.Current());}
	// A stale click must be rejected even if the authoritative ID has already been reused.
	live=target;++live->key.generation;CHECK_FALSE(selection.Select(9,Hit(target),resolve));CHECK_FALSE(selection.Current());
}
TEST_CASE("W10-008 map reset clears selection and old world callbacks cannot mutate it")
{
	auto target=Target();SelectionController selection(9);unsigned calls=0;
	const auto resolve=[&](RenderObjectKey)->std::optional<PickBound> {++calls;return target;};
	REQUIRE(selection.Select(9,Hit(target),resolve));CHECK(calls==1);
	CHECK_FALSE(selection.Select(8,{},resolve));CHECK_FALSE(selection.Refresh(8,resolve));REQUIRE(selection.Current());CHECK(calls==1);
	CHECK_FALSE(selection.Reset(0));REQUIRE(selection.Current());REQUIRE(selection.Reset(10));CHECK_FALSE(selection.Current());
	CHECK_FALSE(selection.Select(9,Hit(target),resolve));CHECK_FALSE(selection.Refresh(9,resolve));CHECK(calls==1);CHECK_FALSE(selection.Current());
	REQUIRE(selection.Select(10,Hit(target),resolve));REQUIRE(selection.Reset(10));CHECK_FALSE(selection.Current());
	CHECK_THROWS_AS(SelectionController(0),std::invalid_argument);
}
TEST_CASE("W10-008 selected moving vehicle follows presented bounds without repicking or ID reuse")
{
	DynamicPickIndex index(9);SelectionController selection(9);auto target=Target(RenderObjectCategory::Vehicle);target.layer=PickLayer::Vehicle;
	REQUIRE(index.Update(9,1,std::array{target}));const auto picked=index.Cast({{.5f,3,.5f},{0,-1,0}},{Backend::PointerConsumer::World});REQUIRE(picked);
	std::optional<PickBound> presented=target;const auto resolve=[&](RenderObjectKey)->std::optional<PickBound> {return presented;};REQUIRE(selection.Select(9,picked,resolve));
	for(unsigned frame=0;frame<=1000;++frame) {
		const float x=float(frame)/10;presented->bounds={{x,0,0},{x+1,1,1}};presented->tile={frame/10,0};REQUIRE(index.Update(9,frame+2,std::array{*presented}));REQUIRE(selection.Refresh(9,resolve));REQUIRE(selection.Current());
		CHECK(selection.Current()->key==target.key);CHECK(selection.Current()->bounds.min.x==Approx(double(frame)/10).margin(1e-5));CHECK(selection.Current()->bounds.max.x==Approx(double(frame)/10+1).margin(1e-5));CHECK(selection.Current()->tile==PickTile{frame/10,0});
	}
	presented.reset();REQUIRE(index.Update(9,1003,{}));CHECK_FALSE(selection.Refresh(9,resolve));CHECK_FALSE(selection.Current());
	presented=target;++presented->key.generation;REQUIRE(index.Update(9,1004,std::array{*presented}));CHECK_FALSE(selection.Refresh(9,resolve));CHECK_FALSE(selection.Current());
	const auto reused=index.Cast({{.5f,3,.5f},{0,-1,0}},{Backend::PointerConsumer::World});REQUIRE(reused);REQUIRE(selection.Select(9,reused,resolve));CHECK(selection.Current()->key.generation==0xfedcba9876543211ULL);
}
