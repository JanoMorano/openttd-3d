/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_recovery_ui.cpp Tests for the recovery dialogue (W33-015). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/recovery_ui.h"

#include <array>
#include <string>

#include "../safeguards.h"

using World3D::Backend::BuildRecoveryReport;
using World3D::Backend::CanTryAgain;
using World3D::Backend::DeviceRecoveryPolicy;
using World3D::Backend::Error;
using World3D::Backend::Failure;
using World3D::Backend::ErrorCategory;
using World3D::Backend::MentionsExternalRetrieval;
using World3D::Backend::MessageStringId;
using World3D::Backend::RECOVERY_CHOICES;
using World3D::Backend::RecoveryAction;
using World3D::Backend::RecoveryChoice;
using World3D::Backend::RecoveryChoiceName;
using World3D::Backend::RecoveryReport;
using World3D::Backend::RecoveryState;
using World3D::Backend::Status;
using World3D::Backend::ValidateRecoveryReport;

namespace {

constexpr std::array<ErrorCategory, 6> CATEGORIES{
	ErrorCategory::Unavailable, ErrorCategory::Unsupported, ErrorCategory::MissingResource,
	ErrorCategory::DeviceLost, ErrorCategory::InvalidData, ErrorCategory::Internal,
};

}

TEST_CASE("W33-015 every failure leaves the player a game to keep playing")
{
	for (ErrorCategory category : CATEGORIES) {
		const RecoveryReport report = BuildRecoveryReport("metal", Error(category, "the renderer did not start"));
		INFO(std::string(World3D::Backend::ErrorCategoryName(category)));

		REQUIRE(ValidateRecoveryReport(report));
		REQUIRE(report.Offers(RecoveryChoice::ContinueInClassic));
		REQUIRE(report.choices.front() == RecoveryChoice::ContinueInClassic); ///< And it is the first thing offered.
		REQUIRE(report.game_is_saveable);
		REQUIRE(report.active_backend == "classic");
		REQUIRE(report.attempted_backend == "metal");
	}
}

TEST_CASE("W33-015 the dialogue says what was tried, what is running, and why")
{
	const RecoveryReport report = BuildRecoveryReport("metal", Error(ErrorCategory::Unsupported, "this Mac has no Metal 3 device"));

	CHECK(report.message_string_id == MessageStringId(ErrorCategory::Unsupported));
	CHECK_FALSE(report.caption_string_id.empty());

	/* The driver's own wording is in the diagnostics, not in the dialogue. */
	CHECK(report.diagnostics.find("metal") != std::string::npos);
	CHECK(report.diagnostics.find("classic") != std::string::npos);
	CHECK(report.diagnostics.find("unsupported") != std::string::npos);
	CHECK(report.diagnostics.find("this Mac has no Metal 3 device") != std::string::npos);

	/* The message shown is a string identifier, so it can be translated. */
	CHECK(report.message_string_id.substr(0, 4) == "STR_");
}

TEST_CASE("W33-015 trying again is offered only where it could work")
{
	for (ErrorCategory category : CATEGORIES) {
		const RecoveryReport report = BuildRecoveryReport("metal", Error(category, "failure"));
		INFO(std::string(World3D::Backend::ErrorCategoryName(category)));
		REQUIRE(report.Offers(RecoveryChoice::TryAgain) == CanTryAgain(category));
	}

	/* A lost device often comes back; an unsupported one never will. */
	CHECK(CanTryAgain(ErrorCategory::DeviceLost));
	CHECK(CanTryAgain(ErrorCategory::Unavailable));
	CHECK_FALSE(CanTryAgain(ErrorCategory::Unsupported));
	CHECK_FALSE(CanTryAgain(ErrorCategory::InvalidData));
	CHECK_FALSE(CanTryAgain(ErrorCategory::Internal));
	CHECK_FALSE(CanTryAgain(ErrorCategory::MissingResource));
}

