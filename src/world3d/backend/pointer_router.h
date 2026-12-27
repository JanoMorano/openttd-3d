/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file pointer_router.h Pointer events through the GUI before the world (W05-012). */

#ifndef WORLD3D_BACKEND_POINTER_ROUTER_H
#define WORLD3D_BACKEND_POINTER_ROUTER_H

#include "result.h"
#include "transient_overlay.h"

#include "../../core/format.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace World3D::Backend {

/** Who a pointer event belongs to. */
enum class PointerConsumer : uint8_t {
	Transient, ///< A menu, dropdown or other short-lived surface.
	Window, ///< An ordinary window: a toolbar, a floating window, a secondary viewport.
	World, ///< The 3D world, through the eligible viewport.
	None, ///< Nothing there; the event is dropped.
};

/** Stable identifier of a consumer. */
constexpr std::string_view PointerConsumerName(PointerConsumer consumer)
{
	switch (consumer) {
		case PointerConsumer::Transient: return "transient";
		case PointerConsumer::Window: return "window";
		case PointerConsumer::World: return "world";
		case PointerConsumer::None: return "none";
	}
	return "none";
}

/** One window as the router sees it. */
struct PointerWindow {
	uint32_t id = 0;
	OverlayRect bounds;
	int32_t z = 0; ///< Higher is nearer the player.
	bool modal = false; ///< Blocks everything behind it, inside its bounds or not.
	bool takes_input = true; ///< False for a surface that is drawn but not clicked.
};

/** Where an event went. */
struct PointerRoute {
	PointerConsumer consumer = PointerConsumer::None;
	uint32_t window_id = 0; ///< Meaningful for Transient and Window.

	constexpr bool operator==(const PointerRoute &) const = default;
};

/**
 * Decides who receives a pointer event.
 *
 * The order is the one OpenTTD already has, with the world added at the end:
 * a short-lived surface first, then a modal window if one is open, then the
 * ordinary windows nearest the player first, and only then the world — and the
 * world only inside the viewport that is actually being drawn in 3D.
 *
 * The world is last on purpose. Every other order lets a click meant for a
 * button fall through to the terrain and start a construction the player did
 * not ask for, and that mistake costs money in the game.
 *
 * A modal window blocks the world even where it does not cover it. That is what
 * modal means: while a question is open, a click elsewhere is not a click on
 * the landscape, it is a click that the modal refuses.
 */
class WorldViewportEventRouter {
public:
	/** The viewport the world is drawn in; empty when nothing is drawn in 3D. */
	void SetEligibleViewport(const OverlayRect &viewport) { this->viewport = viewport; }
	const OverlayRect &EligibleViewport() const { return this->viewport; }

	/** Whether the world can receive anything at all this frame. */
	bool WorldIsReachable() const { return !this->viewport.IsEmpty(); }

	/** Routes a pointer at @p x, @p y. */
	PointerRoute Route(int32_t x, int32_t y, std::span<const PointerWindow> windows, const TransientOverlay &transients)
	{
		++this->routed;

		if (const TransientOverlay::Entry *entry = transients.PointerOwner(x, y); entry != nullptr) {
			++this->to_transient;
			return PointerRoute{PointerConsumer::Transient, entry->id};
		}

		/* A modal blocks everything behind it. Inside its bounds it consumes;
		 * outside them it still refuses, so nothing reaches a window or the
		 * world while it is open. */
		const PointerWindow *modal = nullptr;
		for (const PointerWindow &window : windows) {
			if (!window.modal || !window.takes_input) continue;
			if (modal == nullptr || window.z > modal->z) modal = &window;
		}
		if (modal != nullptr) {
			if (modal->bounds.Contains(x, y)) {
				++this->to_window;
				return PointerRoute{PointerConsumer::Window, modal->id};
			}
			++this->blocked;
			return PointerRoute{PointerConsumer::None, 0};
		}

		const PointerWindow *hit = nullptr;
		for (const PointerWindow &window : windows) {
			if (!window.takes_input || !window.bounds.Contains(x, y)) continue;
			if (hit == nullptr || window.z > hit->z) hit = &window;
		}
		if (hit != nullptr) {
			++this->to_window;
			return PointerRoute{PointerConsumer::Window, hit->id};
		}

		if (this->viewport.Contains(x, y)) {
			++this->to_world;
			return PointerRoute{PointerConsumer::World, 0};
		}

		++this->dropped;
		return PointerRoute{PointerConsumer::None, 0};
	}

	uint64_t Routed() const { return this->routed; }
	uint64_t ToTransient() const { return this->to_transient; }
	uint64_t ToWindow() const { return this->to_window; }
	uint64_t ToWorld() const { return this->to_world; }
	uint64_t BlockedByModal() const { return this->blocked; }
	uint64_t Dropped() const { return this->dropped; }

	/** One line for a support dump. */
	std::string Describe() const
	{
		return fmt::format("{} events: {} transient, {} window, {} world, {} blocked, {} dropped", this->routed, this->to_transient, this->to_window, this->to_world, this->blocked, this->dropped);
	}

private:
	OverlayRect viewport;
	uint64_t routed = 0;
	uint64_t to_transient = 0;
	uint64_t to_window = 0;
	uint64_t to_world = 0;
	uint64_t blocked = 0;
	uint64_t dropped = 0;
};

}

#endif /* WORLD3D_BACKEND_POINTER_ROUTER_H */
