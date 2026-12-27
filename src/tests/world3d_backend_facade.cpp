/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_facade.cpp Tests for the World3D backend lifecycle facade (W04-002). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/backend.h"

#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::ErrorCategory;
using World3D::Backend::IRenderBackend;
using World3D::Backend::LifecycleCall;
using World3D::Backend::LifecycleCallName;
using World3D::Backend::LifecycleGuard;
using World3D::Backend::LifecycleState;
using World3D::Backend::LifecycleStateName;
using World3D::Backend::Status;
using World3D::Backend::SurfaceExtent;

namespace {

/**
 * A backend that owns no device: it admits each call through the shared
 * guard and records the ones it accepted. Rejections are recorded separately,
 * so a test can tell "never reached the backend" from "did nothing".
 */
class RecordingBackend final : public IRenderBackend {
public:
	std::vector<std::string> accepted; ///< Calls that passed the guard, in order.
	std::vector<std::string> rejected; ///< Calls the guard refused, in order.
	SurfaceExtent extent{}; ///< Last extent Initialize or Resize accepted.

	LifecycleState State() const override { return this->guard.State(); }

	Status Initialize(const SurfaceExtent &extent) override { return this->Run(LifecycleCall::Initialize, &extent); }
	Status Resize(const SurfaceExtent &extent) override { return this->Run(LifecycleCall::Resize, &extent); }
	Status BeginFrame() override { return this->Run(LifecycleCall::BeginFrame); }
	Status Submit() override { return this->Run(LifecycleCall::Submit); }
	Status CompositeGui() override { return this->Run(LifecycleCall::CompositeGui); }
	Status EndFrame() override { return this->Run(LifecycleCall::EndFrame); }
	Status Suspend() override { return this->Run(LifecycleCall::Suspend); }
	Status Resume() override { return this->Run(LifecycleCall::Resume); }
	Status Shutdown() override { return this->Run(LifecycleCall::Shutdown); }

	/** The accepted calls as one string, for comparing a whole sequence. */
	std::string Sequence() const
	{
		std::string result;
		for (const std::string &call : this->accepted) {
			if (!result.empty()) result += ' ';
			result += call;
		}
		return result;
	}

private:
	LifecycleGuard guard;

	Status Run(LifecycleCall call, const SurfaceExtent *extent = nullptr)
	{
		const Status admitted = this->guard.Admit(call);
		if (!admitted) {
			this->rejected.emplace_back(LifecycleCallName(call));
			return admitted;
		}
		/* A real backend validates its data after the guard and before the
		 * device; an invalid extent is the caller's data, not its order. */
		if (extent != nullptr && !extent->IsValid()) {
			return World3D::Backend::Failure(ErrorCategory::InvalidData, "surface extent was empty or smaller than its logical size");
		}
		if (extent != nullptr) this->extent = *extent;
		this->accepted.emplace_back(LifecycleCallName(call));
		this->guard.Completed(call);
		return Status::Ok();
	}
};

constexpr SurfaceExtent WINDOW_1X{800, 600, 800, 600};
constexpr SurfaceExtent WINDOW_2X{800, 600, 1600, 1200};

}

