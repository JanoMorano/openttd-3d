/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/selection_navigation.h"
#include "../world3d/picking/selection_controller.h"
#include <random>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
TEST_CASE("W10-015 traversal visits every visible full key once in stable screen order") {
	const RenderObjectKey a{RenderObjectCategory::House,4,101},b{RenderObjectCategory::Industry,7,102},c{RenderObjectCategory::Vehicle,3,104},d{RenderObjectCategory::Vehicle,3,105};
	std::vector<SelectionNavigationItem> items{{d,{50,50}},{c,{50,50}},{b,{10,50}},{a,{20,10}},{a,{100,100}},
		{{RenderObjectCategory::Tile,65,77},{0,0},false},{{RenderObjectCategory::Town,1,100},{0,0},true,false},
		{{RenderObjectCategory::Effect,9,100},{0,0}},{{RenderObjectCategory::Object,3,103},{NAN,1}},{{RenderObjectCategory::Object,4,103},{1,INFINITY}},{{},{1,1}}};
	const std::array order{a,b,c,d};std::mt19937 random(20261018);
	for(unsigned permutation=0;permutation<100;++permutation) {
		std::shuffle(items.begin(),items.end(),random);std::optional<RenderObjectKey> current;
		for(const auto key:order) {current=SelectionNavigationTarget(items,current,SelectionAction::Next);REQUIRE(current);CHECK(*current==key);}
		CHECK(SelectionNavigationTarget(items,current,SelectionAction::Next)==a);current.reset();
		for(auto at=order.rbegin();at!=order.rend();++at) {current=SelectionNavigationTarget(items,current,SelectionAction::Previous);REQUIRE(current);CHECK(*current==*at);}
		CHECK(SelectionNavigationTarget(items,current,SelectionAction::Previous)==d);
	}
	CHECK(SelectionNavigationTarget(items,RenderObjectKey{RenderObjectCategory::Tile,99,77},SelectionAction::Next)==a);
	CHECK(SelectionNavigationTarget(items,RenderObjectKey{RenderObjectCategory::Tile,99,77},SelectionAction::Previous)==d);
	CHECK_FALSE(SelectionNavigationTarget({},a,SelectionAction::Next));CHECK_FALSE(SelectionNavigationTarget({},a,SelectionAction::Previous));CHECK_FALSE(SelectionNavigationTarget(items,a,SelectionAction(255)));
}
TEST_CASE("W10-015 activation and focus retain current intent without guessing deletion from culling") {
	const RenderObjectKey current{RenderObjectCategory::Vehicle,3,UINT64_MAX};
	for(const auto action:{SelectionAction::Activate,SelectionAction::Focus}) {
		CHECK(SelectionNavigationTarget({},current,action)==current);CHECK_FALSE(SelectionNavigationTarget({},std::nullopt,action));CHECK_FALSE(SelectionNavigationTarget({},RenderObjectKey{},action));CHECK_FALSE(SelectionNavigationTarget({},RenderObjectKey{RenderObjectCategory::Effect,3,5},action));
	}
}
TEST_CASE("W10-015 key-only selection shares the existing authoritative resolver and primary state") {
	SelectionController selection(77);PickBound bound{{RenderObjectCategory::Vehicle,3,104},PickLayer::Vehicle,{{1,1,1},{2,2,2}},{1,1}};
	const auto resolve=[&](RenderObjectKey key)->std::optional<PickBound>{return key==bound.key?std::optional(bound):std::nullopt;};
	REQUIRE(selection.SelectKey(77,bound.key,resolve));REQUIRE(selection.Current());CHECK(selection.Current()->key==bound.key);
	CHECK_FALSE(selection.SelectKey(78,bound.key,resolve));REQUIRE(selection.Current());
	const auto old=bound.key;++bound.key.generation;CHECK_FALSE(selection.SelectKey(77,old,resolve));CHECK_FALSE(selection.Current());
	REQUIRE(selection.SelectKey(77,bound.key,resolve));CHECK_FALSE(selection.SelectKey(77,{},resolve));CHECK_FALSE(selection.Current());
}
