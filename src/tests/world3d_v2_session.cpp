/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file world3d_v2_session.cpp Literal transitions through the public session seam. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/session.h"
#include "../world3d/backend/null_backend.h"
#include <deque>
#include <type_traits>

using namespace World3D;
using namespace World3D::Backend;
using namespace World3D::Frontend;

namespace {
class TestSimulation final : public SimulationPort {
public:
	GenerationProgress progress;
	std::deque<GeneratedWorld> completed;
	std::vector<GenerationTicket> requests, cancellations;
	GenerationRequest requested;
	Status request_result = Status::Ok(), cancel_result = Status::Ok();
	Status RequestLandscape(GenerationTicket ticket, const GenerationRequest &request) override
	{
		this->requests.push_back(ticket); this->requested = request;
		return this->request_result;
	}
	Status CancelGeneration(GenerationTicket ticket) override { this->cancellations.push_back(ticket); return this->cancel_result; }
	GenerationProgress ReadProgress() const override { return this->progress; }
	std::optional<GeneratedWorld> TakeCompletedWorld() override
	{
		if (this->completed.empty()) return {};
		auto value = std::move(this->completed.front()); this->completed.pop_front(); return value;
	}
	void Complete(GenerationTicket ticket, uint64_t epoch, bool finished = true)
	{
		this->progress = {ticket, 12, 100, 1, 1, finished, false, {}};
		auto root = std::make_shared<Snapshot::WorldSnapshot>();
		root->world_epoch = epoch; root->width = root->height = 64;
		root->chunks = std::make_shared<const Snapshot::ChunkDomainsMap>();
		this->completed.push_back({ticket, 202512, std::move(root)});
	}
};
const GenerationRequest EXACT{SeedMode::Exact, 202512, 6, 6, 0, false};
void Invalid(const Status &status)
{
	REQUIRE_FALSE(status); CHECK(status.GetError().Category() == ErrorCategory::Internal);
}

TEST_CASE("W40-004 session retains ticket while accepting monotonic complete live roots")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({640,480,640,480}));
	TestSimulation native; FrontendSession session(native,backend);
	REQUIRE(session.Start()); REQUIRE(session.BeginLandscape(EXACT)); native.Complete(1,7);
	auto initial=std::make_shared<Snapshot::WorldSnapshot>(*native.completed.front().snapshot);
	initial->revision=1; initial->presentation=std::make_shared<const Snapshot::PresentationState>();
	auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>();
	for (uint32_t y=0; y<4; ++y) for (uint32_t x=0; x<4; ++x) chunks->try_emplace(Snapshot::ChunkAddress{x,y});
	initial->chunks=chunks; native.completed.front().snapshot=initial; REQUIRE(session.Pump());
	auto next=std::make_shared<Snapshot::WorldSnapshot>(*initial); next->revision=2;
	REQUIRE(session.ObserveWorldSnapshot(next)); CHECK(session.World()->snapshot==next);
	CHECK(session.World()->ticket==1); CHECK(session.World()->resolved_seed==202512);
	REQUIRE(session.ObserveWorldSnapshot(next));
	CHECK_FALSE(session.ObserveWorldSnapshot(initial));
	for (unsigned invalid=0; invalid<5; ++invalid) {
		auto bad=std::make_shared<Snapshot::WorldSnapshot>(*next);
		if (invalid==0) ++bad->world_epoch;
		if (invalid==1) bad->width=128;
		if (invalid==2) bad->chunks=std::make_shared<const Snapshot::ChunkDomainsMap>();
		if (invalid==3) bad->presentation.reset();
		// invalid4 keeps equal revision but replaces the root pointer.
		CHECK_FALSE(session.ObserveWorldSnapshot(bad)); CHECK(session.World()->snapshot==next);
	}
	REQUIRE(session.ReturnToMenu()); CHECK_FALSE(session.ObserveWorldSnapshot(next)); CHECK_FALSE(session.World());
	session.Stop(); CHECK_FALSE(session.ObserveWorldSnapshot(next));
}
}

TEST_CASE("W35-002 boot menu generation world menu stop is one value-owned route")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({640, 480, 640, 480}));
	TestSimulation native; FrontendSession session(native, backend);
	CHECK(session.CurrentPhase() == Phase::Boot);
	REQUIRE(session.Start()); CHECK(session.CurrentPhase() == Phase::Menu);
	REQUIRE(session.BeginLandscape(EXACT)); CHECK(session.CurrentPhase() == Phase::Generating);
	REQUIRE(native.requests == std::vector<GenerationTicket>{1});
	CHECK(native.requested.seed == 202512); CHECK(native.requested.map_log2_x == 6);
	native.progress = {1, 2, 14, 3, 9, false, false, {}};
	REQUIRE(session.Pump()); CHECK(session.Progress().percent == 14); CHECK_FALSE(session.World());
	native.Complete(1, 7); REQUIRE(session.Pump());
	CHECK(session.CurrentPhase() == Phase::World); REQUIRE(session.World());
	CHECK(session.World()->snapshot->world_epoch == 7); CHECK(session.World()->resolved_seed == 202512);
	native.Complete(1, 7); REQUIRE(session.Pump()); CHECK(native.completed.empty());
	CHECK(session.World()->snapshot->world_epoch == 7);
	REQUIRE(session.ReturnToMenu()); CHECK(session.CurrentPhase() == Phase::Menu); CHECK_FALSE(session.World());
	session.Stop(); session.Stop(); CHECK(session.CurrentPhase() == Phase::Stopping);
	CHECK(backend.State() == LifecycleState::Ready); // Borrowed, not destroyed by session.
}