TEST_CASE("W04-002 the legal lifecycle sequence is recorded exactly")
{
	RecordingBackend backend;
	CHECK(backend.State() == LifecycleState::Uninitialised);

	REQUIRE(backend.Initialize(WINDOW_2X));
	CHECK(backend.State() == LifecycleState::Ready);
	CHECK(backend.extent == WINDOW_2X);

	/* Two frames, the second one without a GUI overlay. */
	REQUIRE(backend.BeginFrame());
	CHECK(backend.State() == LifecycleState::InFrame);
	REQUIRE(backend.Submit());
	REQUIRE(backend.CompositeGui());
	REQUIRE(backend.EndFrame());
	CHECK(backend.State() == LifecycleState::Ready);
	REQUIRE(backend.BeginFrame());
	REQUIRE(backend.Submit());
	REQUIRE(backend.EndFrame());

	REQUIRE(backend.Resize(WINDOW_1X));
	CHECK(backend.extent == WINDOW_1X);
	REQUIRE(backend.Suspend());
	CHECK(backend.State() == LifecycleState::Suspended);
	/* A window may be resized while it is not presenting. */
	REQUIRE(backend.Resize(WINDOW_2X));
	REQUIRE(backend.Resume());
	CHECK(backend.State() == LifecycleState::Ready);
	REQUIRE(backend.Shutdown());
	CHECK(backend.State() == LifecycleState::ShutDown);

	CHECK(backend.Sequence() == "Initialize BeginFrame Submit CompositeGui EndFrame BeginFrame Submit EndFrame Resize Suspend Resize Resume Shutdown");
	CHECK(backend.rejected.empty());
}

TEST_CASE("W04-002 a draw before initialize is rejected as internal")
{
	RecordingBackend backend;
	for (const Status &status : {backend.BeginFrame(), backend.Submit(), backend.CompositeGui(), backend.EndFrame(), backend.Resize(WINDOW_1X), backend.Suspend(), backend.Resume(), backend.Shutdown()}) {
		REQUIRE_FALSE(status.IsOk());
		CHECK(status.GetError().Category() == ErrorCategory::Internal);
		CHECK(status.GetError().Message().find(LifecycleStateName(LifecycleState::Uninitialised)) != std::string::npos);
	}
	/* Nothing reached the backend and the state never moved. */
	CHECK(backend.accepted.empty());
	CHECK(backend.rejected.size() == 8);
	CHECK(backend.State() == LifecycleState::Uninitialised);

	/* Initialize still works afterwards: a rejection costs nothing. */
	REQUIRE(backend.Initialize(WINDOW_1X));
	CHECK(backend.Sequence() == "Initialize");
}

TEST_CASE("W04-002 every call after shutdown is rejected as internal")
{
	RecordingBackend backend;
	REQUIRE(backend.Initialize(WINDOW_1X));
	REQUIRE(backend.Shutdown());
	const size_t accepted_before = backend.accepted.size();

	for (const Status &status : {backend.Initialize(WINDOW_1X), backend.Resize(WINDOW_1X), backend.BeginFrame(), backend.Submit(), backend.CompositeGui(), backend.EndFrame(), backend.Suspend(), backend.Resume(), backend.Shutdown()}) {
		REQUIRE_FALSE(status.IsOk());
		CHECK(status.GetError().Category() == ErrorCategory::Internal);
		CHECK(status.GetError().Message().find(LifecycleStateName(LifecycleState::ShutDown)) != std::string::npos);
	}
	CHECK(backend.accepted.size() == accepted_before);
	CHECK(backend.State() == LifecycleState::ShutDown);
}

TEST_CASE("W04-002 the guard rejects every other illegal transition")
{
	/* Frame calls outside a frame, and frame nesting inside one. */
	RecordingBackend outside;
	REQUIRE(outside.Initialize(WINDOW_1X));
	for (const Status &status : {outside.Submit(), outside.CompositeGui(), outside.EndFrame(), outside.Resume()}) {
		REQUIRE_FALSE(status.IsOk());
		CHECK(status.GetError().Category() == ErrorCategory::Internal);
	}
	CHECK(outside.State() == LifecycleState::Ready);

	RecordingBackend inside;
	REQUIRE(inside.Initialize(WINDOW_1X));
	REQUIRE(inside.BeginFrame());
	for (const Status &status : {inside.BeginFrame(), inside.Initialize(WINDOW_1X), inside.Resize(WINDOW_1X), inside.Suspend(), inside.Resume(), inside.Shutdown()}) {
		REQUIRE_FALSE(status.IsOk());
		CHECK(status.GetError().Category() == ErrorCategory::Internal);
	}
	CHECK(inside.State() == LifecycleState::InFrame);
	/* The open frame can still be closed, so a rejection is not fatal. */
	REQUIRE(inside.EndFrame());
	REQUIRE(inside.Shutdown());

	/* Suspending twice, and initialising a suspended backend. */
	RecordingBackend suspended;
	REQUIRE(suspended.Initialize(WINDOW_1X));
	REQUIRE(suspended.Suspend());
	for (const Status &status : {suspended.Suspend(), suspended.BeginFrame(), suspended.Initialize(WINDOW_1X), suspended.Submit()}) {
		REQUIRE_FALSE(status.IsOk());
		CHECK(status.GetError().Category() == ErrorCategory::Internal);
	}
	CHECK(suspended.State() == LifecycleState::Suspended);
}

