/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/inspection_input.h"
#include "../world3d/picking/pick_bounds.h"
#include "../world3d/world3d.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
TEST_CASE("W10-022 composed hover tooltip routing retains camera drag and invalidates focus GUI and Alt") {
	InspectionInput input;Backend::PointerCaptureController capture;InspectionInputFrame frame{{{10,10},1,1,{Backend::PointerConsumer::World}}};
	PickBound actor{{RenderObjectCategory::Industry,2,5},PickLayer::Structure,{{0,0,0},{1,1,1}},{0,0}};unsigned queries=0,labels=0;
	const auto query=[&](Backend::LogicalPoint)->std::optional<PickResult> {++queries;const auto hit=CastPickBound({{.5f,5,.5f},{0,-1,0}},actor);return frame.under?std::nullopt:hit?std::optional(hit->hit):std::nullopt;};
	const auto text=[&](RenderObjectKey key)->std::optional<std::string>{++labels;CHECK(key==actor.key);return "Original industry";};
	input.Update(0,frame,capture,query,text);REQUIRE(input.Hover());CHECK(queries==1);CHECK_FALSE(input.Tooltip());REQUIRE(input.Highlight());
	input.Update(249999999,frame,capture,query,text);CHECK_FALSE(input.Tooltip());CHECK(queries==1);CHECK(labels==0);
	input.Update(250000000,frame,capture,query,text);REQUIRE(input.Tooltip());CHECK(input.Tooltip()->text=="Original industry");CHECK(labels==1);
	input.ToggleHighlight();CHECK_FALSE(input.Highlight());REQUIRE(input.Hover());input.ToggleHighlight();CHECK(input.Highlight());
	REQUIRE(capture.Acquire(Backend::CaptureOwner::Camera));frame.dragging=true;frame.sample.camera_revision++;
	input.Update(270000000,frame,capture,query,text);CHECK(input.Hover());CHECK_FALSE(input.Tooltip());CHECK(queries==2);
	REQUIRE(capture.Release(Backend::CaptureOwner::Camera,Backend::CaptureRelease::Finished));frame.dragging=false;input.Update(300000000,frame,capture,query,text);CHECK(input.Hover());
	frame.under=true;input.Update(320000000,frame,capture,query,text);CHECK_FALSE(input.Hover());CHECK(queries==3);
	frame.under=false;input.Update(340000000,frame,capture,query,text);CHECK(input.Hover());CHECK(queries==4);
	frame.focused=false;input.Update(350000000,frame,capture,query,text);CHECK_FALSE(input.Hover());CHECK_FALSE(input.Tooltip());CHECK(queries==4);
	frame.focused=true;input.Update(370000000,frame,capture,query,text);CHECK(input.Hover());CHECK(queries==5);
	frame.sample.route.consumer=Backend::PointerConsumer::Window;input.Update(380000000,frame,capture,query,text);CHECK_FALSE(input.Hover());CHECK(queries==5);
	frame.sample.route.consumer=Backend::PointerConsumer::World;input.Update(400000000,frame,capture,query,text);CHECK(input.Hover());CHECK(queries==6);
	REQUIRE(capture.Acquire(Backend::CaptureOwner::Camera));capture.FocusLost();input.Update(420000000,frame,capture,query,text);CHECK_FALSE(input.Hover());CHECK(queries==6);
	input.Update(440000000,frame,capture,query,text);CHECK(input.Hover());CHECK(queries==7);
	frame.blocked=true;input.Update(450000000,frame,capture,query,text);CHECK_FALSE(input.Hover());CHECK_FALSE(input.Tooltip());CHECK(queries==7);
	frame.blocked=false;input.Update(470000000,frame,capture,query,text);REQUIRE(input.Hover());CHECK(queries==8);
	/* Focus can leave and return while no frame is drawn and no capture held. */
	frame.lifecycle_revision++;input.Update(480000000,frame,capture,query,text);CHECK_FALSE(input.Hover());CHECK_FALSE(input.Tooltip());CHECK(queries==8);
	input.Update(500000000,frame,capture,query,text);CHECK(input.Hover());CHECK_FALSE(input.Tooltip());CHECK(queries==9);
}
TEST_CASE("W10-022 screen projection includes partial visible bounds but rejects behind and offscreen") {
	const CameraDomain domain{{{0,0,0},{64,0,64}},1};auto state=InitialCameraState(domain);REQUIRE(state);state->target={32,0,32};state->distance=20;
	const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);const Backend::OverlayRect viewport{100,50,800,600};
	const auto point=SelectionScreenPoint(*camera,{{31.9f,0,31.9f},{32.1f,0,32.1f}},viewport);REQUIRE(point);CHECK(point->x==Approx(500).margin(1e-4));CHECK(point->y==Approx(350).margin(1e-4));
	CHECK_FALSE(SelectionScreenPoint(*camera,{{-10000,0,-10000},{-9999,1,-9999}},viewport));CHECK_FALSE(SelectionScreenPoint(*camera,{{31,0,31},{32,1,32}},{0,0,0,0}));
	const auto partial=SelectionScreenPoint(*camera,{{-1000,-1000,-1000},{1000,1000,1000}},viewport);REQUIRE(partial);CHECK(partial->x>=100);CHECK(partial->x<=900);CHECK(partial->y>=50);CHECK(partial->y<=650);
}
TEST_CASE("W10-022 core focus release changes lifecycle even without capture and observation has no authority") {
	CancelStrategyNavigation();uint64_t before=0;auto observed=GetStrategyCapture(before);CHECK_FALSE(observed.IsHeld());
	REQUIRE(observed.Acquire(Backend::CaptureOwner::Camera));uint64_t unchanged=0;CHECK_FALSE(GetStrategyCapture(unchanged).IsHeld());CHECK(unchanged==before);
	ReleaseInputCapture();uint64_t after=0;CHECK_FALSE(GetStrategyCapture(after).IsHeld());CHECK(after>before);CHECK(observed.Owner()==Backend::CaptureOwner::Camera);
}
