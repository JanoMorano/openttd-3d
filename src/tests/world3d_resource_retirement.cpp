/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifdef WORLD3D_RETIREMENT_STANDALONE
#define CATCH_CONFIG_MAIN
#else
#include "../stdafx.h"
#endif
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/scene/resource_retirement.h"
#include "../world3d/backend/handles.h"
#include "../world3d/backend/null_backend.h"
#include <thread>
#ifndef WORLD3D_RETIREMENT_STANDALONE
#include "../safeguards.h"
#endif
using namespace World3D;
using namespace World3D::Backend;
using namespace World3D::Scene;
namespace {
struct TestFence final : IFrameFence {
	FrameProgress frames{1000,0};
	Result<FrameProgress> Progress() override { return frames; }
	Status WaitIdle() override { frames.completed=frames.submitted; return Status::Ok(); }
};
}
TEST_CASE("W08-015 retirement destroys only completed generations with exact bounded ownership")
{
	TestFence fence; ResourceTable<ResourceKind::Mesh,int> resources;
	std::vector<MeshHandle> handles; bool stale=false; ResourceRetirement retirement(fence);
	for (uint64_t frame=1;frame<=256;++frame) {
		const auto handle=resources.Create(int(frame)); handles.push_back(handle);
		REQUIRE(retirement.Retire(frame,[&,handle] { if (!resources.Destroy(handle)) stale=true; return Status::Ok(); }));
	}
	CHECK(retirement.Pending()==256); CHECK_FALSE(retirement.Retire(257,[] { return Status::Ok(); }));
	const auto initial=retirement.Collect(); REQUIRE(initial); CHECK(initial.Value()==0); CHECK(resources.LiveCount()==256);
	fence.frames.completed=1001; CHECK_FALSE(retirement.Collect()); CHECK(resources.LiveCount()==256);
	fence.frames.completed=128; const auto half=retirement.Collect(); REQUIRE(half); CHECK(half.Value()==128); CHECK(retirement.Pending()==128);
	for (size_t i=0;i<256;++i) CHECK(resources.IsLive(handles[i])==(i>=128));
	fence.frames.completed=127; CHECK_FALSE(retirement.Collect()); CHECK(resources.LiveCount()==128); fence.frames.completed=128;
	CHECK_FALSE(retirement.Retire(1001,[] { return Status::Ok(); }));
	bool wrong=true; std::thread worker([&] { wrong=bool(retirement.Collect()); }); worker.join(); CHECK_FALSE(wrong);
	const auto final=retirement.DrainIdle(); REQUIRE(final); CHECK(final.Value()==128); CHECK(retirement.Pending()==0); CHECK(resources.LiveCount()==0); CHECK_FALSE(stale);
}
TEST_CASE("W08-015 Null facade exposes synchronous fenced frame generations")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); IRenderBackend &facade=backend;
	auto *fence=facade.Fence(); REQUIRE(fence);
	const auto zero=fence->Progress(); REQUIRE(zero); CHECK(zero.Value().submitted==0); CHECK(zero.Value().completed==0);
	REQUIRE(backend.BeginFrame()); REQUIRE(backend.EndFrame()); const auto one=fence->Progress(); REQUIRE(one);
	CHECK(one.Value().submitted==1); CHECK(one.Value().completed==1); REQUIRE(fence->WaitIdle());
	REQUIRE(backend.Shutdown()); CHECK_FALSE(fence->Progress());
}
