/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_thread_guard.cpp Tests for render-thread affinity (W04-009). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/ogre_backend.h"
#include "../world3d/backend/thread_guard.h"

#include <memory>
#include <string>
#include <thread>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::DescribeThread;
using World3D::Backend::EngineStage;
using World3D::Backend::ENGINE_STAGES;
using World3D::Backend::ErrorCategory;
using World3D::Backend::IEngineSession;
using World3D::Backend::LifecycleCall;
using World3D::Backend::LifecycleState;
using World3D::Backend::OgreRenderBackend;
using World3D::Backend::RendererConfig;
using World3D::Backend::RenderThreadGuard;
using World3D::Backend::Status;
using World3D::Backend::SurfaceExtent;

namespace {

constexpr SurfaceExtent WINDOW{800, 600, 800, 600};

/** Counts what actually reached the engine, so "before any backend call" is observable. */
struct SessionCalls {
	int creates = 0;
	int destroys = 0;
	int frames = 0;
	int resizes = 0;
	int presenting_changes = 0;
	uint32_t live = 0;
};

class CountingSession final : public IEngineSession {
public:
	explicit CountingSession(SessionCalls &calls) : calls(calls) {}

	Status Create(EngineStage, const RendererConfig &, const SurfaceExtent &) override
	{
		++this->calls.creates;
		++this->calls.live;
		return Status::Ok();
	}
	void Destroy(EngineStage) noexcept override
	{
		++this->calls.destroys;
		--this->calls.live;
	}
	Status Resize(const SurfaceExtent &) override { ++this->calls.resizes; return Status::Ok(); }
	Status RenderFrame() override { ++this->calls.frames; return Status::Ok(); }
	Status SetPresenting(bool) override { ++this->calls.presenting_changes; return Status::Ok(); }
	uint32_t LiveObjectCount() const override { return this->calls.live; }

private:
	SessionCalls &calls;
};

/** Runs @p work on another thread and waits for it. */
template <typename Work>
void OnAnotherThread(Work work)
{
	std::thread worker(std::move(work));
	worker.join();
}

}

TEST_CASE("W04-009 an unclaimed guard admits any thread, a claimed one admits its own")
{
	RenderThreadGuard guard;
	CHECK_FALSE(guard.IsClaimed());
	CHECK(guard.IsOwningThread());
	CHECK(guard.Admit(LifecycleCall::Initialize).IsOk());

	guard.Claim();
	CHECK(guard.IsClaimed());
	CHECK(guard.Owner() == std::this_thread::get_id());
	CHECK(guard.IsOwningThread());
	CHECK(guard.Admit(LifecycleCall::BeginFrame).IsOk());
	CHECK(guard.RejectionCount() == 0);

	bool other_was_rejected = false;
	std::string message;
	OnAnotherThread([&] {
		CHECK_FALSE(guard.IsOwningThread());
		const Status rejected = guard.Admit(LifecycleCall::BeginFrame);
		other_was_rejected = !rejected.IsOk();
		if (!rejected.IsOk()) message = rejected.GetError().Message();
	});
	CHECK(other_was_rejected);
	CHECK(guard.RejectionCount() == 1);

	/* The record names both sides: the caller and the owner. */
	CHECK(message.find(DescribeThread(std::this_thread::get_id())) != std::string::npos);
	CHECK(message.find("BeginFrame") != std::string::npos);
	CHECK(message.find("belongs to thread") != std::string::npos);

	/* Releasing lets another thread claim it. */
	guard.Release();
	CHECK_FALSE(guard.IsClaimed());
	CHECK(guard.RejectionCount() == 0);
	std::thread::id new_owner;
	OnAnotherThread([&] {
		guard.Claim();
		new_owner = std::this_thread::get_id();
	});
	CHECK(guard.Owner() == new_owner);
	CHECK_FALSE(guard.IsOwningThread());
}

TEST_CASE("W04-009 the owning thread's whole lifecycle is admitted without a rejection")
{
	SessionCalls calls;
	OgreRenderBackend backend(std::make_unique<CountingSession>(calls), RendererConfig{});

	REQUIRE(backend.Initialize(WINDOW));
	REQUIRE(backend.BeginFrame());
	REQUIRE(backend.Submit());
	REQUIRE(backend.CompositeGui());
	REQUIRE(backend.EndFrame());
	REQUIRE(backend.Resize(WINDOW));
	REQUIRE(backend.Suspend());
	REQUIRE(backend.Resume());
	REQUIRE(backend.Shutdown());

	CHECK(backend.ThreadGuard().RejectionCount() == 0);
	CHECK(calls.creates == static_cast<int>(ENGINE_STAGES.size()));
	CHECK(calls.destroys == static_cast<int>(ENGINE_STAGES.size()));
	CHECK(calls.frames == 1);
}

