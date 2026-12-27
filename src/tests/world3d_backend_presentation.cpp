/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_presentation.cpp Tests for vsync selection (W04-013) and suspend/resume (W04-014). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/presentation_policy.h"
#include "../world3d/diagnostics.h"

#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::SuspendCause;
using World3D::Backend::SuspendCauseName;
using World3D::Backend::SuspendPolicy;
using World3D::Backend::VsyncMode;
using World3D::Backend::VsyncPolicy;

namespace {

/** The simulation state a suspension must not touch. */
struct CpuSnapshot {
	uint64_t tick = 41'900;
	uint32_t chunks = 256;
	double camera_x = 12.5;
	double camera_y = 40.0;

	bool operator==(const CpuSnapshot &other) const = default;
};

/** Counts what a renderer would actually do per frame. */
struct FrameLoop {
	uint64_t submissions = 0;
	uint64_t skipped = 0;

	void Tick(const SuspendPolicy &policy)
	{
		if (policy.MayPresent()) {
			++this->submissions;
		} else {
			++this->skipped;
		}
	}
};

}

TEST_CASE("W04-013 the active vsync mode is reported after every change")
{
	VsyncPolicy policy;
	CHECK(policy.Active() == VsyncMode::On);
	CHECK(policy.PresentInterval() == 1);

	CHECK(policy.Select(VsyncMode::Off));
	CHECK(policy.Active() == VsyncMode::Off);
	CHECK(policy.PresentInterval() == 0);
	CHECK(policy.Describe() == "off");

	CHECK(policy.Select(VsyncMode::On));
	CHECK(policy.Active() == VsyncMode::On);
	CHECK(policy.PresentInterval() == 1);

	CHECK(policy.Select(VsyncMode::Adaptive));
	CHECK(policy.Active() == VsyncMode::Adaptive);
	CHECK(policy.Describe() == "adaptive");
	/* Adaptive waits for a refresh like On, and tears only on a late frame. */
	CHECK(policy.PresentInterval() == 1);

	/* Each of the three changes produced exactly one line, and re-selecting
	 * the same mode produces none: a setting that did not change is not news. */
	CHECK(policy.Log().size() == 3);
	CHECK_FALSE(policy.Select(VsyncMode::Adaptive));
	CHECK(policy.Log().size() == 3);
	for (const std::string &line : policy.Log()) CHECK(line.find("vsync") != std::string::npos);
}

TEST_CASE("W04-013 an unsupported adaptive request falls back and says so once")
{
	VsyncPolicy policy(false);
	CHECK(policy.Select(VsyncMode::Adaptive));
	CHECK(policy.Requested() == VsyncMode::Adaptive);
	CHECK(policy.Active() == VsyncMode::On);
	CHECK(policy.FellBack());
	CHECK(policy.FallbackReports() == 1);
	CHECK(policy.Describe() == "on (requested adaptive, unsupported here)");

	/* Asking again, and again after other changes, never repeats the warning. */
	policy.Select(VsyncMode::Adaptive);
	policy.Select(VsyncMode::Off);
	policy.Select(VsyncMode::Adaptive);
	policy.Select(VsyncMode::On);
	policy.Select(VsyncMode::Adaptive);
	CHECK(policy.FallbackReports() == 1);
	size_t warnings = 0;
	for (const std::string &line : policy.Log()) {
		if (line.find("not available here") != std::string::npos) ++warnings;
	}
	CHECK(warnings == 1);

	/* Where adaptive is supported, nothing falls back at all. */
	VsyncPolicy supported(true);
	CHECK(supported.Select(VsyncMode::Adaptive));
	CHECK_FALSE(supported.FellBack());
	CHECK(supported.FallbackReports() == 0);
}

TEST_CASE("W04-013 a runtime change takes effect without recreating anything")
{
	VsyncPolicy policy;
	/* Frame pacing is the present interval; a change is visible immediately at
	 * the next frame boundary, with no teardown in between. */
	std::vector<uint32_t> intervals;
	for (VsyncMode mode : {VsyncMode::On, VsyncMode::Off, VsyncMode::Adaptive, VsyncMode::Off, VsyncMode::On}) {
		policy.Select(mode);
		intervals.push_back(policy.PresentInterval());
	}
	CHECK(intervals == std::vector<uint32_t>{1, 0, 1, 0, 1});
	/* Four of the five selections changed the active mode. */
	CHECK(policy.Log().size() == 5);
	CHECK(policy.Active() == VsyncMode::On);
}

