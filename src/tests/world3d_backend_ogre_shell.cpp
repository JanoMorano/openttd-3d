/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_ogre_shell.cpp Tests for the engine-backed lifecycle shell (W04-008). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/ogre_backend.h"

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::EngineStage;
using World3D::Backend::EngineStageName;
using World3D::Backend::ENGINE_STAGES;
using World3D::Backend::ErrorCategory;
using World3D::Backend::IEngineSession;
using World3D::Backend::LifecycleState;
using World3D::Backend::OgreRenderBackend;
using World3D::Backend::RendererConfig;
using World3D::Backend::Status;
using World3D::Backend::SurfaceExtent;

namespace {

constexpr SurfaceExtent WINDOW_2X{800, 600, 1600, 1200};
constexpr SurfaceExtent WINDOW_1X{1024, 768, 1024, 768};

/** What every session in these tests shares, so a test can observe it. */
struct SessionLog {
	std::vector<std::string> events; ///< Create/Destroy/frame calls, in order.
	uint32_t live = 0; ///< Engine objects currently alive.
	uint32_t peak = 0; ///< Highest live count ever reached.
	uint32_t frames = 0;
	bool destroyed = false; ///< Whether the session object itself is gone.
};

/**
 * A session that owns counted stand-ins for engine objects. It can be told to
 * fail at one creation stage, or to lose its device on a later call, which is
 * what the shell's unwinding paths have to survive.
 */
class ScriptedSession final : public IEngineSession {
public:
	explicit ScriptedSession(SessionLog &log) : log(log) {}
	~ScriptedSession() override { this->log.destroyed = true; }

	std::optional<EngineStage> fail_at_stage; ///< Creation fails here.
	ErrorCategory failure_category = ErrorCategory::Unavailable;
	bool lose_device_on_frame = false;
	bool lose_device_on_resize = false;
	bool fail_suspend = false;

	Status Create(EngineStage stage, const RendererConfig &, const SurfaceExtent &extent) override
	{
		this->log.events.push_back(fmt::format("create {}", EngineStageName(stage)));
		if (this->fail_at_stage.has_value() && *this->fail_at_stage == stage) {
			return World3D::Backend::Failure(this->failure_category, fmt::format("the {} could not be created", EngineStageName(stage)));
		}
		this->extent = extent;
		++this->log.live;
		this->log.peak = std::max(this->log.peak, this->log.live);
		return Status::Ok();
	}

	void Destroy(EngineStage stage) noexcept override
	{
		this->log.events.push_back(fmt::format("destroy {}", EngineStageName(stage)));
		--this->log.live;
	}

	Status Resize(const SurfaceExtent &extent) override
	{
		this->log.events.emplace_back("resize");
		if (this->lose_device_on_resize) return World3D::Backend::Failure(ErrorCategory::DeviceLost, "the device was lost while resizing");
		this->extent = extent;
		return Status::Ok();
	}

	Status RenderFrame() override
	{
		this->log.events.emplace_back("frame");
		if (this->lose_device_on_frame) return World3D::Backend::Failure(ErrorCategory::DeviceLost, "the drawable was lost");
		++this->log.frames;
		return Status::Ok();
	}

	Status SetPresenting(bool presenting) override
	{
		this->log.events.push_back(presenting ? "resume" : "suspend");
		if (!presenting && this->fail_suspend) return World3D::Backend::Failure(ErrorCategory::Internal, "suspending failed");
		return Status::Ok();
	}

	uint32_t LiveObjectCount() const override { return this->log.live; }

private:
	SessionLog &log;
	SurfaceExtent extent{};
};

std::unique_ptr<OgreRenderBackend> MakeBackend(SessionLog &log, RendererConfig config = {})
{
	return std::make_unique<OgreRenderBackend>(std::make_unique<ScriptedSession>(log), std::move(config));
}

/** The stage names in creation order, and their reverse. */
std::vector<std::string> CreationEvents()
{
	std::vector<std::string> events;
	for (EngineStage stage : ENGINE_STAGES) events.push_back(fmt::format("create {}", EngineStageName(stage)));
	return events;
}

std::vector<std::string> TeardownEvents(size_t created)
{
	std::vector<std::string> events;
	for (size_t index = created; index > 0; --index) events.push_back(fmt::format("destroy {}", EngineStageName(ENGINE_STAGES[index - 1])));
	return events;
}

}

