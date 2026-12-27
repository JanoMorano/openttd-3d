/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file frame_plan.h The order of the passes inside one frame (W05-001). */

#ifndef WORLD3D_BACKEND_FRAME_PLAN_H
#define WORLD3D_BACKEND_FRAME_PLAN_H

#include "result.h"

#include "../../core/format.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace World3D::Backend {

/**
 * What a frame is made of, in the order the passes must run.
 *
 * The order is not a preference. Opaque geometry first fills the depth buffer
 * so everything after it can test against it; cutout follows because it also
 * writes depth but needs the opaque result to reject fragments cheaply;
 * transparent and effect geometry must come after both because it blends
 * against what is already there and does not write depth; the selection
 * overlay draws on top of the world but under the GUI, because a player's
 * selection belongs to the world while a window belongs to the screen; the
 * GUI overlay is composited last of the drawn passes; and the system cursor
 * sits above everything, because it is the one thing that must never be
 * occluded by the game.
 */
enum class FramePass : uint8_t {
	WorldOpaque, ///< Opaque terrain, track, buildings and vehicles. Writes depth.
	WorldCutout, ///< Alpha-tested geometry: foliage, fences, catenary. Writes depth.
	TransparentEffects, ///< Blended geometry and effects: water, smoke, transparency options. No depth write.
	Selection, ///< Selection, construction previews and highlights, above the world.
	GuiOverlay, ///< The classic GUI, composited over the world.
	SystemCursor, ///< The cursor, above everything the game drew.
	Present, ///< Hand the finished frame to the display.
};

/** Every pass, in the order they must run. */
inline constexpr std::array<FramePass, 7> FRAME_PASSES = {
	FramePass::WorldOpaque, FramePass::WorldCutout, FramePass::TransparentEffects,
	FramePass::Selection, FramePass::GuiOverlay, FramePass::SystemCursor, FramePass::Present,
};

/** Stable identifier of a pass, for logs and diagnostics. */
constexpr std::string_view FramePassName(FramePass pass)
{
	switch (pass) {
		case FramePass::WorldOpaque: return "world-opaque";
		case FramePass::WorldCutout: return "world-cutout";
		case FramePass::TransparentEffects: return "transparent-effects";
		case FramePass::Selection: return "selection";
		case FramePass::GuiOverlay: return "gui-overlay";
		case FramePass::SystemCursor: return "system-cursor";
		case FramePass::Present: return "present";
	}
	return "world-opaque";
}

/** Who produces the content of a pass. */
enum class FramePassOwner : uint8_t {
	World, ///< The 3D scene: the renderer's own geometry.
	Gui, ///< OpenTTD's classic drawing, uploaded as an overlay.
	Platform, ///< The windowing system: the cursor and the presentation itself.
};

/** Stable identifier of an owner. */
constexpr std::string_view FramePassOwnerName(FramePassOwner owner)
{
	switch (owner) {
		case FramePassOwner::World: return "world";
		case FramePassOwner::Gui: return "gui";
		case FramePassOwner::Platform: return "platform";
	}
	return "world";
}

/** Which owner produces @p pass. */
constexpr FramePassOwner FramePassOwnerOf(FramePass pass)
{
	switch (pass) {
		case FramePass::WorldOpaque:
		case FramePass::WorldCutout:
		case FramePass::TransparentEffects:
		case FramePass::Selection: return FramePassOwner::World;
		case FramePass::GuiOverlay: return FramePassOwner::Gui;
		case FramePass::SystemCursor:
		case FramePass::Present: return FramePassOwner::Platform;
	}
	return FramePassOwner::World;
}

/** Whether @p pass clears the target. Exactly one pass does. */
constexpr bool FramePassClears(FramePass pass) { return pass == FramePass::WorldOpaque; }

/** Whether @p pass may be skipped in a frame that has nothing for it. */
constexpr bool FramePassIsOptional(FramePass pass)
{
	/* The first pass clears and the last presents, so a frame always has
	 * both; everything between them may have nothing to draw. */
	return pass != FramePass::WorldOpaque && pass != FramePass::Present;
}

/**
 * One frame's passes, in order.
 *
 * A pass may be skipped — a frame with no transparent geometry does not
 * submit that pass — but never reordered and never repeated: a second
 * submission of the same pass, or one that arrives after a later pass has
 * already run, is a defect in the caller and is rejected without touching the
 * device.
 *
 * Exactly one pass clears, and the plan refuses to end a frame that never
 * cleared or never presented.
 */
class FramePlan {
public:
	/** Begins a frame; forgets whatever the previous one recorded. */
	void Begin()
	{
		this->submitted.clear();
		this->next_index = 0;
		this->cleared = false;
		this->presented = false;
		++this->frames;
	}

	/** The passes submitted so far, in order. */
	const std::vector<FramePass> &Submitted() const { return this->submitted; }

	/** How many frames this plan has begun. */
	uint64_t Frames() const { return this->frames; }

	/** Whether the frame has cleared, and whether it has presented. */
	bool HasCleared() const { return this->cleared; }
	bool HasPresented() const { return this->presented; }

	/**
	 * Admits @p pass. Legal when it comes at or after the plan's next expected
	 * pass, which allows skipping and forbids going back.
	 */
	Status Submit(FramePass pass)
	{
		const size_t index = static_cast<size_t>(pass);
		if (index < this->next_index) {
			return Failure(ErrorCategory::Internal, fmt::format("the {} pass was submitted after the {} pass", FramePassName(pass), FramePassName(FRAME_PASSES[this->next_index - 1])));
		}
		if (pass != FramePass::WorldOpaque && !this->cleared) {
			return Failure(ErrorCategory::Internal, fmt::format("the {} pass was submitted before the frame was cleared", FramePassName(pass)));
		}
		if (FramePassClears(pass)) this->cleared = true;
		if (pass == FramePass::Present) this->presented = true;
		this->submitted.push_back(pass);
		this->next_index = index + 1;
		return Status::Ok();
	}

	/** Whether the frame is complete: it cleared and it presented. */
	Status Complete() const
	{
		if (!this->cleared) return Failure(ErrorCategory::Internal, "the frame ended without clearing");
		if (!this->presented) return Failure(ErrorCategory::Internal, "the frame ended without presenting");
		return Status::Ok();
	}

	/** The submitted passes as one string, for a log or a test. */
	std::string Describe() const
	{
		std::string text;
		for (FramePass pass : this->submitted) {
			if (!text.empty()) text += ' ';
			text += FramePassName(pass);
		}
		return text;
	}

private:
	std::vector<FramePass> submitted;
	size_t next_index = 0;
	bool cleared = false;
	bool presented = false;
	uint64_t frames = 0;
};

}

#endif /* WORLD3D_BACKEND_FRAME_PLAN_H */
