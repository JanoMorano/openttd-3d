/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file recovery_ui.h What the player is shown when the renderer will not start (W33-015). */

#ifndef WORLD3D_BACKEND_RECOVERY_UI_H
#define WORLD3D_BACKEND_RECOVERY_UI_H

#include "device_recovery.h"
#include "messages.h"
#include "result.h"

#include "../../core/format.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace World3D::Backend {

/** Something the player may do from the recovery dialogue. */
enum class RecoveryChoice : uint8_t {
	ContinueInClassic, ///< Keep playing, in the classic view. Always offered.
	TryAgain, ///< Attempt the same backend once more.
	CopyDiagnostics, ///< Put the report on the clipboard.
	SaveDiagnostics, ///< Write the report next to the save games.
};

/** Every choice, so a test cannot miss one. */
inline constexpr std::array<RecoveryChoice, 4> RECOVERY_CHOICES = {
	RecoveryChoice::ContinueInClassic, RecoveryChoice::TryAgain,
	RecoveryChoice::CopyDiagnostics, RecoveryChoice::SaveDiagnostics,
};

/** Stable identifier of a choice. */
constexpr std::string_view RecoveryChoiceName(RecoveryChoice choice)
{
	switch (choice) {
		case RecoveryChoice::ContinueInClassic: return "continue-in-classic";
		case RecoveryChoice::TryAgain: return "try-again";
		case RecoveryChoice::CopyDiagnostics: return "copy-diagnostics";
		case RecoveryChoice::SaveDiagnostics: return "save-diagnostics";
	}
	return "continue-in-classic";
}

/**
 * Whether trying the same backend again could plausibly work.
 *
 * A lost device often comes back — the driver restarted, the display woke up —
 * so the player is offered the attempt. A backend the machine does not support,
 * or data that failed validation, will fail the same way every time; offering
 * to try again there is offering false hope, and a player who takes it twice
 * learns the dialogue is lying.
 */
constexpr bool CanTryAgain(ErrorCategory category)
{
	return category == ErrorCategory::DeviceLost || category == ErrorCategory::Unavailable;
}

/**
 * What the player is shown when the renderer could not start, or could not
 * continue.
 *
 * Three rules shape it.
 *
 * **The game survives.** Continuing in the classic view is offered in every
 * case, and the simulation is never part of a renderer's failure: a player who
 * loses the GPU loses the 3D view, not the game they have been playing for two
 * hours. `game_is_saveable` is asserted, not hoped for.
 *
 * **The player is told what happened, not what went wrong internally.** The
 * message is a localisable string identifier from W04-018; the driver's own
 * wording, the symbol names and the cause chain go into the diagnostics, which
 * are shown only if asked for.
 *
 * **Nothing is downloaded.** A renderer that will not start is not a reason to
 * fetch anything: no driver, no asset, no "fix" from anywhere. The diagnostics
 * carry no address and the choices offer no retrieval, and the test looks for
 * both.
 */
struct RecoveryReport {
	std::string attempted_backend; ///< What was tried, by name.
	std::string active_backend; ///< What is running now — classic, after a failure.
	ErrorCategory category = ErrorCategory::Internal;
	std::string_view caption_string_id;
	std::string_view message_string_id;
	std::string diagnostics; ///< For the log, the clipboard or a file; never the dialogue's body.
	std::vector<RecoveryChoice> choices;
	bool game_is_saveable = true;

	/** Whether @p choice is offered. */
	bool Offers(RecoveryChoice choice) const
	{
		for (RecoveryChoice offered : this->choices) {
			if (offered == choice) return true;
		}
		return false;
	}
};

/**
 * Builds the report for a backend that failed to start or to continue.
 *
 * @param attempted The backend that was tried, by name.
 * @param error What went wrong.
 * @param classic_name What is presenting now.
 */
inline RecoveryReport BuildRecoveryReport(std::string_view attempted, const Error &error, std::string_view classic_name = "classic")
{
	RecoveryReport report;
	report.attempted_backend = std::string(attempted);
	report.active_backend = std::string(classic_name);
	report.category = error.Category();
	report.caption_string_id = MessageCaptionStringId();
	report.message_string_id = MessageStringId(error.Category());
	report.diagnostics = fmt::format("world3d backend '{}' failed; now presenting with '{}'\ncategory: {}\ndetail: {}",
		report.attempted_backend, report.active_backend, ErrorCategoryName(error.Category()), error.DebugMessage());

	/* Always first, always present: the game continues. */
	report.choices.push_back(RecoveryChoice::ContinueInClassic);
	if (CanTryAgain(error.Category())) report.choices.push_back(RecoveryChoice::TryAgain);
	report.choices.push_back(RecoveryChoice::CopyDiagnostics);
	report.choices.push_back(RecoveryChoice::SaveDiagnostics);

	report.game_is_saveable = true;
	return report;
}

/**
 * Whether @p report would send the player anywhere to fetch something.
 *
 * It is a rule with a test rather than a comment because it is the kind of
 * helpfulness that gets added later: a link to a driver page, an offer to
 * download a shader cache. A game that cannot draw is not a reason to open a
 * network connection the player did not ask for.
 */
inline bool MentionsExternalRetrieval(const RecoveryReport &report)
{
	static constexpr std::array<std::string_view, 6> FORBIDDEN = {"http://", "https://", "ftp://", "download", "installer", "www."};
	for (std::string_view needle : FORBIDDEN) {
		if (report.diagnostics.find(needle) != std::string::npos) return true;
	}
	return false;
}

/** Whether @p report is one the dialogue may show. */
inline Status ValidateRecoveryReport(const RecoveryReport &report)
{
	if (report.attempted_backend.empty()) return Failure(ErrorCategory::InvalidData, "the report must name the backend that was tried");
	if (report.active_backend.empty()) return Failure(ErrorCategory::InvalidData, "the report must name what is presenting now");
	if (!report.Offers(RecoveryChoice::ContinueInClassic)) return Failure(ErrorCategory::Internal, "the player must always be able to keep playing in the classic view");
	if (!report.game_is_saveable) return Failure(ErrorCategory::Internal, "a renderer failure must not cost the player their game");
	if (report.message_string_id.empty()) return Failure(ErrorCategory::InvalidData, "the dialogue needs a localisable message");
	if (MentionsExternalRetrieval(report)) return Failure(ErrorCategory::Internal, "the recovery dialogue must not send the player to fetch anything");
	if (report.Offers(RecoveryChoice::TryAgain) && !CanTryAgain(report.category)) {
		return Failure(ErrorCategory::Internal, fmt::format("trying again cannot help a {} failure and must not be offered", ErrorCategoryName(report.category)));
	}
	return Status::Ok();
}

}

#endif /* WORLD3D_BACKEND_RECOVERY_UI_H */
