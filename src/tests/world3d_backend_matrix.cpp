/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_matrix.cpp The version 1.0 lifecycle and error matrix (W04-021). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/factory.h"
#include "../world3d/backend/mode_controller.h"
#include "../world3d/backend/native_surface.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/backend/ogre_backend.h"
#include "../world3d/backend/presentation_policy.h"
#include "../world3d/backend/resize_controller.h"

#include <array>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>

#include "../safeguards.h"

using World3D::Backend::EngineStage;
using World3D::Backend::ENGINE_STAGES;
using World3D::Backend::Error;
using World3D::Backend::ErrorCategory;
using World3D::Backend::ErrorCategoryName;
using World3D::Backend::IEngineSession;
using World3D::Backend::IRenderBackend;
using World3D::Backend::LifecycleCall;
using World3D::Backend::LifecycleCallName;
using World3D::Backend::LifecycleGuard;
using World3D::Backend::LifecycleState;
using World3D::Backend::LifecycleStateName;
using World3D::Backend::ModeController;
using World3D::Backend::NullRenderBackend;
using World3D::Backend::OgreRenderBackend;
using World3D::Backend::RendererConfig;
using World3D::Backend::ResizeController;
using World3D::Backend::ResizeDecision;
using World3D::Backend::Result;
using World3D::Backend::Status;
using World3D::Backend::SurfaceExtent;
using World3D::Backend::SuspendCause;
using World3D::Backend::SuspendPolicy;

namespace {

constexpr SurfaceExtent WINDOW{800, 600, 1600, 1200};
constexpr SurfaceExtent SMALLER{640, 480, 1280, 960};

constexpr std::array<LifecycleState, 5> ALL_STATES = {
	LifecycleState::Uninitialised, LifecycleState::Ready, LifecycleState::InFrame,
	LifecycleState::Suspended, LifecycleState::ShutDown,
};

constexpr std::array<LifecycleCall, 9> ALL_CALLS = {
	LifecycleCall::Initialize, LifecycleCall::Resize, LifecycleCall::BeginFrame,
	LifecycleCall::Submit, LifecycleCall::CompositeGui, LifecycleCall::EndFrame,
	LifecycleCall::Suspend, LifecycleCall::Resume, LifecycleCall::Shutdown,
};

constexpr std::array<ErrorCategory, 6> ALL_CATEGORIES = {
	ErrorCategory::Unavailable, ErrorCategory::Unsupported, ErrorCategory::MissingResource,
	ErrorCategory::DeviceLost, ErrorCategory::InvalidData, ErrorCategory::Internal,
};

/** Drives a guard into any state through legal calls only. */
LifecycleGuard GuardIn(LifecycleState state)
{
	LifecycleGuard guard;
	const auto advance = [&guard](LifecycleCall call) {
		REQUIRE(guard.Admit(call).IsOk());
		guard.Completed(call);
	};
	switch (state) {
		case LifecycleState::Uninitialised: break;
		case LifecycleState::Ready: advance(LifecycleCall::Initialize); break;
		case LifecycleState::InFrame: advance(LifecycleCall::Initialize); advance(LifecycleCall::BeginFrame); break;
		case LifecycleState::Suspended: advance(LifecycleCall::Initialize); advance(LifecycleCall::Suspend); break;
		case LifecycleState::ShutDown: advance(LifecycleCall::Initialize); advance(LifecycleCall::Shutdown); break;
	}
	REQUIRE(guard.State() == state);
	return guard;
}

/** A session that can fail at one stage with a chosen category. */
class MatrixSession final : public IEngineSession {
public:
	struct Script {
		EngineStage fail_stage = EngineStage::Root;
		bool fail = false;
		ErrorCategory category = ErrorCategory::Unavailable;
		bool lose_device_on_frame = false;
		uint32_t live = 0;
	};

	explicit MatrixSession(Script &script) : script(script) {}

