/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_mode.cpp Tests for the World3D mode lifecycle through the facade (W04-019). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/mode_controller.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/backend/ogre_backend.h"

#include <memory>
#include <string>

#include "../safeguards.h"

using World3D::Backend::EngineStage;
using World3D::Backend::ENGINE_STAGES;
using World3D::Backend::Error;
using World3D::Backend::ErrorCategory;
using World3D::Backend::IEngineSession;
using World3D::Backend::IRenderBackend;
using World3D::Backend::LifecycleState;
using World3D::Backend::ModeController;
using World3D::Backend::NullRenderBackend;
using World3D::Backend::OgreRenderBackend;
using World3D::Backend::RendererConfig;
using World3D::Backend::Result;
using World3D::Backend::Status;
using World3D::Backend::SurfaceExtent;

namespace {

constexpr SurfaceExtent WINDOW{800, 600, 1600, 1200};

/** A session that stands in for the real engine, and can refuse to start. */
class StubSession final : public IEngineSession {
public:
	struct Counters {
		int creates = 0;
		int destroys = 0;
		uint32_t live = 0;
		bool fail_creation = false;
	};

	explicit StubSession(Counters &counters) : counters(counters) {}

	Status Create(EngineStage stage, const RendererConfig &, const SurfaceExtent &) override
	{
		++this->counters.creates;
		if (this->counters.fail_creation && stage == EngineStage::Window) {
			return World3D::Backend::Failure(ErrorCategory::Unavailable, "no device for this window");
		}
		++this->counters.live;
		return Status::Ok();
	}
	void Destroy(EngineStage) noexcept override
	{
		++this->counters.destroys;
		--this->counters.live;
	}
	Status Resize(const SurfaceExtent &) override { return Status::Ok(); }
	Status RenderFrame() override { return Status::Ok(); }
	Status SetPresenting(bool) override { return Status::Ok(); }
	uint32_t LiveObjectCount() const override { return this->counters.live; }

private:
	Counters &counters;
};

/** The null backend, as the dedicated guard tests use it. */
ModeController::BackendFactory NullFactory()
{
	return [](const RendererConfig &config) -> Result<std::unique_ptr<IRenderBackend>> {
		return std::unique_ptr<IRenderBackend>(new NullRenderBackend(config));
	};
}

/** The engine-backed shell over a stub session, as the real path is shaped. */
ModeController::BackendFactory EngineFactory(StubSession::Counters &counters)
{
	return [&counters](const RendererConfig &config) -> Result<std::unique_ptr<IRenderBackend>> {
		return std::unique_ptr<IRenderBackend>(new OgreRenderBackend(std::make_unique<StubSession>(counters), config));
	};
}

}

TEST_CASE("W04-019 twenty activate and deactivate cycles leave no stale active state")
{
	StubSession::Counters counters;
	for (int backend = 0; backend < 2; ++backend) {
		const bool engine_backed = backend == 1;
		INFO(std::string(engine_backed ? "engine-backed shell" : "null backend"));
		ModeController controller(engine_backed ? EngineFactory(counters) : NullFactory(), RendererConfig{});

		for (int cycle = 0; cycle < 20; ++cycle) {
			INFO("cycle " << cycle);
			REQUIRE(controller.Activate(WINDOW));
			CHECK(controller.IsActive());
			REQUIRE(controller.Backend() != nullptr);
			CHECK(controller.Backend()->State() == LifecycleState::Ready);

			/* A frame, as the runtime would drive it. */
			REQUIRE(controller.Backend()->BeginFrame());
			REQUIRE(controller.Backend()->EndFrame());

			REQUIRE(controller.Deactivate());
			CHECK_FALSE(controller.IsActive());
			/* No backend is left behind, so nothing downstream can observe a
			 * 3D mode without a renderer. */
			CHECK(controller.Backend() == nullptr);
		}

		CHECK(controller.Activations() == 20);
		CHECK(controller.Deactivations() == 20);
		CHECK(controller.Shutdowns() == 20);
		CHECK(controller.FailedActivations() == 0);
		CHECK(controller.Messages().Count() == 0);
	}
	/* The engine-backed cycles created and released every stage each time. */
	CHECK(counters.creates == 20 * static_cast<int>(ENGINE_STAGES.size()));
	CHECK(counters.destroys == counters.creates);
	CHECK(counters.live == 0);
}

