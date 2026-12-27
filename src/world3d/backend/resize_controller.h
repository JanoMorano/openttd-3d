/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file resize_controller.h Coalesced resize and HiDPI lifecycle for the World3D backend (W04-012). */

#ifndef WORLD3D_BACKEND_RESIZE_CONTROLLER_H
#define WORLD3D_BACKEND_RESIZE_CONTROLLER_H

#include "backend.h"

#include <cstdint>
#include <optional>
#include <string_view>

namespace World3D::Backend {

/** What the controller decided to do with a reported size. */
enum class ResizeDecision : uint8_t {
	Ignored, ///< Nothing to do: the same size the backend already has.
	Suspend, ///< The drawable has no area; stop presenting instead of rebuilding.
	Pending, ///< A new size was accepted and is waiting for the frame boundary.
	Rebuild, ///< The pending size is now due; rebuild the size-dependent targets.
};

/** Stable identifier of a decision, for logs and diagnostics. */
constexpr std::string_view ResizeDecisionName(ResizeDecision decision)
{
	switch (decision) {
		case ResizeDecision::Ignored: return "ignored";
		case ResizeDecision::Suspend: return "suspend";
		case ResizeDecision::Pending: return "pending";
		case ResizeDecision::Rebuild: return "rebuild";
	}
	return "ignored";
}

/**
 * Turns a stream of size reports into at most one rebuild per unique drawable
 * size per frame, without naming a windowing system.
 *
 * A window being dragged reports a size many times per second, often the same
 * one twice, and a minimised or hidden window reports a zero drawable. Acting
 * on each report would rebuild the size-dependent targets repeatedly and,
 * worse, would try to build a zero-sized one. So:
 *
 * - a report equal to the size in use is ignored;
 * - a report equal to a size already pending is ignored, so duplicates during
 *   one frame collapse into the single rebuild that was already due;
 * - a zero drawable is a suspend condition, not a size: it is never rebuilt
 *   and never presented (W04-014 owns the state machine around that);
 * - anything else becomes the one pending size, replacing whatever was
 *   pending, because only the newest size is worth building;
 * - the rebuild happens when the caller asks at a frame boundary, which keeps
 *   a rebuild out of the middle of a frame.
 *
 * The camera is deliberately absent: a resize changes the projection's aspect
 * ratio, which is derived from the extent, and nothing else. The controller
 * holds no camera state, so it cannot disturb one.
 */
class ResizeController {
public:
	/** The size the backend is currently built for, if any. */
	const std::optional<SurfaceExtent> &Current() const { return this->current; }

	/** The size waiting for the next frame boundary, if any. */
	const std::optional<SurfaceExtent> &Pending() const { return this->pending; }

	/** Whether the surface currently has no area to present to. */
	bool IsZeroDrawable() const { return this->zero_drawable; }

	/** How many reports have been coalesced away since the last rebuild. */
	uint64_t CoalescedReports() const { return this->coalesced; }

	/** How many rebuilds the controller has handed out. */
	uint64_t Rebuilds() const { return this->rebuilds; }

	/** Records the size the backend was built for, e.g. right after Initialize. */
	void Adopt(const SurfaceExtent &extent)
	{
		this->current = extent;
		this->pending.reset();
		this->zero_drawable = !extent.IsValid();
	}

	/** Takes one size report from the windowing system. */
	ResizeDecision Report(const SurfaceExtent &extent)
	{
		if (extent.drawable_width == 0 || extent.drawable_height == 0 || extent.logical_width == 0 || extent.logical_height == 0) {
			this->zero_drawable = true;
			this->pending.reset();
			++this->coalesced;
			return ResizeDecision::Suspend;
		}
		this->zero_drawable = false;
		if (this->current.has_value() && *this->current == extent) {
			/* The size in use: a duplicate report, or the window coming back
			 * to where it already was. Drop whatever was pending with it. */
			this->pending.reset();
			++this->coalesced;
			return ResizeDecision::Ignored;
		}
		if (this->pending.has_value() && *this->pending == extent) {
			++this->coalesced;
			return ResizeDecision::Ignored;
		}
		this->pending = extent;
		return ResizeDecision::Pending;
	}

	/**
	 * Asks, at a frame boundary, whether a rebuild is due. Returns the size to
	 * rebuild for, and adopts it; returns nothing when there is nothing to do.
	 */
	std::optional<SurfaceExtent> TakeRebuild()
	{
		if (this->zero_drawable || !this->pending.has_value()) return std::nullopt;
		const SurfaceExtent extent = *this->pending;
		this->current = extent;
		this->pending.reset();
		this->coalesced = 0;
		++this->rebuilds;
		return extent;
	}

	/** Whether presenting is allowed: there is a size and it has area. */
	bool CanPresent() const { return !this->zero_drawable && this->current.has_value(); }

	/** The aspect ratio of the size in use; 0 when there is none. */
	double AspectRatio() const
	{
		if (!this->current.has_value() || this->current->drawable_height == 0) return 0.0;
		return static_cast<double>(this->current->drawable_width) / static_cast<double>(this->current->drawable_height);
	}

	/** Forgets everything, e.g. when the backend is shut down. */
	void Reset()
	{
		this->current.reset();
		this->pending.reset();
		this->zero_drawable = false;
		this->coalesced = 0;
		this->rebuilds = 0;
	}

private:
	std::optional<SurfaceExtent> current;
	std::optional<SurfaceExtent> pending;
	bool zero_drawable = false;
	uint64_t coalesced = 0;
	uint64_t rebuilds = 0;
};

}

#endif /* WORLD3D_BACKEND_RESIZE_CONTROLLER_H */
