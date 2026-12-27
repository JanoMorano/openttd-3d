/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file presentation_policy.h Vsync selection (W04-013) and suspend/resume (W04-014) for the World3D backend. */

#ifndef WORLD3D_BACKEND_PRESENTATION_POLICY_H
#define WORLD3D_BACKEND_PRESENTATION_POLICY_H

#include "backend.h"
#include "config.h"

#include "../../core/format.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace World3D::Backend {

/**
 * Which vsync mode is actually in force, and what the caller should be told
 * about it. A request that the platform cannot serve falls back rather than
 * failing: pacing is a preference, not a correctness requirement.
 */
class VsyncPolicy {
public:
	/** Whether this build's platform can pace adaptively at all. */
	explicit VsyncPolicy(bool adaptive_supported = true) : adaptive_supported(adaptive_supported) {}

	/** The mode the backend is presenting with right now. */
	VsyncMode Active() const { return this->active; }

	/** The mode the caller last asked for, which may differ after a fallback. */
	VsyncMode Requested() const { return this->requested; }

	/** Whether the active mode came from a fallback rather than the request. */
	bool FellBack() const { return this->active != this->requested; }

	/** How many times a fallback has been reported to the log. */
	uint32_t FallbackReports() const { return this->fallback_reports; }

	/** Every line this policy has produced for the log, in order. */
	const std::vector<std::string> &Log() const { return this->messages; }

	/** What diagnostics should show: the active mode, and the request behind it. */
	std::string Describe() const
	{
		if (!this->FellBack()) return std::string(VsyncModeName(this->active));
		return fmt::format("{} (requested {}, unsupported here)", VsyncModeName(this->active), VsyncModeName(this->requested));
	}

	/**
	 * Selects @p mode. Returns whether the active mode changed, so the caller
	 * knows whether to touch the device at the next frame boundary.
	 *
	 * An adaptive request on a platform without adaptive pacing falls back to
	 * On, and says so in the log exactly once per process: a setting a player
	 * leaves alone must not fill the log, and a player who changes it back and
	 * forth has already been told.
	 */
	bool Select(VsyncMode mode)
	{
		this->requested = mode;
		const VsyncMode resolved = (mode == VsyncMode::Adaptive && !this->adaptive_supported) ? VsyncMode::On : mode;
		if (resolved != mode && !this->fallback_reported) {
			this->fallback_reported = true;
			++this->fallback_reports;
			this->messages.push_back(fmt::format("adaptive vsync is not available here; using {} instead", VsyncModeName(resolved)));
		}
		if (resolved == this->active && this->selected_once) return false;
		this->active = resolved;
		this->selected_once = true;
		this->messages.push_back(fmt::format("vsync {}", this->Describe()));
		return true;
	}

	/**
	 * The interval a presentation should wait for, in display refreshes: 0
	 * presents immediately, 1 waits for the next refresh. Adaptive waits like
	 * On but is allowed to tear on a late frame, which is the presenting
	 * layer's business, not this policy's.
	 */
	uint32_t PresentInterval() const { return this->active == VsyncMode::Off ? 0u : 1u; }

private:
	bool adaptive_supported = true;
	VsyncMode requested = VsyncMode::On;
	VsyncMode active = VsyncMode::On;
	bool selected_once = false;
	bool fallback_reported = false;
	uint32_t fallback_reports = 0;
	std::vector<std::string> messages;
};

/** Why presentation is stopped, or that it is not. */
enum class SuspendCause : uint8_t {
	None, ///< Presenting normally.
	ZeroDrawable, ///< The surface has no area: minimised, hidden or zero-sized.
	Minimised, ///< The window is minimised, reported as such by the platform.
	DisplayAsleep, ///< The display went to sleep.
	Occluded, ///< The window is fully covered, so presenting would be wasted work.
};

/** Stable identifier of a cause, for logs and diagnostics. */
constexpr std::string_view SuspendCauseName(SuspendCause cause)
{
	switch (cause) {
		case SuspendCause::None: return "none";
		case SuspendCause::ZeroDrawable: return "zero-drawable";
		case SuspendCause::Minimised: return "minimised";
		case SuspendCause::DisplayAsleep: return "display-asleep";
		case SuspendCause::Occluded: return "occluded";
	}
	return "none";
}

/**
 * When the renderer may submit a frame. Several causes can hold presentation
 * down at once — a minimised window is also a zero drawable — so the machine
 * counts them rather than toggling a flag: presentation resumes when the last
 * of them clears, and never before.
 *
 * Suspension stops submission only. The simulation keeps running and its CPU
 * snapshots are untouched, because a minimised game is still a game; nothing
 * here frees or rebuilds them.
 */
class SuspendPolicy {
public:
	/** Whether a frame may be submitted right now. */
	bool MayPresent() const { return this->causes.empty(); }

	/** The causes currently holding presentation down, in the order they arrived. */
	const std::vector<SuspendCause> &Causes() const { return this->causes; }

	/** How many times presentation has been suspended and resumed. */
	uint32_t Suspensions() const { return this->suspensions; }
	uint32_t Resumes() const { return this->resumes; }

	/** Whether the targets need rebuilding before the next frame. */
	bool NeedsTargetRebuild() const { return this->needs_rebuild; }

	/**
	 * Records that @p cause now holds presentation down. Returns whether this
	 * was the transition into suspension.
	 */
	bool Suspend(SuspendCause cause)
	{
		if (cause == SuspendCause::None) return false;
		for (SuspendCause held : this->causes) if (held == cause) return false;
		const bool was_presenting = this->causes.empty();
		this->causes.push_back(cause);
		if (was_presenting) ++this->suspensions;
		/* A drawable that went away is not the one that comes back. */
		if (cause == SuspendCause::ZeroDrawable || cause == SuspendCause::Minimised) this->needs_rebuild = true;
		return was_presenting;
	}

	/**
	 * Records that @p cause no longer holds presentation down. Returns whether
	 * this was the transition back to presenting, which is the moment the
	 * caller rebuilds whatever the suspension invalidated.
	 */
	bool Resume(SuspendCause cause)
	{
		for (size_t index = 0; index < this->causes.size(); ++index) {
			if (this->causes[index] != cause) continue;
			this->causes.erase(this->causes.begin() + static_cast<long>(index));
			if (!this->causes.empty()) return false;
			++this->resumes;
			return true;
		}
		return false;
	}

	/** Clears every cause at once, e.g. when the surface is replaced wholesale. */
	bool ResumeAll()
	{
		if (this->causes.empty()) return false;
		this->causes.clear();
		++this->resumes;
		return true;
	}

	/** Records that the caller has rebuilt what the suspension invalidated. */
	void TargetsRebuilt() { this->needs_rebuild = false; }

	/** What diagnostics should show. */
	std::string Describe() const
	{
		if (this->causes.empty()) return "presenting";
		std::string text = "suspended:";
		for (SuspendCause cause : this->causes) {
			text += ' ';
			text += SuspendCauseName(cause);
		}
		return text;
	}

private:
	std::vector<SuspendCause> causes;
	uint32_t suspensions = 0;
	uint32_t resumes = 0;
	bool needs_rebuild = false;
};

}

#endif /* WORLD3D_BACKEND_PRESENTATION_POLICY_H */
