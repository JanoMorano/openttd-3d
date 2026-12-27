/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_frame_plan.cpp Tests for the per-frame pass order (W05-001). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/frame_plan.h"

#include <set>
#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::ErrorCategory;
using World3D::Backend::FramePass;
using World3D::Backend::FramePassClears;
using World3D::Backend::FramePassIsOptional;
using World3D::Backend::FramePassName;
using World3D::Backend::FramePassOwner;
using World3D::Backend::FramePassOwnerName;
using World3D::Backend::FramePassOwnerOf;
using World3D::Backend::FRAME_PASSES;
using World3D::Backend::FramePlan;
using World3D::Backend::Status;

namespace {

/** A backend that records the passes it was given, and nothing else. */
struct RecordingFrameBackend {
	FramePlan plan;
	std::vector<std::string> recorded;
	std::vector<std::string> refused;

	Status Submit(FramePass pass)
	{
		const Status admitted = this->plan.Submit(pass);
		if (!admitted) {
			this->refused.emplace_back(FramePassName(pass));
			return admitted;
		}
		this->recorded.emplace_back(FramePassName(pass));
		return Status::Ok();
	}
};

}

TEST_CASE("W05-001 a full frame records the exact pass order")
{
	RecordingFrameBackend backend;
	backend.plan.Begin();
	for (FramePass pass : FRAME_PASSES) REQUIRE(backend.Submit(pass));

	CHECK(backend.plan.Describe() == "world-opaque world-cutout transparent-effects selection gui-overlay system-cursor present");
	CHECK(backend.recorded.size() == FRAME_PASSES.size());
	CHECK(backend.refused.empty());
	CHECK(backend.plan.HasCleared());
	CHECK(backend.plan.HasPresented());
	CHECK(backend.plan.Complete());
}

TEST_CASE("W05-001 an out-of-order pass is rejected without reaching the device")
{
	RecordingFrameBackend backend;
	backend.plan.Begin();
	REQUIRE(backend.Submit(FramePass::WorldOpaque));
	REQUIRE(backend.Submit(FramePass::GuiOverlay));

	/* Everything the GUI overlay already passed is now too late. */
	for (FramePass pass : {FramePass::WorldOpaque, FramePass::WorldCutout, FramePass::TransparentEffects, FramePass::Selection}) {
		const Status status = backend.Submit(pass);
		INFO(FramePassName(pass));
		REQUIRE_FALSE(status.IsOk());
		CHECK(status.GetError().Category() == ErrorCategory::Internal);
		CHECK(status.GetError().Message().find(FramePassName(pass)) != std::string::npos);
		CHECK(status.GetError().Message().find("gui-overlay") != std::string::npos);
	}
	/* A repeat of the pass just submitted is equally out of order. */
	CHECK_FALSE(backend.Submit(FramePass::GuiOverlay).IsOk());

	CHECK(backend.recorded == std::vector<std::string>{"world-opaque", "gui-overlay"});
	CHECK(backend.refused.size() == 5);
	/* The frame is still usable: the passes that remain are still legal. */
	REQUIRE(backend.Submit(FramePass::Present));
	CHECK(backend.plan.Complete());
}

TEST_CASE("W05-001 optional passes may be skipped and required ones may not")
{
	/* A frame with nothing transparent, nothing selected and no cursor. */
	RecordingFrameBackend backend;
	backend.plan.Begin();
	REQUIRE(backend.Submit(FramePass::WorldOpaque));
	REQUIRE(backend.Submit(FramePass::GuiOverlay));
	REQUIRE(backend.Submit(FramePass::Present));
	CHECK(backend.plan.Describe() == "world-opaque gui-overlay present");
	CHECK(backend.plan.Complete());

	for (FramePass pass : FRAME_PASSES) {
		INFO(FramePassName(pass));
		CHECK(FramePassIsOptional(pass) == (pass != FramePass::WorldOpaque && pass != FramePass::Present));
	}

	/* A frame that never cleared cannot draw, and cannot complete. */
	FramePlan unclear;
	unclear.Begin();
	const Status early = unclear.Submit(FramePass::GuiOverlay);
	REQUIRE_FALSE(early.IsOk());
	CHECK(early.GetError().Message().find("before the frame was cleared") != std::string::npos);
	CHECK_FALSE(unclear.Complete().IsOk());

	/* A frame that drew but never presented cannot complete either. */
	FramePlan unpresented;
	unpresented.Begin();
	REQUIRE(unpresented.Submit(FramePass::WorldOpaque));
	const Status incomplete = unpresented.Complete();
	REQUIRE_FALSE(incomplete.IsOk());
	CHECK(incomplete.GetError().Message().find("without presenting") != std::string::npos);
}

TEST_CASE("W05-001 exactly one pass clears and every pass has one owner")
{
	size_t clears = 0;
	std::set<std::string_view> names;
	for (FramePass pass : FRAME_PASSES) {
		if (FramePassClears(pass)) ++clears;
		names.insert(FramePassName(pass));
		CHECK_FALSE(FramePassName(pass).empty());
		CHECK_FALSE(FramePassOwnerName(FramePassOwnerOf(pass)).empty());
	}
	CHECK(clears == 1);
	CHECK(names.size() == FRAME_PASSES.size());

	/* The world owns the scene passes, the GUI owns its overlay, and the
	 * platform owns the cursor and the presentation. */
	CHECK(FramePassOwnerOf(FramePass::WorldOpaque) == FramePassOwner::World);
	CHECK(FramePassOwnerOf(FramePass::Selection) == FramePassOwner::World);
	CHECK(FramePassOwnerOf(FramePass::GuiOverlay) == FramePassOwner::Gui);
	CHECK(FramePassOwnerOf(FramePass::SystemCursor) == FramePassOwner::Platform);
	CHECK(FramePassOwnerOf(FramePass::Present) == FramePassOwner::Platform);
}

TEST_CASE("W05-001 a new frame starts from nothing")
{
	FramePlan plan;
	for (int frame = 0; frame < 5; ++frame) {
		plan.Begin();
		CHECK(plan.Submitted().empty());
		CHECK_FALSE(plan.HasCleared());
		CHECK_FALSE(plan.HasPresented());
		REQUIRE(plan.Submit(FramePass::WorldOpaque));
		REQUIRE(plan.Submit(FramePass::Present));
		CHECK(plan.Complete());
	}
	CHECK(plan.Frames() == 5);
}
