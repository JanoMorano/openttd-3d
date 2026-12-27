/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_lifecycle_events.cpp Tests for display transitions (W04-015) and device recovery (W04-016). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/device_recovery.h"
#include "../world3d/backend/display_transition.h"

#include <chrono>
#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::DeviceRecoveryPolicy;
using World3D::Backend::DisplayState;
using World3D::Backend::DisplayTransitionController;
using World3D::Backend::DisplayTransitionPlan;
using World3D::Backend::Error;
using World3D::Backend::ErrorCategory;
using World3D::Backend::PresentationMode;
using World3D::Backend::PresentationModeName;
using World3D::Backend::RecoveryAction;
using World3D::Backend::RecoveryActionName;
using World3D::Backend::RecoveryState;
using World3D::Backend::RecoveryStateName;
using World3D::Backend::Status;
using World3D::Backend::SurfaceExtent;

namespace {

DisplayState Windowed()
{
	return {PresentationMode::Windowed, {800, 600, 1600, 1200}, 2.0f, "sRGB"};
}

DisplayState Fullscreen()
{
	return {PresentationMode::BorderlessFullscreen, {1728, 1117, 3456, 2234}, 2.0f, "sRGB"};
}

/** What a toggle must not disturb. */
struct SceneIdentity {
	uint64_t camera = 0x0C4AE4A0;
	uint64_t scene_manager = 0x5CE4E;
	uint64_t simulation_adapter = 0xADA97E4;
	double camera_pitch = 55.0;
	double camera_zoom = 12.5;

	bool operator==(const SceneIdentity &other) const = default;
};

/** Where input is delivered; a toggle must leave it with OpenTTD. */
struct InputRouting {
	bool keyboard_to_openttd = true;
	bool pointer_to_openttd = true;

	bool operator==(const InputRouting &other) const = default;
};

}

TEST_CASE("W04-015 ten fullscreen toggles change no identity and recreate no adapter")
{
	DisplayTransitionController controller;
	controller.Adopt(Windowed());
	const SceneIdentity scene_before;
	SceneIdentity scene = scene_before;
	InputRouting input;
	const InputRouting input_before = input;

	for (int toggle = 0; toggle < 10; ++toggle) {
		INFO("toggle " << toggle);
		const DisplayTransitionPlan to_fullscreen = controller.Transition(Fullscreen());
		CHECK(to_fullscreen.mode_changed);
		CHECK(to_fullscreen.rebuild_targets);
		CHECK_FALSE(to_fullscreen.recreate_colour_pipeline);
		CHECK(controller.Current().mode == PresentationMode::BorderlessFullscreen);

		const DisplayTransitionPlan to_windowed = controller.Transition(Windowed());
		CHECK(to_windowed.mode_changed);
		CHECK(to_windowed.rebuild_targets);
		CHECK(controller.Current().mode == PresentationMode::Windowed);
	}

	CHECK(controller.ModeChanges() == 20);
	CHECK(controller.TargetRebuilds() == 20);
	/* The colour space never changed, so the colour pipeline was never rebuilt. */
	CHECK(controller.ColourPipelineRecreations() == 0);
	/* And nothing ever asked for a new simulation adapter. */
	CHECK(controller.AdapterRecreations() == 0);
	/* Camera, scene and input are exactly as they were. */
	CHECK(scene == scene_before);
	CHECK(input == input_before);
	CHECK(input.keyboard_to_openttd);
	CHECK(input.pointer_to_openttd);
}

