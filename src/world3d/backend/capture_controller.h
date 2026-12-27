/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file capture_controller.h Who owns the pointer while a drag runs (W05-013). */

#ifndef WORLD3D_BACKEND_CAPTURE_CONTROLLER_H
#define WORLD3D_BACKEND_CAPTURE_CONTROLLER_H

#include "result.h"

#include "../../core/format.hpp"

#include <cstdint>
#include <string>
#include <string_view>

namespace World3D::Backend {

/**
 * Who the pointer belongs to while a drag runs.
 *
 * A capture exists because a drag has to keep receiving events after the
 * pointer has left the thing it started on: a scrollbar being dragged past the
 * window's edge, a camera pan crossing a toolbar, a construction drag over a
 * dropdown. Without one, W05-012's routing would hand the events to whatever is
 * under the pointer now, and the drag would break the moment it moved.
 */
enum class CaptureOwner : uint8_t {
	None, ///< Nobody; W05-012's ordinary routing applies.
	Gui, ///< A window: a scrollbar, a slider, a window being dragged.
	Camera, ///< A camera pan or rotate.
	WorldTool, ///< A construction drag in the world.
};

/** Stable identifier of an owner. */
constexpr std::string_view CaptureOwnerName(CaptureOwner owner)
{
	switch (owner) {
		case CaptureOwner::None: return "none";
		case CaptureOwner::Gui: return "gui";
		case CaptureOwner::Camera: return "camera";
		case CaptureOwner::WorldTool: return "world-tool";
	}
	return "none";
}

/** Why a capture ended. */
enum class CaptureRelease : uint8_t {
	Finished, ///< The drag ended normally: the button came up.
	Escape, ///< The player pressed Escape.
	FocusLost, ///< The window lost focus, or the display changed under us.
	ModeExit, ///< World3D was switched off, or the game was left.
};

/** Stable identifier of a release. */
constexpr std::string_view CaptureReleaseName(CaptureRelease release)
{
	switch (release) {
		case CaptureRelease::Finished: return "finished";
		case CaptureRelease::Escape: return "escape";
		case CaptureRelease::FocusLost: return "focus-lost";
		case CaptureRelease::ModeExit: return "mode-exit";
	}
	return "finished";
}

/** Whether a reason ends a capture whatever the owner thinks. */
constexpr bool IsForcedRelease(CaptureRelease release) { return release != CaptureRelease::Finished; }

/**
 * The one owner of the pointer.
 *
 * There is exactly one, and it changes only through this class. A second
 * claimant is refused rather than queued: two things dragging the same pointer
 * is not a situation to arbitrate later, it is a defect in the caller, and the
 * refusal names both sides so the log says which.
 *
 * Escape, focus loss and leaving the mode end a capture whoever holds it. Those
 * are not requests from the owner; they are the world changing under it, and an
 * owner that could refuse them would leave the pointer captured by something
 * that is no longer there.
 */
class PointerCaptureController {
public:
	/** Who holds the pointer. */
	CaptureOwner Owner() const { return this->owner; }
	bool IsHeld() const { return this->owner != CaptureOwner::None; }

	/** Whether @p owner may take the pointer right now. */
	bool CanAcquire(CaptureOwner candidate) const
	{
		return candidate != CaptureOwner::None && this->owner == CaptureOwner::None;
	}

	/** Gives the pointer to @p candidate, or says why it cannot have it. */
	Status Acquire(CaptureOwner candidate)
	{
		if (candidate == CaptureOwner::None) {
			return Failure(ErrorCategory::InvalidData, "nobody is not an owner; release the capture instead");
		}
		if (this->owner != CaptureOwner::None) {
			++this->rejected;
			return Failure(ErrorCategory::Internal, fmt::format("the {} cannot capture the pointer while the {} holds it", CaptureOwnerName(candidate), CaptureOwnerName(this->owner)));
		}
		this->owner = candidate;
		++this->acquired;
		return Status::Ok();
	}

	/**
	 * Ends @p claimant's capture for @p reason. Only the owner may end its own
	 * capture normally; a forced reason ends whatever is held.
	 */
	Status Release(CaptureOwner claimant, CaptureRelease reason)
	{
		if (this->owner == CaptureOwner::None) {
			++this->rejected;
			return Failure(ErrorCategory::Internal, fmt::format("the {} released a pointer nobody was holding", CaptureOwnerName(claimant)));
		}
		if (!IsForcedRelease(reason) && claimant != this->owner) {
			++this->rejected;
			return Failure(ErrorCategory::Internal, fmt::format("the {} cannot release a capture the {} holds", CaptureOwnerName(claimant), CaptureOwnerName(this->owner)));
		}
		this->owner = CaptureOwner::None;
		++this->released;
		if (IsForcedRelease(reason)) ++this->forced;
		this->last_release = reason;
		return Status::Ok();
	}

	/**
	 * Ends whatever capture is held, for a reason outside the owner's control.
	 * Doing this when nothing is held is not an error: the point is the state
	 * afterwards, and it is already the state asked for.
	 */
	void ForceRelease(CaptureRelease reason)
	{
		if (!this->IsHeld()) return;
		this->owner = CaptureOwner::None;
		++this->released;
		++this->forced;
		this->last_release = reason;
	}

	/** The three ways the world ends a capture without asking. */
	void Escape() { this->ForceRelease(CaptureRelease::Escape); }
	void FocusLost() { this->ForceRelease(CaptureRelease::FocusLost); }
	void ModeExited() { this->ForceRelease(CaptureRelease::ModeExit); }

	uint64_t Acquired() const { return this->acquired; }
	uint64_t Released() const { return this->released; }
	uint64_t Forced() const { return this->forced; }
	uint64_t Rejected() const { return this->rejected; }
	CaptureRelease LastRelease() const { return this->last_release; }

	/** Whether the state is one the machine admits. */
	bool IsConsistent() const
	{
		if (this->released > this->acquired) return false;
		if (this->forced > this->released) return false;
		const bool held = this->owner != CaptureOwner::None;
		return held == (this->acquired - this->released == 1);
	}

	/** One line for a support dump. */
	std::string Describe() const
	{
		return fmt::format("pointer held by {}: {} acquired, {} released ({} forced), {} rejected, last release {}",
			CaptureOwnerName(this->owner), this->acquired, this->released, this->forced, this->rejected, CaptureReleaseName(this->last_release));
	}

private:
	CaptureOwner owner = CaptureOwner::None;
	uint64_t acquired = 0;
	uint64_t released = 0;
	uint64_t forced = 0;
	uint64_t rejected = 0;
	CaptureRelease last_release = CaptureRelease::Finished;
};

}

#endif /* WORLD3D_BACKEND_CAPTURE_CONTROLLER_H */
