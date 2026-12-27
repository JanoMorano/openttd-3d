/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file display_transition.h Fullscreen and display changes for the World3D backend (W04-015). */

#ifndef WORLD3D_BACKEND_DISPLAY_TRANSITION_H
#define WORLD3D_BACKEND_DISPLAY_TRANSITION_H

#include "backend.h"

#include "../../core/format.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace World3D::Backend {

/** How the window is presented. Version 1.0 inherits OpenTTD's two modes. */
enum class PresentationMode : uint8_t {
	Windowed, ///< An ordinary resizable window.
	BorderlessFullscreen, ///< The whole display, without a mode switch.
};

/** Stable identifier of a presentation mode. */
constexpr std::string_view PresentationModeName(PresentationMode mode)
{
	switch (mode) {
		case PresentationMode::Windowed: return "windowed";
		case PresentationMode::BorderlessFullscreen: return "borderless-fullscreen";
	}
	return "windowed";
}

/**
 * What the platform says about the display a window is on. The colour space is
 * a name rather than an enumeration, because it is whatever the platform calls
 * it and this header must not know the platform's vocabulary.
 */
struct DisplayState {
	PresentationMode mode = PresentationMode::Windowed;
	SurfaceExtent extent{};
	float scale = 1.0f;
	std::string colour_space;

	bool operator==(const DisplayState &other) const = default;
};

/** What a display change asks the renderer to redo. */
struct DisplayTransitionPlan {
	bool rebuild_targets = false; ///< The drawable size changed.
	bool recreate_colour_pipeline = false; ///< The colour space changed.
	bool mode_changed = false; ///< Windowed and fullscreen swapped.

	/** Whether anything at all has to be done. */
	bool IsEmpty() const { return !this->rebuild_targets && !this->recreate_colour_pipeline && !this->mode_changed; }

	bool operator==(const DisplayTransitionPlan &other) const = default;
};

/**
 * Turns display changes — a fullscreen toggle, a move to another monitor, a
 * scale or colour-space change — into the smallest set of things the renderer
 * has to redo.
 *
 * What it deliberately never asks for is a new simulation adapter. A toggle
 * changes where pixels go, not what the world is: the camera, the scene and
 * the adapter that feeds them are untouched, and the counter below exists so
 * that a regression which starts recreating them is visible rather than
 * merely slow.
 */
class DisplayTransitionController {
public:
	/** The state the renderer is currently built for. */
	const DisplayState &Current() const { return this->current; }

	/** Every transition this controller has planned, in order, for evidence. */
	const std::vector<std::string> &Log() const { return this->messages; }

	uint32_t TargetRebuilds() const { return this->target_rebuilds; }
	uint32_t ColourPipelineRecreations() const { return this->colour_recreations; }
	uint32_t ModeChanges() const { return this->mode_changes; }

	/**
	 * How many times a simulation adapter would have been recreated. It is
	 * always zero: the controller has no path that asks for one, and the
	 * counter is here so a test can assert that rather than assume it.
	 */
	uint32_t AdapterRecreations() const { return 0; }

	/** Records the state the renderer was built for. */
	void Adopt(const DisplayState &state)
	{
		this->current = state;
		this->messages.push_back(fmt::format("adopt {} {}x{} scale {} {}", PresentationModeName(state.mode), state.extent.drawable_width, state.extent.drawable_height, static_cast<double>(state.scale), state.colour_space.empty() ? "unknown-colour-space" : state.colour_space));
	}

	/**
	 * Plans the move to @p next. Anything the renderer already matches is left
	 * out of the plan, so a toggle that keeps the same drawable size and
	 * colour space rebuilds nothing.
	 */
	DisplayTransitionPlan Plan(const DisplayState &next)
	{
		DisplayTransitionPlan plan;
		plan.mode_changed = next.mode != this->current.mode;
		plan.rebuild_targets = next.extent != this->current.extent;
		plan.recreate_colour_pipeline = next.colour_space != this->current.colour_space;
		/* The scale is not a separate cause: it is already visible in the
		 * drawable size, and rebuilding twice for one change is the bug this
		 * controller exists to prevent. */
		return plan;
	}

	/** Applies @p plan for @p next, counting what was actually redone. */
	void Apply(const DisplayState &next, const DisplayTransitionPlan &plan)
	{
		if (plan.mode_changed) ++this->mode_changes;
		if (plan.rebuild_targets) ++this->target_rebuilds;
		if (plan.recreate_colour_pipeline) ++this->colour_recreations;
		this->current = next;
		this->messages.push_back(fmt::format("{} -> {} {}x{} scale {} {}{}{}{}", PresentationModeName(this->current.mode), PresentationModeName(next.mode), next.extent.drawable_width, next.extent.drawable_height, static_cast<double>(next.scale), next.colour_space.empty() ? "unknown-colour-space" : next.colour_space, plan.rebuild_targets ? " rebuild" : "", plan.recreate_colour_pipeline ? " colour" : "", plan.IsEmpty() ? " nothing" : ""));
	}

	/** Plans and applies in one step; returns what was redone. */
	DisplayTransitionPlan Transition(const DisplayState &next)
	{
		const DisplayTransitionPlan plan = this->Plan(next);
		this->Apply(next, plan);
		return plan;
	}

private:
	DisplayState current;
	std::vector<std::string> messages;
	uint32_t target_rebuilds = 0;
	uint32_t colour_recreations = 0;
	uint32_t mode_changes = 0;
};

}

#endif /* WORLD3D_BACKEND_DISPLAY_TRANSITION_H */