TEST_CASE("W33-015 the diagnostics can be copied and saved, and carry the cause chain")
{
	const Error root(ErrorCategory::MissingResource, "hlms shader 'PbsMetal' is not in the package");
	const Error wrapped(ErrorCategory::Unavailable, "the renderer could not be created", root);
	const RecoveryReport report = BuildRecoveryReport("metal", wrapped);

	CHECK(report.Offers(RecoveryChoice::CopyDiagnostics));
	CHECK(report.Offers(RecoveryChoice::SaveDiagnostics));

	/* Both levels of the chain are there, for whoever reads the report. */
	CHECK(report.diagnostics.find("could not be created") != std::string::npos);
	CHECK(report.diagnostics.find("PbsMetal") != std::string::npos);
	CHECK(report.diagnostics.find("missing-resource") != std::string::npos);
}

TEST_CASE("W33-015 nothing sends the player anywhere to fetch something")
{
	for (ErrorCategory category : CATEGORIES) {
		const RecoveryReport report = BuildRecoveryReport("metal", Error(category, "failure"));
		INFO(std::string(World3D::Backend::ErrorCategoryName(category)));
		REQUIRE_FALSE(MentionsExternalRetrieval(report));
	}

	/* And the rule has teeth: a report that did would be refused. */
	RecoveryReport helpful = BuildRecoveryReport("metal", Error(ErrorCategory::Unsupported, "no device"));
	helpful.diagnostics += "\nsee https://example.invalid/drivers for a fix";
	CHECK(MentionsExternalRetrieval(helpful));
	const Status status = ValidateRecoveryReport(helpful);
	REQUIRE_FALSE(status);
	CHECK(status.GetError().Message().find("fetch") != std::string::npos);

	/* Every choice the dialogue can offer is something local. */
	for (RecoveryChoice choice : RECOVERY_CHOICES) {
		const std::string name(RecoveryChoiceName(choice));
		INFO(name);
		REQUIRE(name.find("download") == std::string::npos);
		REQUIRE(name.find("update") == std::string::npos);
	}
}

TEST_CASE("W33-015 a report that would strand the player is refused")
{
	const RecoveryReport good = BuildRecoveryReport("metal", Error(ErrorCategory::Internal, "defect"));

	RecoveryReport nameless = good;
	nameless.attempted_backend.clear();
	CHECK_FALSE(ValidateRecoveryReport(nameless));

	RecoveryReport stranded = good;
	stranded.choices.clear();
	const Status no_classic = ValidateRecoveryReport(stranded);
	REQUIRE_FALSE(no_classic);
	CHECK(no_classic.GetError().Message().find("keep playing") != std::string::npos);

	RecoveryReport lost_game = good;
	lost_game.game_is_saveable = false;
	const Status unsaveable = ValidateRecoveryReport(lost_game);
	REQUIRE_FALSE(unsaveable);
	CHECK(unsaveable.GetError().Message().find("their game") != std::string::npos);

	RecoveryReport false_hope = good;
	false_hope.choices.push_back(RecoveryChoice::TryAgain); ///< Internal cannot be retried.
	const Status hopeless = ValidateRecoveryReport(false_hope);
	REQUIRE_FALSE(hopeless);
	CHECK(hopeless.GetError().Message().find("cannot help") != std::string::npos);
}

TEST_CASE("W33-015 a device loss recovers to classic with a report the dialogue accepts")
{
	/* The fixture the roadmap asks for, driven through the real policy. */
	DeviceRecoveryPolicy policy;
	const Error loss(ErrorCategory::DeviceLost, "the Metal device was lost");

	REQUIRE(policy.ReportLoss(loss) == RecoveryAction::StopSubmissions);
	REQUIRE(policy.SubmissionsStopped() == RecoveryAction::AttemptRecreate);
	REQUIRE(policy.AttemptCompleted(Failure(ErrorCategory::DeviceLost, "recreation failed")) == RecoveryAction::ReleasePointerCapture);
	REQUIRE(policy.PointerCaptureWasReleased() == RecoveryAction::SwitchToClassic);
	policy.ClassicTookOver();
	CHECK(policy.PointerCaptureReleased());
	CHECK(policy.Attempts() == 1);
	REQUIRE(policy.State() == RecoveryState::FellBackToClassic);
	CHECK_FALSE(policy.MaySubmit());

	const RecoveryReport report = BuildRecoveryReport("metal", loss);
	REQUIRE(ValidateRecoveryReport(report));
	CHECK(report.Offers(RecoveryChoice::TryAgain)); ///< A lost device may come back.
	CHECK(report.game_is_saveable);
}