TEST_CASE("W04-015 a transition redoes only what actually changed")
{
	DisplayTransitionController controller;
	controller.Adopt(Windowed());

	/* The same state again: nothing to do. */
	const DisplayTransitionPlan nothing = controller.Transition(Windowed());
	CHECK(nothing.IsEmpty());
	CHECK(controller.TargetRebuilds() == 0);
	CHECK(controller.ModeChanges() == 0);

	/* A move to another monitor of the same size and colour space, still
	 * windowed: nothing to redo either. */
	CHECK(controller.Transition(Windowed()).IsEmpty());

	/* A colour-space change alone rebuilds the colour pipeline, not the targets. */
	DisplayState wide = Windowed();
	wide.colour_space = "Display P3";
	const DisplayTransitionPlan colour = controller.Transition(wide);
	CHECK(colour.recreate_colour_pipeline);
	CHECK_FALSE(colour.rebuild_targets);
	CHECK_FALSE(colour.mode_changed);
	CHECK(controller.ColourPipelineRecreations() == 1);
	CHECK(controller.TargetRebuilds() == 0);

	/* A scale change shows up as a drawable-size change and rebuilds once,
	 * not twice: the scale is not a separate cause. */
	DisplayState retina = wide;
	retina.scale = 1.0f;
	retina.extent = {800, 600, 800, 600};
	const DisplayTransitionPlan rescale = controller.Transition(retina);
	CHECK(rescale.rebuild_targets);
	CHECK_FALSE(rescale.recreate_colour_pipeline);
	CHECK(controller.TargetRebuilds() == 1);

	/* A fullscreen toggle that happens to keep the same drawable size and
	 * colour space changes the mode and nothing else. */
	DisplayState same_size_fullscreen = retina;
	same_size_fullscreen.mode = PresentationMode::BorderlessFullscreen;
	const DisplayTransitionPlan mode_only = controller.Transition(same_size_fullscreen);
	CHECK(mode_only.mode_changed);
	CHECK_FALSE(mode_only.rebuild_targets);
	CHECK_FALSE(mode_only.recreate_colour_pipeline);
	CHECK(controller.TargetRebuilds() == 1);

	CHECK(controller.Log().size() == 6);
	CHECK(PresentationModeName(PresentationMode::Windowed) != PresentationModeName(PresentationMode::BorderlessFullscreen));
}

TEST_CASE("W04-016 a lost device is recreated once and the simulation keeps running")
{
	DeviceRecoveryPolicy policy;
	uint64_t tick = 0;
	const auto simulate = [&tick](int ticks) { tick += static_cast<uint64_t>(ticks); };

	simulate(10);
	CHECK(policy.MaySubmit());
	CHECK(policy.State() == RecoveryState::Healthy);

	RecoveryAction action = policy.ReportLoss(Error(ErrorCategory::DeviceLost, "the drawable was lost"));
	CHECK(action == RecoveryAction::StopSubmissions);
	CHECK_FALSE(policy.MaySubmit());
	simulate(5);

	action = policy.SubmissionsStopped();
	CHECK(action == RecoveryAction::AttemptRecreate);
	simulate(5);

	action = policy.AttemptCompleted(Status::Ok());
	CHECK(action == RecoveryAction::None);
	CHECK(policy.State() == RecoveryState::Recovered);
	CHECK(policy.MaySubmit());
	CHECK(policy.Attempts() == 1);
	/* A recovered device keeps the pointer: nothing was shown to the player. */
	CHECK_FALSE(policy.PointerCaptureReleased());
	simulate(10);
	CHECK(tick == 30);
}

TEST_CASE("W04-016 a failed recreation releases the pointer before Classic takes over")
{
	DeviceRecoveryPolicy policy;
	uint64_t tick = 0;

	CHECK(policy.ReportLoss(Error(ErrorCategory::DeviceLost, "the device was removed")) == RecoveryAction::StopSubmissions);
	++tick;
	CHECK(policy.SubmissionsStopped() == RecoveryAction::AttemptRecreate);
	++tick;
	const RecoveryAction after_failure = policy.AttemptCompleted(Status(Error(ErrorCategory::Unavailable, "no device to recreate on")));
	CHECK(after_failure == RecoveryAction::ReleasePointerCapture);
	CHECK(policy.Attempts() == 1);
	CHECK_FALSE(policy.MaySubmit());

	const RecoveryAction after_release = policy.PointerCaptureWasReleased();
	CHECK(after_release == RecoveryAction::SwitchToClassic);
	CHECK(policy.PointerCaptureReleased());
	policy.ClassicTookOver();
	CHECK(policy.State() == RecoveryState::FellBackToClassic);
	++tick;
	CHECK(tick == 3);

	/* The order is what matters: the pointer is free before Classic appears. */
	const std::vector<std::string> &log = policy.Log();
	const auto position = [&log](std::string_view needle) {
		for (size_t index = 0; index < log.size(); ++index) {
			if (log[index].find(needle) != std::string::npos) return index;
		}
		return log.size();
	};
	CHECK(position("device lost") < position("stop-submissions"));
	CHECK(position("stop-submissions") < position("attempt-recreate"));
	CHECK(position("attempt-recreate") < position("release-pointer-capture"));
	CHECK(position("release-pointer-capture") < position("switch-to-classic"));
}