TEST_CASE("W04-008 one hundred initialize-frame-shutdown cycles keep object counts stable")
{
	SessionLog log;
	auto backend = MakeBackend(log);
	uint32_t after_initialize = 0;

	for (int cycle = 0; cycle < 100; ++cycle) {
		INFO("cycle " << cycle);
		REQUIRE(backend->Initialize(WINDOW_2X));
		if (cycle == 0) {
			after_initialize = backend->LiveObjectCount();
			CHECK(after_initialize == ENGINE_STAGES.size());
		}
		/* Identical count after every initialise: nothing accumulates. */
		CHECK(backend->LiveObjectCount() == after_initialize);

		REQUIRE(backend->BeginFrame());
		REQUIRE(backend->EndFrame());
		CHECK(backend->LiveObjectCount() == after_initialize);

		REQUIRE(backend->Shutdown());
		CHECK(backend->State() == LifecycleState::ShutDown);
		/* Identical count after every cycle: zero. */
		CHECK(backend->LiveObjectCount() == 0);

		/* A shut-down shell is terminal, so the next cycle needs a new one. */
		backend = MakeBackend(log);
	}

	CHECK(log.live == 0);
	CHECK(log.peak == ENGINE_STAGES.size());
	CHECK(log.frames == 100);
	CHECK(log.events.size() == 100 * (ENGINE_STAGES.size() * 2 + 1));
}

TEST_CASE("W04-008 teardown runs in reverse creation order")
{
	SessionLog log;
	auto backend = MakeBackend(log);
	REQUIRE(backend->Initialize(WINDOW_1X));
	REQUIRE(backend->Shutdown());

	std::vector<std::string> expected = CreationEvents();
	const std::vector<std::string> teardown = TeardownEvents(ENGINE_STAGES.size());
	expected.insert(expected.end(), teardown.begin(), teardown.end());
	CHECK(log.events == expected);
	CHECK(log.live == 0);
}

TEST_CASE("W04-008 a failure during initialize releases everything already created")
{
	for (size_t index = 0; index < ENGINE_STAGES.size(); ++index) {
		const EngineStage failing = ENGINE_STAGES[index];
		INFO("failing at " << EngineStageName(failing));

		SessionLog log;
		auto session = std::make_unique<ScriptedSession>(log);
		session->fail_at_stage = failing;
		session->failure_category = ErrorCategory::MissingResource;
		OgreRenderBackend backend(std::move(session), RendererConfig{});

		const Status initialized = backend.Initialize(WINDOW_2X);
		REQUIRE_FALSE(initialized.IsOk());
		/* The shell keeps the session's category and wraps it with its own
		 * context, so the cause chain names the stage that failed. */
		CHECK(initialized.GetError().Category() == ErrorCategory::MissingResource);
		CHECK(initialized.GetError().Message().find(EngineStageName(failing)) != std::string::npos);
		REQUIRE(initialized.GetError().Cause() != nullptr);
		CHECK(initialized.GetError().Cause()->Category() == ErrorCategory::MissingResource);

		/* Everything created before the failure is gone, in reverse order. */
		CHECK(log.live == 0);
		CHECK(backend.LiveObjectCount() == 0);
		std::vector<std::string> expected;
		for (size_t created = 0; created <= index; ++created) expected.push_back(fmt::format("create {}", EngineStageName(ENGINE_STAGES[created])));
		const std::vector<std::string> teardown = TeardownEvents(index);
		expected.insert(expected.end(), teardown.begin(), teardown.end());
		CHECK(log.events == expected);

		/* The shell is untouched by the failure and can try again. */
		CHECK(backend.State() == LifecycleState::Uninitialised);
	}
}

TEST_CASE("W04-008 the destructor releases a running session in reverse order")
{
	SessionLog log;
	{
		auto backend = MakeBackend(log);
		REQUIRE(backend->Initialize(WINDOW_2X));
		REQUIRE(backend->BeginFrame());
		REQUIRE(backend->Submit());
		REQUIRE(backend->EndFrame());
		CHECK(log.live == ENGINE_STAGES.size());
		/* No Shutdown: the destructor has to do it. */
	}
	CHECK(log.live == 0);
	CHECK(log.destroyed);

	std::vector<std::string> expected = CreationEvents();
	expected.emplace_back("frame");
	const std::vector<std::string> teardown = TeardownEvents(ENGINE_STAGES.size());
	expected.insert(expected.end(), teardown.begin(), teardown.end());
	CHECK(log.events == expected);
}