	Status Create(EngineStage stage, const RendererConfig &, const SurfaceExtent &) override
	{
		if (this->script.fail && stage == this->script.fail_stage) {
			return World3D::Backend::Failure(this->script.category, "the matrix asked this stage to fail");
		}
		++this->script.live;
		return Status::Ok();
	}
	void Destroy(EngineStage) noexcept override { --this->script.live; }
	Status Resize(const SurfaceExtent &) override { return Status::Ok(); }
	Status RenderFrame() override
	{
		if (this->script.lose_device_on_frame) return World3D::Backend::Failure(ErrorCategory::DeviceLost, "the drawable was lost");
		return Status::Ok();
	}
	Status SetPresenting(bool) override { return Status::Ok(); }
	uint32_t LiveObjectCount() const override { return this->script.live; }

private:
	Script &script;
};

}

TEST_CASE("W04-021 every state and call pair has an assertion")
{
	/* The matrix: one assertion per (state, call), legal and illegal alike. */
	std::set<std::pair<LifecycleState, LifecycleCall>> covered;
	size_t admitted = 0;
	size_t rejected = 0;

	for (LifecycleState state : ALL_STATES) {
		for (LifecycleCall call : ALL_CALLS) {
			LifecycleGuard guard = GuardIn(state);
			const Status status = guard.Admit(call);
			INFO(std::string(LifecycleStateName(state)) + " + " + std::string(LifecycleCallName(call)));
			CHECK(status.IsOk() == guard.Allows(call));
			if (status.IsOk()) {
				++admitted;
			} else {
				++rejected;
				/* Every rejection is a caller defect, named as such. */
				CHECK(status.GetError().Category() == ErrorCategory::Internal);
				CHECK(status.GetError().Message().find(LifecycleCallName(call)) != std::string::npos);
				CHECK(status.GetError().Message().find(LifecycleStateName(state)) != std::string::npos);
			}
			covered.insert({state, call});
		}
	}

	CHECK(covered.size() == ALL_STATES.size() * ALL_CALLS.size());
	CHECK(covered.size() == 45);
	/* The legal transitions of the documented machine: 1 + 4 + 3 + 3 + 0. */
	CHECK(admitted == 11);
	CHECK(rejected == 34);
}

TEST_CASE("W04-021 every error category is produced by a real path")
{
	std::map<ErrorCategory, std::string> produced;
	const auto record = [&produced](const Status &status, std::string_view path) {
		REQUIRE_FALSE(status.IsOk());
		produced.emplace(status.GetError().Category(), std::string(path));
	};

	/* internal: an out-of-order call. */
	{
		NullRenderBackend backend;
		record(backend.Submit(), "submit before initialize");
	}
	/* invalid-data: an extent with no area. */
	{
		NullRenderBackend backend;
		record(backend.Initialize(SurfaceExtent{}), "empty extent");
	}
	/* unsupported: a backend this build never compiled in. */
	{
		RendererConfig config;
		config.api = World3D::Backend::BackendApi::Direct3D11;
		const auto created = World3D::Backend::CreateRenderBackend(config);
		REQUIRE_FALSE(created.IsOk());
		produced.emplace(created.GetError().Category(), "reserved port backend");
	}
	/* unavailable and missing-resource: injected creation failures. */
	for (ErrorCategory category : {ErrorCategory::Unavailable, ErrorCategory::MissingResource}) {
		MatrixSession::Script script;
		script.fail = true;
		script.fail_stage = EngineStage::Resources;
		script.category = category;
		OgreRenderBackend backend(std::make_unique<MatrixSession>(script), RendererConfig{});
		record(backend.Initialize(WINDOW), "injected stage failure");
		CHECK(script.live == 0);
	}
	/* device-lost: a frame that loses its drawable. */
	{
		MatrixSession::Script script;
		script.lose_device_on_frame = true;
		OgreRenderBackend backend(std::make_unique<MatrixSession>(script), RendererConfig{});
		REQUIRE(backend.Initialize(WINDOW));
		REQUIRE(backend.BeginFrame());
		record(backend.EndFrame(), "lost drawable");
		CHECK(backend.State() == LifecycleState::ShutDown);
		CHECK(script.live == 0);
	}

	for (ErrorCategory category : ALL_CATEGORIES) {
		INFO(ErrorCategoryName(category));
		CHECK(produced.count(category) == 1);
	}
	CHECK(produced.size() == ALL_CATEGORIES.size());
}

