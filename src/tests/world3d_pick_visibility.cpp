/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/pick_visibility.h"
#include "../transparency.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
TEST_CASE("W10-013 all native transparency group bits preserve exact invisible semantics and default picks") {
	const std::array native{TransparencyOption::Signs,TransparencyOption::Trees,TransparencyOption::Houses,TransparencyOption::Industries,TransparencyOption::Buildings,TransparencyOption::Bridges,TransparencyOption::Structures,TransparencyOption::Catenary,TransparencyOption::Text};
	const std::array groups{PickTransparency::Signs,PickTransparency::Trees,PickTransparency::Houses,PickTransparency::Industries,PickTransparency::Buildings,PickTransparency::Bridges,PickTransparency::Structures,PickTransparency::Catenary,PickTransparency::Text};
	const PickBound object{{RenderObjectCategory::House,65,77},PickLayer::Structure,{{1,1,1},{2,2,2}},{1,1}};
	for(size_t i=0;i<groups.size();++i) {
		CHECK(uint8_t(groups[i])==uint8_t(native[i]));const uint32_t bit=1u<<i;Snapshot::PresentationState state;
		CHECK(AdmitVisiblePick(object,groups[i],state));CHECK(AdmitVisiblePick(object,groups[i],state,true));
		state.invisibility=bit;CHECK(AdmitVisiblePick(object,groups[i],state));CHECK(AdmitVisiblePick(object,groups[i],state,true));
		state.transparency=bit;CHECK_FALSE(AdmitVisiblePick(object,groups[i],state));CHECK_FALSE(AdmitVisiblePick(object,groups[i],state,true));
		state.invisibility=0;CHECK(AdmitVisiblePick(object,groups[i],state));CHECK_FALSE(AdmitVisiblePick(object,groups[i],state,true));
		state.invisibility=~bit;CHECK(AdmitVisiblePick(object,groups[i],state));
	}
	Snapshot::PresentationState all;all.transparency=all.invisibility=UINT32_MAX;
	CHECK(AdmitVisiblePick(object,PickTransparency::None,all));CHECK(AdmitVisiblePick(object,PickTransparency::None,all,true));
	CHECK_FALSE(AdmitVisiblePick(object,PickTransparency(9),all));CHECK_FALSE(AdmitVisiblePick(object,PickTransparency(254),all));
	auto hidden=object;hidden.visible=false;CHECK_FALSE(AdmitVisiblePick(hidden,PickTransparency::None,all));hidden=object;hidden.interactive=false;CHECK_FALSE(AdmitVisiblePick(hidden,PickTransparency::None,all));
	hidden=object;hidden.bounds.min.x=NAN;CHECK_FALSE(AdmitVisiblePick(hidden,PickTransparency::None,all));hidden=object;hidden.key.generation=0;CHECK_FALSE(AdmitVisiblePick(hidden,PickTransparency::None,all));
}
TEST_CASE("W10-013 layered transparent picks use full identities and never see through opaque terrain") {
	const PickBound house{{RenderObjectCategory::House,65,77},PickLayer::Structure,{{1,4,1},{2,6,2}},{1,1}},industry{{RenderObjectCategory::Industry,5,103},PickLayer::Structure,{{1,1,1},{2,3,2}},{1,1}},terrain{{RenderObjectCategory::Tile,65,77},PickLayer::Terrain,{{1,-1,1},{2,0,2}},{1,1}};
	const Ray3 ray{{1.5f,10,1.5f},{0,-1,0}};const Backend::PointerRoute route{Backend::PointerConsumer::World};
	Snapshot::PresentationState state;state.transparency=1u<<uint8_t(PickTransparency::Houses);
	const auto pick=[&](bool under) {std::vector<PickCandidate> hits;for(const auto &[object,group]:std::array{std::pair{house,PickTransparency::Houses},std::pair{industry,PickTransparency::Industries},std::pair{terrain,PickTransparency::None}})if(AdmitVisiblePick(object,group,state,under))if(const auto hit=CastPickBound(ray,object))hits.push_back(*hit);return SelectPick(hits,route);};
	REQUIRE(pick(false));CHECK(pick(false)->key==house.key);REQUIRE(pick(true));CHECK(pick(true)->key==industry.key);
	state.transparency|=1u<<uint8_t(PickTransparency::Industries);REQUIRE(pick(true));CHECK(pick(true)->key==terrain.key);
	state.invisibility=1u<<uint8_t(PickTransparency::Houses);REQUIRE(pick(false));CHECK(pick(false)->key==industry.key);
	state.transparency=0;REQUIRE(pick(true));CHECK(pick(true)->key==house.key);
	/* A nearer opaque terrain face still wins even with Alt pressed. */
	const PickBound front{terrain.key,PickLayer::Terrain,{{1,7,1},{2,8,2}},{1,1}};
	const std::array hits{*CastPickBound(ray,front),*CastPickBound(ray,industry)};REQUIRE(SelectPick(hits,route));CHECK(SelectPick(hits,route)->key==terrain.key);
}