TEST_CASE("W04-014 twenty minimise and restore cycles resume on the first valid drawable")
{
	SuspendPolicy policy;
	FrameLoop loop;
	CpuSnapshot snapshot;
	const CpuSnapshot before = snapshot;
	uint32_t rebuilds = 0;

	for (int cycle = 0; cycle < 20; ++cycle) {
		INFO("cycle " << cycle);
		/* Presenting normally for a few frames. */
		for (int frame = 0; frame < 3; ++frame) loop.Tick(policy);

		/* Minimising reports both causes, as AppKit does. */
		CHECK(policy.Suspend(SuspendCause::Minimised));
		CHECK_FALSE(policy.Suspend(SuspendCause::ZeroDrawable));
		CHECK_FALSE(policy.MayPresent());
		CHECK(policy.NeedsTargetRebuild());

		/* While suspended the loop keeps ticking and submits nothing. */
		const uint64_t submissions_before = loop.submissions;
		for (int frame = 0; frame < 50; ++frame) loop.Tick(policy);
		CHECK(loop.submissions == submissions_before);

		/* Restoring clears the causes; the last one clearing resumes. */
		CHECK_FALSE(policy.Resume(SuspendCause::Minimised));
		CHECK(policy.Resume(SuspendCause::ZeroDrawable));
		CHECK(policy.MayPresent());
		if (policy.NeedsTargetRebuild()) {
			++rebuilds;
			policy.TargetsRebuilt();
		}
		CHECK_FALSE(policy.NeedsTargetRebuild());

		/* The first frame after resume submits. */
		const uint64_t after_resume = loop.submissions;
		loop.Tick(policy);
		CHECK(loop.submissions == after_resume + 1);
	}

	CHECK(policy.Suspensions() == 20);
	CHECK(policy.Resumes() == 20);
	CHECK(rebuilds == 20);
	CHECK(loop.skipped == 20 * 50);
	CHECK(loop.submissions == 20 * 4);
	/* Nothing in a suspension touched the simulation's own state. */
	CHECK(snapshot == before);
}

TEST_CASE("W04-014 presentation resumes only when the last cause clears")
{
	SuspendPolicy policy;
	CHECK(policy.MayPresent());

	CHECK(policy.Suspend(SuspendCause::DisplayAsleep));
	CHECK_FALSE(policy.Suspend(SuspendCause::Occluded));
	CHECK_FALSE(policy.Suspend(SuspendCause::ZeroDrawable));
	CHECK(policy.Causes().size() == 3);
	CHECK(policy.Describe() == "suspended: display-asleep occluded zero-drawable");

	CHECK_FALSE(policy.Resume(SuspendCause::Occluded));
	CHECK_FALSE(policy.MayPresent());
	CHECK_FALSE(policy.Resume(SuspendCause::DisplayAsleep));
	CHECK_FALSE(policy.MayPresent());
	CHECK(policy.Resume(SuspendCause::ZeroDrawable));
	CHECK(policy.MayPresent());
	CHECK(policy.Describe() == "presenting");
	CHECK(policy.Suspensions() == 1);
	CHECK(policy.Resumes() == 1);

	/* Clearing a cause that was never held changes nothing. */
	CHECK_FALSE(policy.Resume(SuspendCause::Minimised));
	CHECK(policy.Resumes() == 1);
	/* Suspending with None is not a suspension. */
	CHECK_FALSE(policy.Suspend(SuspendCause::None));
	CHECK(policy.MayPresent());
}

TEST_CASE("W04-014 a wholesale resume clears every cause at once")
{
	SuspendPolicy policy;
	policy.Suspend(SuspendCause::Minimised);
	policy.Suspend(SuspendCause::DisplayAsleep);
	CHECK(policy.ResumeAll());
	CHECK(policy.MayPresent());
	CHECK(policy.Resumes() == 1);
	CHECK_FALSE(policy.ResumeAll());

	/* Only the causes that invalidate a drawable ask for a rebuild. */
	SuspendPolicy occluded;
	occluded.Suspend(SuspendCause::Occluded);
	CHECK_FALSE(occluded.NeedsTargetRebuild());
	occluded.Resume(SuspendCause::Occluded);
	CHECK_FALSE(occluded.NeedsTargetRebuild());

	SuspendPolicy asleep;
	asleep.Suspend(SuspendCause::DisplayAsleep);
	CHECK_FALSE(asleep.NeedsTargetRebuild());

	SuspendPolicy zero;
	zero.Suspend(SuspendCause::ZeroDrawable);
	CHECK(zero.NeedsTargetRebuild());
}

TEST_CASE("W04-013 the active mode and suspension reach the diagnostics")
{
	VsyncPolicy vsync(false);
	SuspendPolicy suspend;
	const auto describe = [&] { return fmt::format("{}, {}", vsync.Describe(), suspend.Describe()); };

	World3D::BackendDiagnostics diagnostics;
	diagnostics.name = "OGRE-Next";
	diagnostics.api = "Metal";
	diagnostics.presentation = describe();
	CHECK(diagnostics.presentation == "on, presenting");

	vsync.Select(VsyncMode::Off);
	diagnostics.presentation = describe();
	CHECK(diagnostics.presentation == "off, presenting");

	vsync.Select(VsyncMode::Adaptive);
	suspend.Suspend(SuspendCause::Minimised);
	diagnostics.presentation = describe();
	CHECK(diagnostics.presentation == "on (requested adaptive, unsupported here), suspended: minimised");

	/* What the survey publishes is exactly what the policies describe, so a
	 * support dump names the mode actually in force rather than the request. */
	World3D::SetBackendDiagnostics(diagnostics);
	const auto published = World3D::GetBackendDiagnostics();
	REQUIRE(published.has_value());
	CHECK(published->presentation == diagnostics.presentation);
	World3D::ClearBackendDiagnostics();
}

TEST_CASE("W04-014 every suspend cause has a distinct, non-empty name")
{
	std::vector<std::string_view> names;
	for (SuspendCause cause : {SuspendCause::None, SuspendCause::ZeroDrawable, SuspendCause::Minimised, SuspendCause::DisplayAsleep, SuspendCause::Occluded}) {
		names.push_back(SuspendCauseName(cause));
		CHECK_FALSE(names.back().empty());
	}
	std::sort(names.begin(), names.end());
	CHECK(std::adjacent_find(names.begin(), names.end()) == names.end());
}
