/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/hover_controller.h"
#include "../world3d/picking/static_pick_index.h"
#include "../world3d/math/screen_ray.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Picking;
namespace {
constexpr auto WorldRoute=Backend::PointerRoute{Backend::PointerConsumer::World};
PickBound Box(uint32_t id,float x) {return {{RenderObjectCategory::Object,id,9},PickLayer::Structure,{{x,0,0},{x+1,1,1}},{uint32_t(x),0}};}
struct Fixture {
	StaticPickIndex index{7};HoverController hover;Backend::PointerCaptureController capture;
	HoverSampleInput input{{50,50},1,1,WorldRoute};CameraState camera;unsigned queries=0;
	Fixture() {REQUIRE(index.Update(7,{0,0},1,std::array{Box(10,0),Box(20,1),Box(30,2)}));camera.target={.5f,0,.5f};camera.pitch=85;camera.distance=4;}
	bool Tick(uint64_t now) {return hover.Update(now,input,capture,[&](Backend::LogicalPoint point) {
		++queries;const auto matrices=BuildCameraMatrices(camera,{{{0,0,0},{4,1,1}},1});REQUIRE(matrices);
		const auto ray=ScreenPointToRay(*matrices,101,101,point.x,point.y);REQUIRE(ray);return index.Cast(*ray,WorldRoute);
	});}
	void Current(uint32_t id) {REQUIRE(hover.Current());CHECK(hover.Current()->key.authoritative_id==id);CHECK(hover.Current()->key.generation==9);}
};
}
TEST_CASE("W10-006 stationary hover queries only when pointer scene or camera changes")
{
	Fixture f;REQUIRE(f.Tick(0));f.Current(10);
	for(uint64_t frame=1;frame<=100;++frame)CHECK_FALSE(f.Tick(frame*16666667));CHECK(f.queries==1);
	f.input.pointer.x=51;REQUIRE(f.Tick(2000000000));CHECK(f.queries==2);f.Current(10);
	REQUIRE(f.index.Update(7,{0,0},2,std::array{Box(20,0),Box(30,2)}));++f.input.scene_revision;
	CHECK_FALSE(f.Tick(2016666666));f.Current(10);REQUIRE(f.Tick(2016666667));f.Current(20);CHECK(f.queries==3);
	f.camera.target.x=2.5f;++f.input.camera_revision;REQUIRE(f.Tick(2033333334));f.Current(30);CHECK(f.queries==4);
}
TEST_CASE("W10-006 camera dragging and normal release never hide pending hover")
{
	Fixture f;REQUIRE(f.Tick(0));f.Current(10);REQUIRE(f.capture.Acquire(Backend::CaptureOwner::Camera));
	CHECK_FALSE(f.Tick(1));f.Current(10);f.camera.target.x=1.5f;++f.input.camera_revision;
	CHECK_FALSE(f.Tick(16666666));f.Current(10);REQUIRE(f.Tick(16666667));f.Current(20);
	f.camera.target.x=2.5f;++f.input.camera_revision;CHECK_FALSE(f.Tick(17000000));f.Current(20);
	REQUIRE(f.capture.Release(Backend::CaptureOwner::Camera,Backend::CaptureRelease::Finished));CHECK_FALSE(f.Tick(18000000));f.Current(20);
	REQUIRE(f.Tick(33333334));f.Current(30);CHECK(f.queries==3);CHECK_FALSE(f.Tick(50000001));f.Current(30);
}
TEST_CASE("W10-006 coalesces fast camera changes without exceeding sixty queries per second")
{
	Fixture f;REQUIRE(f.Tick(0));uint64_t previous=0;
	for(uint64_t now=1000000;now<1000000000;now+=1000000) {++f.input.camera_revision;if(f.Tick(now)) {CHECK(now-previous>=16666667);previous=now;}f.Current(10);}
	CHECK(f.queries<=60);const auto before=f.queries;f.camera.target.x=1.5f;++f.input.camera_revision;
	REQUIRE(f.Tick(1003000000));CHECK(f.queries==before+1);f.Current(20);
	CHECK_FALSE(f.Tick(2000000000));CHECK(f.queries==before+1);
}
TEST_CASE("W10-006 GUI modal capture loss and explicit lifecycle clear do not query world")
{
	Fixture f;REQUIRE(f.Tick(0));Backend::WorldViewportEventRouter router;router.SetEligibleViewport({0,0,101,101});Backend::TransientOverlay transients;
	const std::array windows{Backend::PointerWindow{5,{40,40,20,20},1,true,true}};
	f.input.route=router.Route(50,50,windows,transients);CHECK_FALSE(f.Tick(1));CHECK_FALSE(f.hover.Current());CHECK(f.queries==1);
	f.input.route=router.Route(5,5,windows,transients);CHECK_FALSE(f.Tick(2));CHECK_FALSE(f.hover.Current());
	f.input.route=WorldRoute;CHECK_FALSE(f.Tick(16666666));REQUIRE(f.Tick(16666667));f.Current(10);
	REQUIRE(f.capture.Acquire(Backend::CaptureOwner::Gui));CHECK_FALSE(f.Tick(16666668));CHECK_FALSE(f.hover.Current());
	REQUIRE(f.capture.Release(Backend::CaptureOwner::Gui,Backend::CaptureRelease::Finished));REQUIRE(f.Tick(33333334));f.Current(10);
	REQUIRE(f.capture.Acquire(Backend::CaptureOwner::Camera));f.capture.FocusLost();CHECK_FALSE(f.Tick(50000001));CHECK_FALSE(f.hover.Current());CHECK(f.queries==3);
	f.input.route={Backend::PointerConsumer::None};CHECK_FALSE(f.Tick(60000000));CHECK_FALSE(f.hover.Current());
	f.input.route=WorldRoute;REQUIRE(f.Tick(66666668));f.Current(10);f.hover.Clear();CHECK_FALSE(f.hover.Current());CHECK_FALSE(f.Tick(66666669));REQUIRE(f.Tick(83333335));f.Current(10);
}
TEST_CASE("W10-006 miss invalid pointer and backwards clock cannot retain or oversample a hit")
{
	Fixture f;REQUIRE(f.Tick(100));f.camera.target.x=1.5f;++f.input.camera_revision;
	CHECK_FALSE(f.Tick(50));f.Current(10);REQUIRE(f.Tick(16666767));f.Current(20);
	f.input.pointer.x=NAN;CHECK_FALSE(f.Tick(16666768));CHECK_FALSE(f.hover.Current());CHECK(f.queries==2);
	f.input.pointer.x=50;REQUIRE(f.Tick(33333434));f.Current(20);
	REQUIRE(f.index.Update(7,{0,0},2,{}));++f.input.scene_revision;REQUIRE(f.Tick(50000101));CHECK_FALSE(f.hover.Current());CHECK(f.queries==4);
	CHECK_FALSE(f.Tick(66666768));CHECK(f.queries==4);
}
TEST_CASE("W10-006 forced release clears only new signals and all nonworld routes block hover")
{
	Fixture f;REQUIRE(f.capture.Acquire(Backend::CaptureOwner::Camera));f.capture.Escape();REQUIRE(f.Tick(0));f.Current(10);
	uint64_t now=0;
	for(const auto reason:std::array{Backend::CaptureRelease::Escape,Backend::CaptureRelease::FocusLost,Backend::CaptureRelease::ModeExit}) {
		REQUIRE(f.capture.Acquire(Backend::CaptureOwner::Camera));f.capture.ForceRelease(reason);const auto count=f.queries;
		CHECK_FALSE(f.Tick(now+1));CHECK_FALSE(f.hover.Current());CHECK(f.queries==count);
		now+=16666667;REQUIRE(f.Tick(now));f.Current(10);CHECK(f.queries==count+1);
	}
	for(const auto consumer:std::array{Backend::PointerConsumer::Window,Backend::PointerConsumer::Transient,Backend::PointerConsumer::None}) {
		f.input.route={consumer,5};const auto count=f.queries;CHECK_FALSE(f.Tick(now+1));CHECK_FALSE(f.hover.Current());CHECK(f.queries==count);
		f.input.route=WorldRoute;now+=16666667;REQUIRE(f.Tick(now));f.Current(10);
	}
}
TEST_CASE("W10-006 invalid external result clears the prior valid hit")
{
	Fixture f;REQUIRE(f.Tick(0));f.Current(10);auto invalid=*f.hover.Current();invalid.distance=NAN;++f.input.scene_revision;
	REQUIRE(f.hover.Update(16666667,f.input,f.capture,[&](Backend::LogicalPoint) {return std::optional(invalid);}));CHECK_FALSE(f.hover.Current());
}