TEST_CASE("W35-002 six invalid transitions cannot activate or resurrect a world")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({640, 480, 640, 480}));
	TestSimulation native; FrontendSession session(native, backend);
	Invalid(session.BeginLandscape(EXACT));
	REQUIRE(session.Start()); Invalid(session.CancelGeneration());
	REQUIRE(session.BeginLandscape(EXACT)); Invalid(session.BeginLandscape(EXACT));
	native.Complete(1, 1, false); CHECK_FALSE(session.Pump()); CHECK(session.CurrentPhase() == Phase::Generating);
	native.Complete(99, 2); CHECK_FALSE(session.Pump()); CHECK(session.CurrentPhase() == Phase::Generating);
	session.Stop(); native.Complete(1, 3); CHECK_FALSE(session.Pump()); CHECK(session.CurrentPhase() == Phase::Stopping);
	CHECK_FALSE(session.World()); Invalid(session.Start());
}

TEST_CASE("W35-002 cancellation retires old tickets and epochs across restart")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({640, 480, 640, 480}));
	TestSimulation native; FrontendSession session(native, backend); REQUIRE(session.Start());
	REQUIRE(session.BeginLandscape(EXACT)); native.Complete(1, 5); REQUIRE(session.Pump());
	REQUIRE(session.ReturnToMenu()); REQUIRE(session.BeginLandscape(EXACT));
	REQUIRE(session.CancelGeneration()); CHECK(session.CurrentPhase() == Phase::Menu);
	REQUIRE(native.cancellations == std::vector<GenerationTicket>{2});
	native.Complete(2, 6); REQUIRE(session.Pump()); CHECK_FALSE(session.World());
	REQUIRE(session.BeginLandscape(EXACT)); CHECK(native.requests.back() == 3);
	native.Complete(2, 6); CHECK_FALSE(session.Pump()); CHECK(session.CurrentPhase() == Phase::Generating);
	native.Complete(3, 5); CHECK_FALSE(session.Pump()); CHECK(session.CurrentPhase() == Phase::Generating);
	native.Complete(3, 7); REQUIRE(session.Pump()); CHECK(session.CurrentPhase() == Phase::World);
	CHECK(session.World()->snapshot->world_epoch == 7);
}

TEST_CASE("W35-002 native error abort and stop preserve original result and cancel once")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({640, 480, 640, 480}));
	TestSimulation native; FrontendSession session(native, backend); REQUIRE(session.Start());
	REQUIRE(session.BeginLandscape(EXACT));
	native.progress = {1, 0, 0, 0, 1, false, false, Error(ErrorCategory::MissingResource, "native resource failure")};
	CHECK_FALSE(session.Pump()); CHECK(session.CurrentPhase() == Phase::Error);
	REQUIRE(session.LastError()); CHECK(session.LastError()->Category() == ErrorCategory::MissingResource);
	REQUIRE(session.ReturnToMenu()); REQUIRE(session.BeginLandscape(EXACT));
	native.progress = {2, 0, 0, 0, 1, false, true, {}};
	REQUIRE(session.Pump()); CHECK(session.CurrentPhase() == Phase::Menu);
	REQUIRE(session.BeginLandscape(EXACT));
	native.cancel_result = Failure(ErrorCategory::Internal, "native cancellation failure");
	session.Stop(); session.Stop(); CHECK(session.CurrentPhase() == Phase::Stopping);
	REQUIRE(native.cancellations == std::vector<GenerationTicket>{3}); REQUIRE(session.LastError());
	CHECK(session.LastError()->Message() == "native cancellation failure");
}

TEST_CASE("W35-002 rejected request never changes its seed or queues invalid input")
{
	NullRenderBackend backend; TestSimulation native; FrontendSession session(native, backend);
	Invalid(session.Start()); CHECK(session.CurrentPhase() == Phase::Boot);
	REQUIRE(backend.Initialize({640, 480, 640, 480})); REQUIRE(session.Start());
	for (const auto invalid : {GenerationRequest{SeedMode::Exact, UINT32_MAX, 6, 6, 0},
		GenerationRequest{SeedMode::Exact, 1, 5, 6, 0}, GenerationRequest{SeedMode::Exact, 1, 6, 6, 4}}) {
		const auto status = session.BeginLandscape(invalid); REQUIRE_FALSE(status);
		CHECK(status.GetError().Category() == ErrorCategory::InvalidData); CHECK(session.CurrentPhase() == Phase::Menu);
	}
	CHECK(native.requests.empty());
	native.request_result = Failure(ErrorCategory::Unavailable, "native owner unavailable");
	CHECK_FALSE(session.BeginLandscape(EXACT)); CHECK(session.CurrentPhase() == Phase::Error);
	CHECK(native.requested.seed == 202512); REQUIRE(session.LastError());
	CHECK(session.LastError()->Category() == ErrorCategory::Unavailable);
}

TEST_CASE("W35-002 session ownership cannot be cloned into duplicate ticket producers")
{
	CHECK_FALSE(std::is_copy_constructible_v<FrontendSession>);
	CHECK_FALSE(std::is_copy_assignable_v<FrontendSession>);
	CHECK_FALSE(std::is_move_constructible_v<FrontendSession>);
}
