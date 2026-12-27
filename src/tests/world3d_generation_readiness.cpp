/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/generation_readiness.h"
#include <atomic>
#include <thread>

using namespace World3D;
using Frontend::GenerationReadiness;
namespace {
std::shared_ptr<const Snapshot::WorldSnapshot> ReadyRoot(uint64_t epoch = 7, uint64_t revision = 1)
{
	auto root = std::make_shared<Snapshot::WorldSnapshot>();
	root->world_epoch = epoch; root->revision = revision;
	return root;
}
CameraMatrices ReadyCamera()
{
	const auto camera = BuildCameraMatrices({}, {{{0, 0, 0}, {64, 16, 64}}, 1});
	REQUIRE(camera);
	return *camera;
}
}

TEST_CASE("W44-010 generation readiness requires matching presented frame and consumes once")
{
	GenerationReadiness gate;
	const auto root = ReadyRoot(); const auto camera = ReadyCamera();
	CHECK(gate.PendingWorld(7) == 0);
	CHECK(gate.Begin(0) == 0);
	const auto ticket = gate.Begin(7); REQUIRE(ticket != 0);
	CHECK(gate.PendingWorld(7) == ticket); CHECK(gate.PendingWorld(8) == 0);
	CHECK(gate.Consume(7, root) == 0);
	const auto frame = gate.Arm(ticket, root, 11, camera); REQUIRE(frame != 0);
	CHECK(gate.Consume(7, root) == 0);
	CHECK_FALSE(gate.Presented(ticket, frame + 1));
	REQUIRE(gate.Presented(ticket, frame));
	CHECK(gate.Arm(ticket, root, 11, camera) == frame); // A quiet draw must preserve an already matching receipt.
	CHECK(gate.Consume(7, {}) == 0);
	CHECK(gate.Consume(8, root) == 0);
	CHECK(gate.Consume(7, ReadyRoot()) == 0); // Equal contents are not the presented immutable publication.
	CHECK(gate.Consume(7, ReadyRoot(7, 2)) == 0);
	CHECK(gate.Consume(7, root) == ticket);
	CHECK(gate.PendingWorld(7) == 0); CHECK(gate.Consume(7, root) == 0);
	CHECK_FALSE(gate.Presented(ticket, frame));
}

TEST_CASE("W44-010 changed root resize and camera invalidate generation presentation")
{
	GenerationReadiness gate;
	const auto root = ReadyRoot(); const auto camera = ReadyCamera();
	const auto ticket = gate.Begin(7);
	const auto first = gate.Arm(ticket, root, 11, camera); REQUIRE(first != 0);
	REQUIRE(gate.Presented(ticket, first));
	auto next_root = root; auto next_camera = camera; uint64_t generation = 11;
	SECTION("new immutable publication") { next_root = ReadyRoot(); }
	SECTION("new snapshot revision") { next_root = ReadyRoot(7, 2); }
	SECTION("surface resize") { generation = 12; }
	SECTION("camera position") { ++next_camera.position.x; }
	SECTION("camera view") { ++next_camera.view.values[12]; }
	SECTION("camera projection") { ++next_camera.projection.values[0]; }
	SECTION("camera product") { ++next_camera.view_projection.values[0]; }
	const auto second = gate.Arm(ticket, next_root, generation, next_camera);
	REQUIRE(second != 0); CHECK(second != first);
	CHECK_FALSE(gate.Presented(ticket, first)); CHECK(gate.Consume(7, next_root) == 0);
	REQUIRE(gate.Presented(ticket, second)); CHECK(gate.Consume(7, next_root) == ticket);
}

TEST_CASE("W44-010 invalid current arm cannot retain an earlier ready receipt")
{
	GenerationReadiness gate;
	const auto root = ReadyRoot(); auto camera = ReadyCamera();
	const auto ticket = gate.Begin(7); const auto frame = gate.Arm(ticket, root, 11, camera);
	REQUIRE(gate.Presented(ticket, frame));
	auto next = root; uint64_t generation = 11;
	SECTION("missing root") { next.reset(); }
	SECTION("wrong world") { next = ReadyRoot(8); }
	SECTION("zero revision") { next = ReadyRoot(7, 0); }
	SECTION("zero surface generation") { generation = 0; }
	SECTION("nonfinite camera") { camera.view.values[0] = NAN; }
	CHECK(gate.Arm(ticket, next, generation, camera) == 0);
	CHECK_FALSE(gate.Presented(ticket, frame)); CHECK(gate.Consume(7, root) == 0);
	CHECK(gate.PendingWorld(7) == ticket);
}

TEST_CASE("W44-010 cancel failure and newer worlds cannot reuse an old readiness receipt")
{
	GenerationReadiness gate;
	const auto root = ReadyRoot(); const auto camera = ReadyCamera();
	const auto old_ticket = gate.Begin(7); const auto old_frame = gate.Arm(old_ticket, root, 11, camera);
	REQUIRE(gate.Presented(old_ticket, old_frame));
	REQUIRE(gate.InvalidatePresentation(old_ticket));
	CHECK_FALSE(gate.Presented(old_ticket, old_frame)); CHECK(gate.Consume(7, root) == 0);
	const auto rearmed = gate.Arm(old_ticket, root, 11, camera); REQUIRE(rearmed != 0); CHECK(rearmed != old_frame);
	REQUIRE(gate.Presented(old_ticket, rearmed)); REQUIRE(gate.Cancel(old_ticket));
	CHECK(gate.PendingWorld(7) == 0); CHECK(gate.Consume(7, root) == 0);
	const auto current_root = ReadyRoot(8); const auto ticket = gate.Begin(8); CHECK(ticket > old_ticket);
	const auto frame = gate.Arm(ticket, current_root, 12, camera); REQUIRE(frame != 0);
	CHECK_FALSE(gate.Cancel(old_ticket)); CHECK_FALSE(gate.InvalidatePresentation(old_ticket));
	CHECK(gate.Arm(old_ticket, root, 11, camera) == 0);
	CHECK_FALSE(gate.Presented(old_ticket, rearmed));
	REQUIRE(gate.Presented(ticket, frame)); CHECK(gate.Consume(8, current_root) == ticket);
}

TEST_CASE("W44-010 delayed render thread cannot release a replacement generation")
{
	GenerationReadiness gate;
	const auto camera = ReadyCamera(); const auto old_root = ReadyRoot();
	const auto old_ticket = gate.Begin(7); const auto old_frame = gate.Arm(old_ticket, old_root, 11, camera);
	std::atomic<bool> release{false}; bool old_accepted = true;
	std::thread renderer([&] {
		while (!release.load()) std::this_thread::yield();
		old_accepted = gate.Presented(old_ticket, old_frame);
	});
	const auto root = ReadyRoot(8); const auto ticket = gate.Begin(8);
	const auto frame = gate.Arm(ticket, root, 12, camera);
	release.store(true);
	const bool current_accepted = gate.Presented(ticket, frame);
	renderer.join();
	CHECK_FALSE(old_accepted); REQUIRE(current_accepted);
	CHECK(gate.Consume(8, root) == ticket); CHECK(gate.Consume(8, root) == 0);
}