TEST_CASE("W04-021 double shutdown, partial init and zero resize behave")
{
	/* Double shutdown: the second is refused, nothing is released twice. */
	MatrixSession::Script script;
	{
		OgreRenderBackend backend(std::make_unique<MatrixSession>(script), RendererConfig{});
		REQUIRE(backend.Initialize(WINDOW));
		CHECK(script.live == ENGINE_STAGES.size());
		REQUIRE(backend.Shutdown());
		CHECK(script.live == 0);
		const Status again = backend.Shutdown();
		REQUIRE_FALSE(again.IsOk());
		CHECK(again.GetError().Category() == ErrorCategory::Internal);
		CHECK(script.live == 0);
	}

	/* Partial init: a failure at each stage in turn releases what exists. */
	for (size_t index = 0; index < ENGINE_STAGES.size(); ++index) {
		MatrixSession::Script partial;
		partial.fail = true;
		partial.fail_stage = ENGINE_STAGES[index];
		OgreRenderBackend backend(std::make_unique<MatrixSession>(partial), RendererConfig{});
		INFO(World3D::Backend::EngineStageName(ENGINE_STAGES[index]));
		CHECK_FALSE(backend.Initialize(WINDOW).IsOk());
		CHECK(partial.live == 0);
		CHECK(backend.State() == LifecycleState::Uninitialised);
	}

	/* Zero resize: suspends, never rebuilds, never presents. */
	ResizeController resize;
	resize.Adopt(WINDOW);
	CHECK(resize.Report(SurfaceExtent{800, 600, 0, 0}) == ResizeDecision::Suspend);
	CHECK_FALSE(resize.TakeRebuild().has_value());
	CHECK_FALSE(resize.CanPresent());
	CHECK(resize.Rebuilds() == 0);
	/* And the size that comes back rebuilds exactly once. */
	CHECK(resize.Report(SMALLER) == ResizeDecision::Pending);
	REQUIRE(resize.TakeRebuild().has_value());
	CHECK(resize.Rebuilds() == 1);
}

TEST_CASE("W04-021 suspend, device loss and the classic fallback are covered")
{
	/* Suspend: submission stops and resumes with the last cause. */
	SuspendPolicy suspend;
	CHECK(suspend.Suspend(SuspendCause::Minimised));
	CHECK_FALSE(suspend.MayPresent());
	CHECK(suspend.Resume(SuspendCause::Minimised));
	CHECK(suspend.MayPresent());

	/* Device loss through the mode controller: the mode goes off, the player
	 * is told once, and the classic view takes over. */
	MatrixSession::Script script;
	ModeController controller([&script](const RendererConfig &config) -> Result<std::unique_ptr<IRenderBackend>> {
		return std::unique_ptr<IRenderBackend>(new OgreRenderBackend(std::make_unique<MatrixSession>(script), config));
	}, RendererConfig{});

	REQUIRE(controller.Activate(WINDOW));
	CHECK(controller.IsActive());
	const Status lost = controller.ReportFailure(Error(ErrorCategory::DeviceLost, "the drawable was lost"));
	REQUIRE_FALSE(lost.IsOk());
	CHECK_FALSE(controller.IsActive());
	CHECK(script.live == 0);
	REQUIRE(controller.Messages().Count() == 2);
	CHECK(controller.Messages().Messages()[0].string_id == "STR_WORLD3D_ERROR_DEVICE_LOST");
	CHECK(controller.Messages().Messages()[1].string_id == World3D::Backend::FallbackStringId());
}

TEST_CASE("W04-021 the matrix excludes the deferred SDL2 adapter")
{
	/* Version 1.0 builds macOS/Metal only (ADR-007). The port identifiers
	 * exist so settings keep their meaning, and creating one is refused, which
	 * is what keeps a deferred adapter out of this matrix. */
	for (World3D::Backend::BackendApi api : {World3D::Backend::BackendApi::Direct3D11, World3D::Backend::BackendApi::OpenGL3Plus}) {
		RendererConfig config;
		config.api = api;
		const auto created = World3D::Backend::CreateRenderBackend(config);
		REQUIRE_FALSE(created.IsOk());
		CHECK(created.GetError().Category() == ErrorCategory::Unsupported);
	}
	/* The neutral surface platforms name the deferred targets but nothing in
	 * this matrix constructs one. */
	CHECK(World3D::Backend::SurfacePlatformName(World3D::Backend::SurfacePlatform::MacOSMetal) == "macos-metal");
}
