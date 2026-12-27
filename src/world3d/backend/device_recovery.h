/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file device_recovery.h One-shot recovery from device loss, then Classic (W04-016). */

#ifndef WORLD3D_BACKEND_DEVICE_RECOVERY_H
#define WORLD3D_BACKEND_DEVICE_RECOVERY_H

#include "result.h"

#include "../../core/format.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace World3D::Backend {

/** Where a lost device is in its one recovery attempt. */
enum class RecoveryState : uint8_t {
	Healthy, ///< No loss has been reported.
	Recovering, ///< The one recreation attempt is in flight.
	Recovered, ///< The attempt succeeded and the renderer is live again.
	FellBackToClassic, ///< The attempt failed; the 2D renderer has taken over.
};

/** Stable identifier of a recovery state. */
constexpr std::string_view RecoveryStateName(RecoveryState state)
{
	switch (state) {
		case RecoveryState::Healthy: return "healthy";
		case RecoveryState::Recovering: return "recovering";
		case RecoveryState::Recovered: return "recovered";
		case RecoveryState::FellBackToClassic: return "fell-back-to-classic";
	}
	return "healthy";
}

/** What the caller must do next, in the order it must do it. */
enum class RecoveryAction : uint8_t {
	None, ///< Nothing to do.
	StopSubmissions, ///< Stop submitting frames and release the device's resources.
	AttemptRecreate, ///< Make the one recreation attempt.
	ReleasePointerCapture, ///< Give the pointer back before anything is shown to the player.
	SwitchToClassic, ///< Hand presentation to the 2D renderer.
};

/** Stable identifier of an action. */
constexpr std::string_view RecoveryActionName(RecoveryAction action)
{
	switch (action) {
		case RecoveryAction::None: return "none";
		case RecoveryAction::StopSubmissions: return "stop-submissions";
		case RecoveryAction::AttemptRecreate: return "attempt-recreate";
		case RecoveryAction::ReleasePointerCapture: return "release-pointer-capture";
		case RecoveryAction::SwitchToClassic: return "switch-to-classic";
	}
	return "none";
}

/**
 * What happens after the GPU device or its swapchain is lost.
 *
 * The policy is deliberately narrow: stop submitting, release what the lost
 * device owned, try to recreate **exactly once**, and if that fails hand
 * presentation to Classic. One attempt, because a device that cannot be
 * recreated once will usually not be recreated on the tenth try either, and a
 * retry loop turns a recoverable session into a hung one.
 *
 * The simulation is never part of this. It keeps ticking through the loss, the
 * attempt and the fallback, so a player who loses the GPU loses the 3D view,
 * not the game.
 *
 * On the fallback path the pointer capture is released **before** anything is
 * shown, so the player can reach the message that is about to appear. The
 * wording of that message is W04-018.
 */
class DeviceRecoveryPolicy {
public:
	RecoveryState State() const { return this->state; }

	/** How many recreation attempts have been made; never more than one. */
	uint32_t Attempts() const { return this->attempts; }

	/** Whether the pointer capture has been released by this policy. */
	bool PointerCaptureReleased() const { return this->pointer_released; }

	/** Every step taken, in order, for the recovery log. */
	const std::vector<std::string> &Log() const { return this->messages; }

	/** Whether the renderer may submit frames right now. */
	bool MaySubmit() const { return this->state == RecoveryState::Healthy || this->state == RecoveryState::Recovered; }

	/**
	 * Reports a lost device. Returns the first action the caller must take.
	 * A second report while recovering changes nothing: the loss is already
	 * being handled, and a storm of them must not multiply the attempts.
	 */
	RecoveryAction ReportLoss(const Error &cause)
	{
		if (this->state == RecoveryState::Recovering || this->state == RecoveryState::FellBackToClassic) {
			this->messages.push_back(fmt::format("further loss ignored while {}", RecoveryStateName(this->state)));
			return RecoveryAction::None;
		}
		this->state = RecoveryState::Recovering;
		this->messages.push_back(fmt::format("device lost: {}", cause.DebugMessage()));
		this->messages.emplace_back(std::string(RecoveryActionName(RecoveryAction::StopSubmissions)));
		return RecoveryAction::StopSubmissions;
	}

	/** After submissions have stopped: the one attempt is now due. */
	RecoveryAction SubmissionsStopped()
	{
		if (this->state != RecoveryState::Recovering) return RecoveryAction::None;
		if (this->attempts > 0) return this->Fall("the one recreation attempt was already spent");
		this->messages.emplace_back(std::string(RecoveryActionName(RecoveryAction::AttemptRecreate)));
		return RecoveryAction::AttemptRecreate;
	}

	/**
	 * Records the outcome of the one attempt. On success the renderer is live
	 * again; on failure the caller releases the pointer and switches to
	 * Classic.
	 */
	RecoveryAction AttemptCompleted(const Status &outcome)
	{
		if (this->state != RecoveryState::Recovering) return RecoveryAction::None;
		++this->attempts;
		if (outcome.IsOk()) {
			this->state = RecoveryState::Recovered;
			this->messages.emplace_back("recreated");
			return RecoveryAction::None;
		}
		this->messages.push_back(fmt::format("recreation failed: {}", outcome.GetError().DebugMessage()));
		return this->Fall("");
	}

	/** Records that the pointer capture was released; Classic comes next. */
	RecoveryAction PointerCaptureWasReleased()
	{
		this->pointer_released = true;
		this->messages.emplace_back(std::string(RecoveryActionName(RecoveryAction::ReleasePointerCapture)));
		return RecoveryAction::SwitchToClassic;
	}

	/** Records that Classic has taken over. */
	void ClassicTookOver()
	{
		this->state = RecoveryState::FellBackToClassic;
		this->messages.emplace_back(std::string(RecoveryActionName(RecoveryAction::SwitchToClassic)));
	}

private:
	RecoveryAction Fall(const std::string &reason)
	{
		if (!reason.empty()) this->messages.push_back(reason);
		/* The pointer is released before anything is shown, so the player can
		 * act on the message that follows. */
		return RecoveryAction::ReleasePointerCapture;
	}

	RecoveryState state = RecoveryState::Healthy;
	uint32_t attempts = 0;
	bool pointer_released = false;
	std::vector<std::string> messages;
};

}

#endif /* WORLD3D_BACKEND_DEVICE_RECOVERY_H */
