/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_pointer_router.cpp Tests for pointer routing (W05-012). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/pointer_router.h"

#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::OverlayRect;
using World3D::Backend::OverlayUploader;
using World3D::Backend::PointerConsumer;
using World3D::Backend::PointerRoute;
using World3D::Backend::PointerWindow;
using World3D::Backend::TransientKind;
using World3D::Backend::TransientOverlay;
using World3D::Backend::WorldViewportEventRouter;

namespace {

/* One screen: a toolbar across the top, a floating finances window, a secondary
 * viewport, and the main viewport filling the rest in 3D. */
constexpr OverlayRect TOOLBAR{0, 0, 640, 16};
constexpr OverlayRect FINANCES{400, 200, 200, 150};
constexpr OverlayRect SECONDARY{40, 300, 180, 120};
constexpr OverlayRect MAIN_VIEWPORT{0, 16, 640, 464};

constexpr uint32_t ID_TOOLBAR = 10;
constexpr uint32_t ID_FINANCES = 11;
constexpr uint32_t ID_SECONDARY = 12;
constexpr uint32_t ID_MODAL = 13;

std::vector<PointerWindow> Screen()
{
	return {
		PointerWindow{ID_TOOLBAR, TOOLBAR, 30, false, true},
		PointerWindow{ID_FINANCES, FINANCES, 20, false, true},
		PointerWindow{ID_SECONDARY, SECONDARY, 10, false, true},
	};
}

OverlayUploader ReadyUploader()
{
	OverlayUploader uploader;
	REQUIRE(uploader.Resize(640, 480));
	REQUIRE(uploader.PlanFrame().full);
	return uploader;
}

WorldViewportEventRouter ReadyRouter()
{
	WorldViewportEventRouter router;
	router.SetEligibleViewport(MAIN_VIEWPORT);
	return router;
}

}

TEST_CASE("W05-012 the world is last, and only inside its own viewport")
{
	WorldViewportEventRouter router = ReadyRouter();
	const std::vector<PointerWindow> windows = Screen();
	const TransientOverlay transients;

	CHECK(router.WorldIsReachable());

	/* Empty terrain: nothing is over it, so the world sees it. */
	CHECK(router.Route(300, 100, windows, transients) == PointerRoute{PointerConsumer::World, 0});

	/* The toolbar is outside the viewport and above it; the click is its own. */
	CHECK(router.Route(300, 8, windows, transients) == PointerRoute{PointerConsumer::Window, ID_TOOLBAR});

	/* A floating window over the viewport consumes rather than falling through
	 * to the terrain, which would start a construction nobody asked for. */
	CHECK(router.Route(450, 250, windows, transients) == PointerRoute{PointerConsumer::Window, ID_FINANCES});

	/* A secondary viewport is an ordinary window and keeps its own clicks. */
	CHECK(router.Route(100, 350, windows, transients) == PointerRoute{PointerConsumer::Window, ID_SECONDARY});

	/* Just outside every window and outside the viewport: nobody's. */
	WorldViewportEventRouter narrow;
	narrow.SetEligibleViewport(OverlayRect{0, 16, 100, 100});
	CHECK(narrow.Route(300, 400, windows, transients) == PointerRoute{PointerConsumer::None, 0});
}

TEST_CASE("W05-012 a dropdown takes the click before any window or the world")
{
	WorldViewportEventRouter router = ReadyRouter();
	const std::vector<PointerWindow> windows = Screen();
	OverlayUploader uploader = ReadyUploader();
	TransientOverlay transients;

	/* A dropdown opened from the toolbar, hanging over the viewport and over
	 * the finances window. */
	const OverlayRect dropdown{380, 16, 240, 260};
	REQUIRE(transients.Open(1, TransientKind::Dropdown, dropdown, uploader));

	CHECK(router.Route(450, 100, windows, transients) == PointerRoute{PointerConsumer::Transient, 1});
	CHECK(router.Route(450, 250, windows, transients) == PointerRoute{PointerConsumer::Transient, 1}); ///< Over the finances window.
	CHECK(router.Route(300, 100, windows, transients) == PointerRoute{PointerConsumer::World, 0}); ///< Beside it, the world still gets its own.

	REQUIRE(transients.Close(1, uploader));
	CHECK(router.Route(450, 250, windows, transients) == PointerRoute{PointerConsumer::Window, ID_FINANCES});
}

