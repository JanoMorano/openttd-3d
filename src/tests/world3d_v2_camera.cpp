/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/camera_controller.h"
using namespace World3D;
using namespace World3D::Frontend;
using namespace World3D::UI;
namespace {
const Backend::SurfaceExtent extent{800,600,1600,1200};
const CameraDomain domain{{{0,0,0},{64,16,64}},4.0f/3};
UiInputResult WorldEvent(UiInputEvent e) { UiInputResult r; r.consumed=false; r.world=std::move(e); return r; }
CameraController StartedCamera() { CameraController c; auto s=InitialCameraState(domain); REQUIRE(s); REQUIRE(c.Start(*s,domain,extent)); return c; }
}
TEST_CASE("W37-008 frontend camera applies original strategy bounds and surface", "[world3d]")
{
	CameraController c; CHECK_FALSE(c.Frame(1)); auto s=InitialCameraState(domain); REQUIRE(s);
	s->yaw=90; s->pitch=60; s->fov=50; REQUIRE(c.Start(*s,domain,extent));
	CHECK(c.State().yaw==90); CHECK(c.State().pitch==60); CHECK(c.State().fov==50); CHECK(c.State().near_plane==.05f);
	REQUIRE(c.Frame(2)); CHECK(c.Frame(2)->surface_generation==2); CHECK(c.Frame(2)->extent==extent); CHECK_FALSE(c.Frame(0));
	CHECK_FALSE(c.Resize({})); REQUIRE(c.Resize({1000,600,1000,600})); CHECK(c.Frame(3)->extent.logical_width==1000);
}
TEST_CASE("W37-008 UI first rotation pan zoom and forced release", "[world3d]")
{
	auto c=StartedCamera(); UiInputEvent down{UiEventKind::Down,{400,300},UiButton::Right};
	UiInputResult consumed; consumed.world=down; c.Input(consumed); CHECK_FALSE(c.Captured());
	c.Input(WorldEvent(down)); REQUIRE(c.Captured()); c.Input(WorldEvent({UiEventKind::Move,{440,280}}));
	CHECK(c.State().yaw==215); CHECK(c.State().pitch==60);
	UiInputResult lost; lost.cancel_world=true; c.Input(lost); CHECK_FALSE(c.Captured()); const auto yaw=c.State().yaw;
	c.Input(WorldEvent({UiEventKind::Move,{600,200}})); CHECK(c.State().yaw==yaw);
	c.Input(WorldEvent({UiEventKind::Down,{400,300},UiButton::Middle})); REQUIRE(c.Captured());
	const auto before=c.State().target; c.Input(WorldEvent({UiEventKind::Move,{460,320}}));
	CHECK(std::hypot(c.State().target.x-before.x,c.State().target.z-before.z)>0);
	c.Input(WorldEvent({UiEventKind::Up,{-50,-50},UiButton::Middle})); CHECK_FALSE(c.Captured());
	UiInputEvent wheel{UiEventKind::Scroll,{450,350}}; wheel.scroll_y=1; const auto distance=c.State().distance;
	c.Input(WorldEvent(wheel)); CHECK(c.State().distance<distance);
	c.Input(WorldEvent(down)); REQUIRE(c.Captured()); REQUIRE(c.Resize({900,600,1800,1200})); CHECK_FALSE(c.Captured());
	UiInputResult escape; escape.action=UiAction{UiActionKind::Cancel,0}; CHECK(c.Input(escape)==CameraIntent::ReturnMenu);
}
TEST_CASE("W37-008 keyboard cannot stick across focus or UI transitions", "[world3d]")
{
	auto c=StartedCamera(); UiInputEvent key{UiEventKind::KeyDown}; key.key=UiKey::Other; key.text="w"; key.shift=true;
	c.Input(WorldEvent(key)); const auto before=c.State().target; CHECK(c.Advance(.1,true,true)); CHECK(c.State().target.x!=before.x);
	CHECK_FALSE(c.Advance(.1,true,false)); const auto stopped=c.State().target; CHECK_FALSE(c.Advance(.1,true,true)); CHECK(c.State().target.x==stopped.x);
	c.Input(WorldEvent(key)); UiInputResult modal; modal.cancel_world=true; c.Input(modal); CHECK_FALSE(c.Advance(.1,true,true));
	c.Input(WorldEvent(key)); CHECK_FALSE(c.Advance(.1,false,true)); CHECK_FALSE(c.Advance(.1,true,true));
	for(int i=0;i<200;++i) { c.Input(WorldEvent(key)); c.Advance(1,true,true); }
	CHECK(c.State().target.x>=0); CHECK(c.State().target.x<=64); CHECK(c.State().target.z>=0); CHECK(c.State().target.z<=64);
}
TEST_CASE("W37-008 zoom preserves cursor ground anchor at four yaws and HiDPI", "[world3d]")
{
	for(float yaw : {0.0f,90.0f,180.0f,270.0f}) for(uint32_t scale : {1u,2u}) {
		auto s=InitialCameraState(domain); REQUIRE(s); s->yaw=yaw;
		CameraController c; const Backend::SurfaceExtent surface{800,600,800*scale,600*scale}; REQUIRE(c.Start(*s,domain,surface));
		const Backend::LogicalPoint p{440,340};
		const auto hit=[&] { const auto frame=c.Frame(1); REQUIRE(frame); const auto ray=ScreenPointToRay(frame->matrices,p,surface); REQUIRE(ray); const auto t=-ray->origin.y/ray->direction.y; return Vec3{ray->origin.x+t*ray->direction.x,0,ray->origin.z+t*ray->direction.z}; };
		const auto before=hit(); UiInputEvent wheel{UiEventKind::Scroll,p}; wheel.scroll_y=1; c.Input(WorldEvent(wheel)); const auto after=hit();
		CHECK(after.x==Approx(before.x).margin(.002)); CHECK(after.z==Approx(before.z).margin(.002));
		const auto distance=c.State().distance; wheel.scroll_y=std::numeric_limits<double>::infinity(); c.Input(WorldEvent(wheel)); CHECK(c.State().distance==distance);
		CHECK_FALSE(c.Start(*s,domain,{})); CHECK(c.Frame(1)->extent==surface);
	}
}
TEST_CASE("W37-008 fractional trackpad deltas accumulate without losing zoom", "[world3d]")
{
	auto c=StartedCamera(); const auto before=c.State().distance;
	UiInputEvent wheel{UiEventKind::Scroll,{400,300}}; wheel.scroll_y=.25;
	for(int i=0;i<4;++i) c.Input(WorldEvent(wheel));
	CHECK(c.State().distance==Approx(before*.9f));
	c.Input(WorldEvent(wheel)); c.Cancel();
	for(int i=0;i<3;++i) c.Input(WorldEvent(wheel));
	CHECK(c.State().distance==Approx(before*.9f));
}