TEST_CASE("W04-019 a failed initialisation never sets the mode active")
{
	StubSession::Counters counters;
	counters.fail_creation = true;
	ModeController controller(EngineFactory(counters), RendererConfig{});

	const Status failed = controller.Activate(WINDOW);
	REQUIRE_FALSE(failed.IsOk());
	CHECK(failed.GetError().Category() == ErrorCategory::Unavailable);
	CHECK_FALSE(controller.IsActive());
	CHECK(controller.Backend() == nullptr);
	CHECK(controller.Activations() == 0);
	CHECK(controller.FailedActivations() == 1);
	/* The half-built backend released what it had created. */
	CHECK(counters.live == 0);
	CHECK(counters.destroys == counters.creates - 1);

	/* Exactly one player message plus the classic-view confirmation. */
	CHECK(controller.Messages().Count() == 2);
	CHECK(controller.Messages().Messages().front().string_id == "STR_WORLD3D_ERROR_UNAVAILABLE");

	/* A factory that fails outright is the same story. */
	ModeController refused([](const RendererConfig &) -> Result<std::unique_ptr<IRenderBackend>> {
		return Error(ErrorCategory::Unsupported, "no backend in this build");
	}, RendererConfig{});
	CHECK_FALSE(refused.Activate(WINDOW).IsOk());
	CHECK_FALSE(refused.IsActive());
	CHECK(refused.Messages().Messages().front().string_id == "STR_WORLD3D_ERROR_UNSUPPORTED");

	/* And so is a factory that reports success without a backend. */
	ModeController empty([](const RendererConfig &) -> Result<std::unique_ptr<IRenderBackend>> {
		return std::unique_ptr<IRenderBackend>();
	}, RendererConfig{});
	const Status nothing = empty.Activate(WINDOW);
	REQUIRE_FALSE(nothing.IsOk());
	CHECK(nothing.GetError().Category() == ErrorCategory::Internal);
	CHECK_FALSE(empty.IsActive());

	/* Once it can succeed, the mode goes on normally. */
	counters.fail_creation = false;
	REQUIRE(controller.Activate(WINDOW));
	CHECK(controller.IsActive());
	CHECK(controller.Activations() == 1);
}

TEST_CASE("W04-019 driver teardown shuts the backend down exactly once")
{
	StubSession::Counters counters;
	{
		ModeController controller(EngineFactory(counters), RendererConfig{});
		REQUIRE(controller.Activate(WINDOW));
		CHECK(controller.IsActive());

		controller.DriverTeardown();
		CHECK_FALSE(controller.IsActive());
		CHECK(controller.Shutdowns() == 1);
		CHECK(counters.live == 0);

		/* A second teardown, and the destructor after it, add nothing. */
		controller.DriverTeardown();
		CHECK(controller.Shutdowns() == 1);

		/* The window is gone, so the mode cannot come back. */
		const Status refused = controller.Activate(WINDOW);
		REQUIRE_FALSE(refused.IsOk());
		CHECK(refused.GetError().Category() == ErrorCategory::Internal);
		CHECK_FALSE(controller.IsActive());
	}
	CHECK(counters.destroys == static_cast<int>(ENGINE_STAGES.size()));

	/* A teardown while the mode is off shuts nothing down. */
	StubSession::Counters idle;
	ModeController never_active(EngineFactory(idle), RendererConfig{});
	never_active.DriverTeardown();
	CHECK(never_active.Shutdowns() == 0);
	CHECK(idle.creates == 0);
}

TEST_CASE("W04-019 a renderer failure leaves the mode off with one message")
{
	StubSession::Counters counters;
	ModeController controller(EngineFactory(counters), RendererConfig{});
	REQUIRE(controller.Activate(WINDOW));

	const Status reported = controller.ReportFailure(Error(ErrorCategory::DeviceLost, "the drawable was lost"));
	REQUIRE_FALSE(reported.IsOk());
	CHECK_FALSE(controller.IsActive());
	CHECK(controller.Backend() == nullptr);
	CHECK(controller.Shutdowns() == 1);
    CHECK(counters.live == 0);
	CHECK(controller.Messages().Count() == 2);
	CHECK(controller.Messages().Messages().front().string_id == "STR_WORLD3D_ERROR_DEVICE_LOST");

	/* Leaving a mode that is already off is not an error. */
	REQUIRE(controller.Deactivate());
	CHECK(controller.Shutdowns() == 1);
}