TEST_CASE("W04-008 a lost device tears the session down and ends the backend")
{
	SessionLog log;
	auto session = std::make_unique<ScriptedSession>(log);
	session->lose_device_on_frame = true;
	OgreRenderBackend backend(std::move(session), RendererConfig{});

	REQUIRE(backend.Initialize(WINDOW_2X));
	REQUIRE(backend.BeginFrame());
	const Status lost = backend.EndFrame();
	REQUIRE_FALSE(lost.IsOk());
	CHECK(lost.GetError().Category() == ErrorCategory::DeviceLost);
	/* Everything is released and the shell is terminal: a lost device is not
	 * recovered through the same instance. */
	CHECK(log.live == 0);
	CHECK(backend.State() == LifecycleState::ShutDown);
	CHECK_FALSE(backend.BeginFrame().IsOk());
	CHECK_FALSE(backend.Shutdown().IsOk());
	CHECK(backend.FrameCount() == 0);
}

TEST_CASE("W04-008 a lost device while resizing is handled the same way")
{
	SessionLog log;
	auto session = std::make_unique<ScriptedSession>(log);
	session->lose_device_on_resize = true;
	OgreRenderBackend backend(std::move(session), RendererConfig{});

	REQUIRE(backend.Initialize(WINDOW_1X));
	const Status lost = backend.Resize(WINDOW_2X);
	REQUIRE_FALSE(lost.IsOk());
	CHECK(lost.GetError().Category() == ErrorCategory::DeviceLost);
	CHECK(log.live == 0);
	CHECK(backend.State() == LifecycleState::ShutDown);
}

TEST_CASE("W04-008 the shell obeys the facade's order and its own inputs")
{
	SessionLog log;
	auto backend = MakeBackend(log);

	/* Out of order before initialise, as W04-002 requires. */
	CHECK(backend->BeginFrame().GetError().Category() == ErrorCategory::Internal);
	CHECK(log.events.empty());

	/* Bad inputs are the caller's data, and nothing is created. */
	const Status empty = backend->Initialize(SurfaceExtent{});
	REQUIRE_FALSE(empty.IsOk());
	CHECK(empty.GetError().Category() == ErrorCategory::InvalidData);
	CHECK(log.events.empty());
	CHECK(log.live == 0);

	RendererConfig broken;
	broken.anisotropy = 17;
	auto invalid = MakeBackend(log, broken);
	const Status rejected = invalid->Initialize(WINDOW_1X);
	REQUIRE_FALSE(rejected.IsOk());
	CHECK(rejected.GetError().Category() == ErrorCategory::InvalidData);
	CHECK(log.live == 0);

	/* A sound configuration then runs the whole legal path. */
	REQUIRE(backend->Initialize(WINDOW_1X));
	REQUIRE(backend->BeginFrame());
	REQUIRE(backend->Submit());
	REQUIRE(backend->CompositeGui());
	REQUIRE(backend->EndFrame());
	REQUIRE(backend->Resize(WINDOW_2X));
	REQUIRE(backend->Suspend());
	REQUIRE(backend->Resume());
	REQUIRE(backend->Shutdown());
	CHECK(backend->FrameCount() == 1);
	CHECK(log.live == 0);
}

TEST_CASE("W04-008 a session that refuses to suspend leaves the backend ready")
{
	SessionLog log;
	auto session = std::make_unique<ScriptedSession>(log);
	session->fail_suspend = true;
	OgreRenderBackend backend(std::move(session), RendererConfig{});

	REQUIRE(backend.Initialize(WINDOW_1X));
	const Status refused = backend.Suspend();
	REQUIRE_FALSE(refused.IsOk());
	CHECK(refused.GetError().Category() == ErrorCategory::Internal);
	/* The state did not move, so the caller can keep rendering. */
	CHECK(backend.State() == LifecycleState::Ready);
	CHECK(log.live == ENGINE_STAGES.size());
	REQUIRE(backend.BeginFrame());
	REQUIRE(backend.EndFrame());
	REQUIRE(backend.Shutdown());
	CHECK(log.live == 0);
}