TEST_CASE("W04-009 a call from another thread is rejected before the engine is touched")
{
	SessionCalls calls;
	OgreRenderBackend backend(std::make_unique<CountingSession>(calls), RendererConfig{});
	REQUIRE(backend.Initialize(WINDOW));
	const SessionCalls after_initialize = calls;

	std::vector<std::string> messages;
	OnAnotherThread([&] {
		/* Every lifecycle call, from a thread that does not own the backend. */
		const Status begin = backend.BeginFrame();
		const Status submit = backend.Submit();
		const Status composite = backend.CompositeGui();
		const Status end = backend.EndFrame();
		const Status resize = backend.Resize(WINDOW);
		const Status suspend = backend.Suspend();
		const Status resume = backend.Resume();
		const Status shutdown = backend.Shutdown();
		for (const Status *status : {&begin, &submit, &composite, &end, &resize, &suspend, &resume, &shutdown}) {
			REQUIRE_FALSE(status->IsOk());
			CHECK(status->GetError().Category() == ErrorCategory::Internal);
			messages.push_back(status->GetError().Message());
		}
	});

	CHECK(messages.size() == 8);
	CHECK(backend.ThreadGuard().RejectionCount() == 8);
	/* Nothing reached the engine: no frame, no resize, no teardown. */
	CHECK(calls.frames == after_initialize.frames);
	CHECK(calls.resizes == after_initialize.resizes);
	CHECK(calls.presenting_changes == after_initialize.presenting_changes);
	CHECK(calls.destroys == after_initialize.destroys);
	CHECK(calls.live == after_initialize.live);
	/* And the state machine did not move either. */
	CHECK(backend.State() == LifecycleState::Ready);

	/* Each rejection names the call, the caller and the owner. */
	const std::string owner = DescribeThread(std::this_thread::get_id());
	for (const std::string &message : messages) {
		CHECK(message.find(owner) != std::string::npos);
		CHECK(message.find("belongs to thread") != std::string::npos);
	}
	CHECK(messages[0].find("BeginFrame") != std::string::npos);
	CHECK(messages[7].find("Shutdown") != std::string::npos);

	/* The owning thread is unaffected and can finish normally. */
	REQUIRE(backend.BeginFrame());
	REQUIRE(backend.EndFrame());
	REQUIRE(backend.Shutdown());
	CHECK(calls.destroys == static_cast<int>(ENGINE_STAGES.size()));
}

TEST_CASE("W04-009 the driving thread owns the backend, not the constructing one")
{
	SessionCalls calls;
	{
		OgreRenderBackend backend(std::make_unique<CountingSession>(calls), RendererConfig{});
		/* Constructed here, initialised elsewhere: the other thread owns it. */
		CHECK_FALSE(backend.ThreadGuard().IsClaimed());

		std::thread::id driver;
		OnAnotherThread([&] {
			REQUIRE(backend.Initialize(WINDOW));
			driver = std::this_thread::get_id();
			REQUIRE(backend.BeginFrame());
			REQUIRE(backend.EndFrame());
			/* A third thread is rejected while this one owns the backend. */
			OnAnotherThread([&] {
				const Status rejected = backend.BeginFrame();
				REQUIRE_FALSE(rejected.IsOk());
				CHECK(rejected.GetError().Category() == ErrorCategory::Internal);
			});
		});
		CHECK(backend.ThreadGuard().Owner() == driver);
		CHECK(calls.frames == 1);

		/* The constructing thread is now the wrong one, even though the owner
		 * has finished: affinity outlives the thread that claimed it. */
		const Status wrong = backend.BeginFrame();
		REQUIRE_FALSE(wrong.IsOk());
		CHECK(wrong.GetError().Category() == ErrorCategory::Internal);
		CHECK(calls.frames == 1);
		CHECK(calls.live == ENGINE_STAGES.size());
		/* No Shutdown: a backend whose owner is gone can only be destroyed. */
	}
	/* The destructor releases everything regardless of affinity, because a
	 * teardown that a dead thread could block would leak the device. */
	CHECK(calls.destroys == static_cast<int>(ENGINE_STAGES.size()));
	CHECK(calls.live == 0);
}

TEST_CASE("W04-009 a shutdown on the owning thread releases the affinity")
{
	SessionCalls calls;
	OgreRenderBackend backend(std::make_unique<CountingSession>(calls), RendererConfig{});
	OnAnotherThread([&] {
		REQUIRE(backend.Initialize(WINDOW));
		REQUIRE(backend.Shutdown());
	});
	CHECK_FALSE(backend.ThreadGuard().IsClaimed());
	CHECK(calls.live == 0);
	/* The shell is terminal, so the rejection is now about order, not thread. */
	const Status after = backend.BeginFrame();
	REQUIRE_FALSE(after.IsOk());
	CHECK(after.GetError().Message().find("shut-down") != std::string::npos);
}