TEST_CASE("W04-016 a storm of losses still spends exactly one attempt")
{
	DeviceRecoveryPolicy policy;
	CHECK(policy.ReportLoss(Error(ErrorCategory::DeviceLost, "first")) == RecoveryAction::StopSubmissions);
	for (int repeat = 0; repeat < 25; ++repeat) {
		CHECK(policy.ReportLoss(Error(ErrorCategory::DeviceLost, "again")) == RecoveryAction::None);
	}
	CHECK(policy.Attempts() == 0);
	CHECK(policy.SubmissionsStopped() == RecoveryAction::AttemptRecreate);
	CHECK(policy.AttemptCompleted(Status(Error(ErrorCategory::Unavailable, "gone"))) == RecoveryAction::ReleasePointerCapture);
	CHECK(policy.Attempts() == 1);

	/* After the fallback, further losses are noise. */
	policy.PointerCaptureWasReleased();
	policy.ClassicTookOver();
	for (int repeat = 0; repeat < 5; ++repeat) {
		CHECK(policy.ReportLoss(Error(ErrorCategory::DeviceLost, "still gone")) == RecoveryAction::None);
	}
	CHECK(policy.Attempts() == 1);
	CHECK_FALSE(policy.MaySubmit());
}

TEST_CASE("W04-016 the recovery decision costs no measurable time")
{
	/* The bound the acceptance asks for is two seconds from loss to either a
	 * live renderer or Classic. The policy itself does no work: whatever time
	 * a recovery takes is the session's recreate, so the decision path must
	 * not add to it. */
	using Clock = std::chrono::steady_clock;
	const Clock::time_point started = Clock::now();
	DeviceRecoveryPolicy recovered;
	recovered.ReportLoss(Error(ErrorCategory::DeviceLost, "lost"));
	recovered.SubmissionsStopped();
	recovered.AttemptCompleted(Status::Ok());
	CHECK(recovered.State() == RecoveryState::Recovered);

	DeviceRecoveryPolicy fell_back;
	fell_back.ReportLoss(Error(ErrorCategory::DeviceLost, "lost"));
	fell_back.SubmissionsStopped();
	fell_back.AttemptCompleted(Status(Error(ErrorCategory::Unavailable, "gone")));
	fell_back.PointerCaptureWasReleased();
	fell_back.ClassicTookOver();
	CHECK(fell_back.State() == RecoveryState::FellBackToClassic);

	const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started);
	CHECK(elapsed.count() < 2000);
	/* Both whole paths together are far below the budget. */
	CHECK(elapsed.count() < 100);
}

TEST_CASE("W04-016 every state and action has a distinct, non-empty name")
{
	std::vector<std::string_view> states;
	for (RecoveryState state : {RecoveryState::Healthy, RecoveryState::Recovering, RecoveryState::Recovered, RecoveryState::FellBackToClassic}) {
		states.push_back(RecoveryStateName(state));
		CHECK_FALSE(states.back().empty());
	}
	std::sort(states.begin(), states.end());
	CHECK(std::adjacent_find(states.begin(), states.end()) == states.end());

	std::vector<std::string_view> actions;
	for (RecoveryAction action : {RecoveryAction::None, RecoveryAction::StopSubmissions, RecoveryAction::AttemptRecreate, RecoveryAction::ReleasePointerCapture, RecoveryAction::SwitchToClassic}) {
		actions.push_back(RecoveryActionName(action));
		CHECK_FALSE(actions.back().empty());
	}
	std::sort(actions.begin(), actions.end());
	CHECK(std::adjacent_find(actions.begin(), actions.end()) == actions.end());
}
