/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/hover_highlight.h"
#include "../world3d/picking/hover_controller.h"
#include "../world3d/picking/static_pick_index.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
namespace {
PickResult Hit(PickLayer layer=PickLayer::Structure) {return {{RenderObjectCategory::Object,7,0xfedcba9876543210ULL},layer,2,{.5f,1,.5f},{0,1,0},{0,0},0};}
}
TEST_CASE("W10-007 each category tints only the full source key and leaves source material immutable")
{
	const std::array expected{std::array{.3575f,.61f,.4775f},std::array{.2175f,.54f,.74f},std::array{.48f,.5225f,.46f},std::array{.48f,.4f,.4425f},std::array{.235f,.61f,.74f},std::array{.4275f,.4175f,.74f}};
	Scene::MaterialDescriptor source;source.base_colour={.2f,.4f,.6f,.375f};source.alpha_cutoff=.7f;source.roughness=.3f;source.metalness=.8f;source.double_sided=true;source.cast_shadows=false;source.receive_shadows=false;source.texture=Backend::TextureHandle::FromValue(9);
	for(unsigned category=0;category<6;++category)for(const auto mode:std::array{Scene::MaterialMode::Opaque,Scene::MaterialMode::Cutout,Scene::MaterialMode::Transparent,Scene::MaterialMode::Emissive}) {
		source.mode=mode;const auto hit=Hit(PickLayer(category));const auto item=BuildHoverHighlight(hit);REQUIRE(item);CHECK(item->target==hit.key);CHECK(item->layer==Scene::RenderLayer::Selection);
		const auto material=ApplyHoverTint(*item,hit.key,source);REQUIRE(material);
		for(unsigned c=0;c<3;++c)CHECK(material->base_colour[c]==Approx(expected[category][c]).margin(1e-6));
		CHECK(material->base_colour[3]==.375f);CHECK(material->mode==mode);CHECK(material->alpha_cutoff==.7f);CHECK(material->roughness==.3f);CHECK(material->metalness==.8f);CHECK(material->texture==source.texture);CHECK(material->double_sided);CHECK_FALSE(material->cast_shadows);CHECK_FALSE(material->receive_shadows);
		CHECK(source.base_colour==std::array{.2f,.4f,.6f,.375f});auto reused=hit.key;++reused.generation;CHECK_FALSE(ApplyHoverTint(*item,reused,source));auto other=hit.key;++other.authoritative_id;CHECK_FALSE(ApplyHoverTint(*item,other,source));
	}
}
TEST_CASE("W10-007 disabled missing malformed and inaccessible targets have explicit outcomes")
{
	const auto hit=Hit();CHECK_FALSE(BuildHoverHighlight(hit,false));CHECK_FALSE(BuildHoverHighlight({}));auto bad=hit;bad.key.generation=0;CHECK_FALSE(BuildHoverHighlight(bad));bad=hit;bad.distance=NAN;CHECK_FALSE(BuildHoverHighlight(bad));
	const auto red=BuildHoverHighlight(hit,true,false);REQUIRE(red);Scene::MaterialDescriptor source;source.base_colour={.2f,.4f,.6f,.375f};const auto material=ApplyHoverTint(*red,hit.key,source);REQUIRE(material);
	CHECK(material->base_colour[0]==Approx(.48));CHECK(material->base_colour[1]==Approx(.295));CHECK(material->base_colour[2]==Approx(.425));CHECK(material->base_colour[3]==.375f);
	auto invalid=*red;invalid.tint[0]=NAN;CHECK_FALSE(ApplyHoverTint(invalid,hit.key,source));invalid=*red;invalid.layer=Scene::RenderLayer::Terrain;CHECK_FALSE(ApplyHoverTint(invalid,hit.key,source));source.roughness=NAN;CHECK_FALSE(ApplyHoverTint(*red,hit.key,source));
}
TEST_CASE("W10-007 hover tint remains available during camera capture and normal release")
{
	StaticPickIndex index(7);const auto hit=Hit();REQUIRE(index.Update(7,{0,0},1,std::array{PickBound{hit.key,hit.layer,{{0,0,0},{1,1,1}},{0,0}}}));
	HoverController hover;Backend::PointerCaptureController capture;HoverSampleInput input{{.5,.5},1,1,{Backend::PointerConsumer::World}};
	const auto query=[&](Backend::LogicalPoint p) {return index.Cast({{float(p.x),3,float(p.y)},{0,-1,0}},input.route);};
	REQUIRE(hover.Update(0,input,capture,query));REQUIRE(capture.Acquire(Backend::CaptureOwner::Camera));++input.camera_revision;CHECK_FALSE(hover.Update(1,input,capture,query));
	REQUIRE(BuildHoverHighlight(hover.Current()));CHECK(BuildHoverHighlight(hover.Current())->target==hit.key);CHECK_FALSE(BuildHoverHighlight(hover.Current(),false));REQUIRE(hover.Current());
	REQUIRE(capture.Release(Backend::CaptureOwner::Camera,Backend::CaptureRelease::Finished));CHECK_FALSE(hover.Update(2,input,capture,query));REQUIRE(BuildHoverHighlight(hover.Current()));
}