TEST_CASE("W04-002 the guard admits exactly the documented calls per state")
{
	/* The state machine in backend.h, written out once more as data. */
	const std::vector<std::pair<LifecycleState, std::vector<LifecycleCall>>> legal = {
		{LifecycleState::Uninitialised, {LifecycleCall::Initialize}},
		{LifecycleState::Ready, {LifecycleCall::Resize, LifecycleCall::BeginFrame, LifecycleCall::Suspend, LifecycleCall::Shutdown}},
		{LifecycleState::InFrame, {LifecycleCall::Submit, LifecycleCall::CompositeGui, LifecycleCall::EndFrame}},
		{LifecycleState::Suspended, {LifecycleCall::Resize, LifecycleCall::Resume, LifecycleCall::Shutdown}},
		{LifecycleState::ShutDown, {}},
	};
	const std::vector<LifecycleCall> all = {LifecycleCall::Initialize, LifecycleCall::Resize, LifecycleCall::BeginFrame, LifecycleCall::Submit, LifecycleCall::CompositeGui, LifecycleCall::EndFrame, LifecycleCall::Suspend, LifecycleCall::Resume, LifecycleCall::Shutdown};

	for (const auto &[state, allowed] : legal) {
		/* Drive a guard into the state through legal calls only. */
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

		for (LifecycleCall call : all) {
			const bool expected = std::find(allowed.begin(), allowed.end(), call) != allowed.end();
			INFO(std::string(LifecycleStateName(state)) + " + " + std::string(LifecycleCallName(call)));
			CHECK(guard.Allows(call) == expected);
			CHECK(guard.Admit(call).IsOk() == expected);
		}
	}
}

TEST_CASE("W04-002 a lost device leaves the backend shut down")
{
	LifecycleGuard guard;
	REQUIRE(guard.Admit(LifecycleCall::Initialize).IsOk());
	guard.Completed(LifecycleCall::Initialize);
	guard.Lost();
	CHECK(guard.State() == LifecycleState::ShutDown);
	CHECK_FALSE(guard.Allows(LifecycleCall::BeginFrame));
	CHECK_FALSE(guard.Allows(LifecycleCall::Shutdown));
}

TEST_CASE("W04-002 an invalid extent is the caller's data, not its order")
{
	RecordingBackend backend;
	const Status empty = backend.Initialize(SurfaceExtent{});
	REQUIRE_FALSE(empty.IsOk());
	CHECK(empty.GetError().Category() == ErrorCategory::InvalidData);
	/* The order was legal, so the backend may still be initialised. */
	CHECK(backend.State() == LifecycleState::Uninitialised);
	CHECK(backend.rejected.empty());
	REQUIRE(backend.Initialize(WINDOW_2X));

	/* A drawable smaller than the logical size is not a valid scale. */
	const Status shrunk = backend.Resize(SurfaceExtent{800, 600, 400, 300});
	REQUIRE_FALSE(shrunk.IsOk());
	CHECK(shrunk.GetError().Category() == ErrorCategory::InvalidData);
	CHECK(backend.extent == WINDOW_2X);
}
