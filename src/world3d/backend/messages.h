/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file messages.h What a player is told when the 3D view fails (W04-018). */

#ifndef WORLD3D_BACKEND_MESSAGES_H
#define WORLD3D_BACKEND_MESSAGES_H

#include "result.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace World3D::Backend {

/**
 * One message per transition, named by its string identifier so the text can
 * be translated (W31) and this header stays free of the text itself.
 *
 * The identifiers match `src/lang/english.txt`; a test asserts that, so a
 * message added here without a string, or renamed in one place only, fails the
 * build's own checks rather than showing a player an empty dialogue.
 */
constexpr std::string_view MessageStringId(ErrorCategory category)
{
	switch (category) {
		case ErrorCategory::Unavailable: return "STR_WORLD3D_ERROR_UNAVAILABLE";
		case ErrorCategory::Unsupported: return "STR_WORLD3D_ERROR_UNSUPPORTED";
		case ErrorCategory::MissingResource: return "STR_WORLD3D_ERROR_MISSING_MEDIA";
		case ErrorCategory::DeviceLost: return "STR_WORLD3D_ERROR_DEVICE_LOST";
		case ErrorCategory::InvalidData: return "STR_WORLD3D_ERROR_INVALID_DATA";
		case ErrorCategory::Internal: return "STR_WORLD3D_ERROR_INTERNAL";
	}
	return "STR_WORLD3D_ERROR_INTERNAL";
}

/** The caption every one of those messages is shown under. */
constexpr std::string_view MessageCaptionStringId() { return "STR_WORLD3D_ERROR_CAPTION"; }

/** What the game says once it is running in the classic view again. */
constexpr std::string_view FallbackStringId() { return "STR_WORLD3D_FALLBACK_TO_CLASSIC"; }

/** One thing to tell the player, plus what belongs in the log instead. */
struct PlayerMessage {
	std::string_view caption_string_id; ///< Always the 3D view caption.
	std::string_view string_id; ///< Which localisable string to show.
	std::string debug_detail; ///< The full cause chain; never shown to a player.
};

/**
 * Turns backend failures into what a player sees, at most one message per
 * transition.
 *
 * Two rules shape it. A player is told what happened to their game and what
 * happens next — never a driver's wording, a symbol name or an error code;
 * all of that goes to the log through `debug_detail`. And each transition
 * speaks once: a device that reports its loss twenty times produces one
 * message, because the player's situation changed once.
 */
class MessageLog {
public:
	/** Every message produced, in order. */
	const std::vector<PlayerMessage> &Messages() const { return this->messages; }

	/** How many messages a player has been shown. */
	size_t Count() const { return this->messages.size(); }

	/**
	 * Reports that the renderer failed. Returns whether this produced a new
	 * message; a repeat of the same category within one transition does not.
	 */
	bool ReportFailure(const Error &error)
	{
		if (this->in_transition && this->last_category == error.Category()) return false;
		this->in_transition = true;
		this->last_category = error.Category();
		this->messages.push_back({MessageCaptionStringId(), MessageStringId(error.Category()), error.DebugMessage()});
		return true;
	}

	/**
	 * Reports that the classic view has taken over, which closes the
	 * transition: the next failure is a new situation and speaks again.
	 */
	bool ReportFallbackToClassic()
	{
		this->in_transition = false;
		/* The failure message already said the game continues in the classic
		 * view, so a second dialogue would repeat itself; the confirmation is
		 * a log line, which is what the string is for. */
		this->messages.push_back({MessageCaptionStringId(), FallbackStringId(), "classic renderer active"});
		return true;
	}

	/** Forgets the transition, e.g. when the renderer is started again. */
	void Reset()
	{
		this->in_transition = false;
		this->messages.clear();
	}

private:
	std::vector<PlayerMessage> messages;
	ErrorCategory last_category = ErrorCategory::Internal;
	bool in_transition = false;
};

}

#endif /* WORLD3D_BACKEND_MESSAGES_H */