TEST_CASE("W05-012 a modal blocks the world even where it does not cover it")
{
	WorldViewportEventRouter router = ReadyRouter();
	std::vector<PointerWindow> windows = Screen();
	windows.push_back(PointerWindow{ID_MODAL, OverlayRect{200, 180, 240, 120}, 50, true, true});
	const TransientOverlay transients;

	/* Inside the modal it consumes. */
	CHECK(router.Route(300, 200, windows, transients) == PointerRoute{PointerConsumer::Window, ID_MODAL});

	/* Outside it, nothing at all gets through: not the world, not the toolbar,
	 * not the floating window. While a question is open a click elsewhere is
	 * not a click on the landscape. */
	CHECK(router.Route(50, 100, windows, transients) == PointerRoute{PointerConsumer::None, 0});
	CHECK(router.Route(300, 8, windows, transients) == PointerRoute{PointerConsumer::None, 0});
	CHECK(router.Route(450, 250, windows, transients) == PointerRoute{PointerConsumer::None, 0});
	CHECK(router.BlockedByModal() == 3);

	/* A dropdown opened by the modal itself still wins, as it must. */
	OverlayUploader uploader = ReadyUploader();
	TransientOverlay open_list;
	REQUIRE(open_list.Open(2, TransientKind::Dropdown, OverlayRect{210, 260, 100, 80}, uploader));
	CHECK(router.Route(250, 300, windows, open_list) == PointerRoute{PointerConsumer::Transient, 2});
}

TEST_CASE("W05-012 overlapping windows go to the one nearest the player")
{
	WorldViewportEventRouter router = ReadyRouter();
	const TransientOverlay transients;

	const std::vector<PointerWindow> windows{
		PointerWindow{1, OverlayRect{100, 100, 200, 200}, 1, false, true},
		PointerWindow{2, OverlayRect{200, 200, 200, 200}, 2, false, true},
	};

	CHECK(router.Route(150, 150, windows, transients).window_id == 1);
	CHECK(router.Route(350, 350, windows, transients).window_id == 2);
	CHECK(router.Route(250, 250, windows, transients).window_id == 2); ///< Where they overlap.
}

TEST_CASE("W05-012 a window that takes no input is not in the way")
{
	WorldViewportEventRouter router = ReadyRouter();
	const TransientOverlay transients;

	const std::vector<PointerWindow> windows{
		PointerWindow{1, OverlayRect{100, 100, 200, 200}, 5, false, false},
	};
	CHECK(router.Route(150, 150, windows, transients) == PointerRoute{PointerConsumer::World, 0});

	/* Nor is a modal that takes no input, which is not a modal at all. */
	const std::vector<PointerWindow> inert{
		PointerWindow{2, OverlayRect{100, 100, 200, 200}, 5, true, false},
	};
	CHECK(router.Route(400, 400, inert, transients) == PointerRoute{PointerConsumer::World, 0});
}

TEST_CASE("W05-012 with nothing drawn in 3D the world receives nothing")
{
	WorldViewportEventRouter router;
	router.SetEligibleViewport(OverlayRect{});
	const TransientOverlay transients;
	const std::vector<PointerWindow> windows = Screen();

	CHECK_FALSE(router.WorldIsReachable());
	CHECK(router.Route(300, 100, windows, transients) == PointerRoute{PointerConsumer::None, 0});
	CHECK(router.Route(300, 8, windows, transients) == PointerRoute{PointerConsumer::Window, ID_TOOLBAR});
	CHECK(router.ToWorld() == 0);
}

TEST_CASE("W05-012 every click of a whole screen is accounted for")
{
	WorldViewportEventRouter router = ReadyRouter();
	const std::vector<PointerWindow> windows = Screen();
	OverlayUploader uploader = ReadyUploader();
	TransientOverlay transients;
	REQUIRE(transients.Open(1, TransientKind::Menu, OverlayRect{0, 16, 120, 200}, uploader));

	uint64_t world = 0;
	for (int32_t y = 0; y < 480; y += 3) {
		for (int32_t x = 0; x < 640; x += 3) {
			const PointerRoute route = router.Route(x, y, windows, transients);
			INFO("at " << x << "," << y);

			/* Whatever the answer, it agrees with the geometry. */
			if (route.consumer == PointerConsumer::World) {
				REQUIRE(MAIN_VIEWPORT.Contains(x, y));
				REQUIRE_FALSE(TOOLBAR.Contains(x, y));
				REQUIRE_FALSE(FINANCES.Contains(x, y));
				REQUIRE_FALSE(SECONDARY.Contains(x, y));
				REQUIRE_FALSE(transients.ConsumesPointer(x, y));
				++world;
			} else if (route.consumer == PointerConsumer::Transient) {
				REQUIRE(transients.ConsumesPointer(x, y));
			} else if (route.consumer == PointerConsumer::Window) {
				REQUIRE((TOOLBAR.Contains(x, y) || FINANCES.Contains(x, y) || SECONDARY.Contains(x, y)));
			}
		}
	}

	CHECK(world > 0);
	CHECK(router.Routed() == router.ToWorld() + router.ToWindow() + router.ToTransient() + router.Dropped() + router.BlockedByModal());
	CHECK(router.Describe().find("world") != std::string::npos);
}
