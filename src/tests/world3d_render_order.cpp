/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/scene/render_order.h"
#include <random>
#include <limits>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Scene;
TEST_CASE("W08-010 stable state and transparent depth order ignores insertion order")
{
	std::vector<RenderSortItem> items;
	const auto add=[&](uint32_t id,RenderLayer layer,uint64_t mesh,MaterialMode mode,float depth) {
		InstanceBatchKey state; state.mesh=Backend::MeshHandle::FromValue(0x100000000ULL|mesh); state.material=Backend::MaterialHandle::FromValue(0x100000001ULL); state.layer=layer;
		items.push_back({{RenderObjectCategory::Object,id,1},state,mode,depth});
	};
	add(10,RenderLayer::Terrain,2,MaterialMode::Opaque,5); add(20,RenderLayer::Terrain,1,MaterialMode::Opaque,5);
	add(30,RenderLayer::Infrastructure,1,MaterialMode::Opaque,5); add(40,RenderLayer::OpaqueObjects,1,MaterialMode::Emissive,5);
	add(50,RenderLayer::CutoutVegetation,1,MaterialMode::Cutout,5); add(60,RenderLayer::Transparent,1,MaterialMode::Transparent,3);
	add(70,RenderLayer::Effects,1,MaterialMode::Transparent,8); add(80,RenderLayer::Selection,1,MaterialMode::Transparent,100);
	const std::vector<uint32_t> expected{20,10,30,40,50,70,60,80}; std::minstd_rand random(4711);
	for (int i=0;i<64;++i) {
		std::shuffle(items.begin(),items.end(),random); const auto order=BuildRenderOrder(items); REQUIRE(order); std::vector<uint32_t> ids;
		for (auto key:*order) ids.push_back(key.authoritative_id); CHECK(ids==expected);
	}
	RenderSortItem a=items[0]; a.state.layer=RenderLayer::Transparent; a.mode=MaterialMode::Transparent; a.depth=5; a.key.authoritative_id=1;
	RenderSortItem b=a; b.key.authoritative_id=2; const std::array ties{b,a}; const auto order=BuildRenderOrder(ties); REQUIRE(order); CHECK((*order)[0].authoritative_id==1);
}
TEST_CASE("W08-010 layer passes and malformed ordering inputs are explicit")
{
	using Backend::FramePass;
	const std::array expected{FramePass::WorldOpaque,FramePass::WorldOpaque,FramePass::WorldOpaque,FramePass::WorldCutout,FramePass::TransparentEffects,FramePass::TransparentEffects,FramePass::Selection};
	for (size_t i=0;i<expected.size();++i) CHECK(PassFor(static_cast<RenderLayer>(i),MaterialMode::Opaque)==expected[i]);
	CHECK(PassFor(RenderLayer::Terrain,MaterialMode::Transparent)==FramePass::TransparentEffects);
	CHECK(PassFor(RenderLayer::OpaqueObjects,MaterialMode::Cutout)==FramePass::WorldCutout);
	RenderSortItem a; a.key={RenderObjectCategory::Object,0,1}; a.state.mesh=Backend::MeshHandle::FromValue(0x100000001ULL); a.state.material=Backend::MaterialHandle::FromValue(0x100000001ULL);
	REQUIRE(BuildRenderOrder({&a,1})); const std::array duplicates{a,a}; CHECK_FALSE(BuildRenderOrder(duplicates));
	a.depth=std::numeric_limits<float>::quiet_NaN(); CHECK_FALSE(BuildRenderOrder({&a,1})); a.depth=0;
	a.state.layer=static_cast<RenderLayer>(255); CHECK_FALSE(BuildRenderOrder({&a,1})); a.state.layer=RenderLayer::Terrain;
	a.mode=static_cast<MaterialMode>(255); CHECK_FALSE(BuildRenderOrder({&a,1})); a.mode=MaterialMode::Opaque;
	a.key.generation=0; CHECK_FALSE(BuildRenderOrder({&a,1})); a.key.generation=1;
	a.state.material={}; CHECK_FALSE(BuildRenderOrder({&a,1}));
	REQUIRE(BuildRenderOrder({})); CHECK(BuildRenderOrder({})->empty());
}
