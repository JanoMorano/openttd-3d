/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifdef WORLD3D_WORK_QUEUE_STANDALONE
#define CATCH_CONFIG_MAIN
#else
#include "../stdafx.h"
#endif
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/scene/work_queue.h"
#include "../world3d/scene/scene_registry.h"
#include "../world3d/backend/null_backend.h"
#include <future>
#include <chrono>
#ifndef WORLD3D_WORK_QUEUE_STANDALONE
#include "../safeguards.h"
#endif
using namespace World3D;
using namespace World3D::Scene;
using namespace std::chrono_literals;
namespace {
template <typename T> std::optional<WorkResult<T>> Await(World3DWorkQueue<T> &queue)
{
	const auto deadline=std::chrono::steady_clock::now()+2s;
	do { auto result=queue.TryPop(); if (result) return result; std::this_thread::sleep_for(1ms); } while (std::chrono::steady_clock::now()<deadline);
	return {};
}
}
TEST_CASE("W08-013 bounded revision cancellation feeds only current CPU result to registry")
{
	World3DWorkQueue<uint32_t> queue(1); REQUIRE(queue.SetRevision(1));
	auto started=std::make_shared<std::promise<void>>(); auto entered=started->get_future();
	REQUIRE(queue.Submit(1,[started](const WorkCancellation &cancel) { started->set_value(); while (!cancel.Cancelled()) std::this_thread::sleep_for(1ms); return 99u; }));
	REQUIRE(entered.wait_for(1s)==std::future_status::ready);
	for (int i=0;i<255;++i) REQUIRE(queue.Submit(1,[](const WorkCancellation &) { return 99u; }));
	CHECK_FALSE(queue.Submit(1,[](const WorkCancellation &) { return 99u; }));
	const auto full=queue.Statistics(); CHECK(full.pending+full.active+full.ready==256);
	REQUIRE(queue.SetRevision(2)); CHECK_FALSE(queue.Submit(1,[](const WorkCancellation &) { return 99u; }));
	const auto owner=std::this_thread::get_id(); REQUIRE(queue.Submit(2,[owner](const WorkCancellation &) { return std::this_thread::get_id()!=owner ? 2u : 0u; }));
	const auto result=Await(queue); REQUIRE(result); REQUIRE(result->value); CHECK(result->revision==2); CHECK(*result->value==2);
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); SceneRegistry registry(backend);
	MeshDescriptor triangle; triangle.positions={{0,0,0},{1,0,0},{0,1,0}}; triangle.normals.resize(3); triangle.uv0.resize(3); triangle.colours.resize(3); triangle.company_mask.resize(3); triangle.indices={0,1,2};
	const auto mesh=backend.Meshes()->Create(triangle,false); const auto material=backend.Materials()->Create({}); REQUIRE(mesh); REQUIRE(material);
	Backend::ObjectDescriptor object{mesh.Value(),material.Value(),{RenderObjectCategory::Object,*result->value,1},{}};
	Snapshot::WorldSnapshot root; root.revision=result->revision; REQUIRE(registry.Apply(root,{&object,1},{}));
	CHECK(registry.Find({RenderObjectCategory::Object,2,1}).has_value()); CHECK_FALSE(registry.Find({RenderObjectCategory::Object,99,1}));
	REQUIRE(queue.SetRevision(3)); REQUIRE(queue.Submit(3,[](const WorkCancellation &) { return 3u; }));
	const auto deadline=std::chrono::steady_clock::now()+2s;
	while (queue.Statistics().ready==0 && std::chrono::steady_clock::now()<deadline) std::this_thread::sleep_for(1ms);
	REQUIRE(queue.Statistics().ready==1); REQUIRE(queue.SetRevision(4)); CHECK_FALSE(queue.TryPop());
	CHECK_FALSE(registry.Find({RenderObjectCategory::Object,3,1}));
	queue.Shutdown(); CHECK_FALSE(queue.TryPop()); REQUIRE(registry.Clear()); REQUIRE(backend.Shutdown());
}
TEST_CASE("W08-013 worker bounds exception delivery and cooperative shutdown are finite")
{
	CHECK_THROWS_AS(World3DWorkQueue<unsigned>(0),std::invalid_argument); CHECK_THROWS_AS(World3DWorkQueue<unsigned>(9),std::invalid_argument);
	World3DWorkQueue<unsigned> queue(8); CHECK(queue.Workers()==8); REQUIRE(queue.SetRevision(1));
	REQUIRE(queue.Submit(1,[](const WorkCancellation &) -> unsigned { throw std::runtime_error("CPU preparation failed"); }));
	const auto error=Await(queue); REQUIRE(error); REQUIRE(error->error); CHECK_FALSE(error->value); CHECK_THROWS_AS(std::rethrow_exception(error->error),std::runtime_error);
	auto started=std::make_shared<std::promise<void>>(); auto entered=started->get_future();
	REQUIRE(queue.Submit(1,[started](const WorkCancellation &cancel) { started->set_value(); while (!cancel.Cancelled()) std::this_thread::sleep_for(1ms); return 0u; }));
	REQUIRE(entered.wait_for(1s)==std::future_status::ready);
	for (int i=0;i<200;++i) queue.Submit(1,[](const WorkCancellation &cancel) { while (!cancel.Cancelled()) std::this_thread::sleep_for(1ms); return 0u; });
	const auto begin=std::chrono::steady_clock::now(); queue.Shutdown();
	const auto elapsed=std::chrono::duration<double>(std::chrono::steady_clock::now()-begin).count(); INFO("shutdown seconds="<<elapsed); CHECK(elapsed<2);
	const auto stats=queue.Statistics(); CHECK(stats.pending==0); CHECK(stats.active==0); CHECK(stats.ready==0); CHECK_FALSE(queue.Submit(1,[](const WorkCancellation &) { return 0u; }));
	World3DWorkQueue<unsigned> automatic; CHECK(automatic.Workers()>=1); CHECK(automatic.Workers()<=8); automatic.Shutdown();
}
