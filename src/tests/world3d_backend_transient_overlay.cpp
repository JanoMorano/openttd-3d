/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_transient_overlay.cpp Tests for menus, dropdowns and tooltips (W05-010). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/transient_overlay.h"

#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::ComputeViewportHole;
using World3D::Backend::ErrorCategory;
using World3D::Backend::OverlayRect;
using World3D::Backend::OverlayUploader;
using World3D::Backend::OverlayWindow;
using World3D::Backend::Status;
using World3D::Backend::TotalArea;
using World3D::Backend::TransientKind;
using World3D::Backend::TransientOverlay;
using World3D::Backend::TRANSIENT_BASE_Z;
using World3D::Backend::UploadPlan;

namespace {

constexpr uint32_t WIDTH = 640;
constexpr uint32_t HEIGHT = 480;
constexpr OverlayRect MAIN_VIEWPORT{0, 16, 640, 464};

/** An uploader with its opening full upload consumed. */
OverlayUploader ReadyUploader()
{
	OverlayUploader uploader;
	REQUIRE(uploader.Resize(WIDTH, HEIGHT));
	REQUIRE(uploader.PlanFrame().full);
	return uploader;
}

}

TEST_CASE("W05-010 a transient opens above every window there is")
{
	OverlayUploader uploader = ReadyUploader();
	TransientOverlay transients;

	CHECK(transients.IsEmpty());
	CHECK(transients.NextDepth() == TRANSIENT_BASE_Z);

	REQUIRE(transients.Open(1, TransientKind::Menu, OverlayRect{0, 16, 120, 200}, uploader));
	REQUIRE(transients.Open(2, TransientKind::Dropdown, OverlayRect{60, 100, 160, 120}, uploader));

	REQUIRE(transients.Count() == 2);
	CHECK(transients.Entries()[0].z == TRANSIENT_BASE_Z);
	CHECK(transients.Entries()[1].z == TRANSIENT_BASE_Z + 1);

	/* Above every ordinary window, whatever depth the window manager gave it. */
	const std::vector<OverlayWindow> ordinary{OverlayWindow{OverlayRect{0, 0, 640, 16}, 999, true}};
	for (const TransientOverlay::Entry &entry : transients.Entries()) {
		CHECK(entry.z > ordinary[0].z);
	}

	/* Opening the same one twice, or one with no area, is refused. */
	const Status again = transients.Open(1, TransientKind::Menu, OverlayRect{0, 0, 10, 10}, uploader);
	REQUIRE_FALSE(again);
	CHECK(again.GetError().Category() == ErrorCategory::InvalidData);
	REQUIRE_FALSE(transients.Open(3, TransientKind::Menu, OverlayRect{0, 0, 0, 10}, uploader));
}

TEST_CASE("W05-010 closing a transient puts the 3D world back next frame")
{
	OverlayUploader uploader = ReadyUploader();
	TransientOverlay transients;

	const OverlayRect dropdown{200, 120, 160, 96};
	REQUIRE(transients.Open(7, TransientKind::Dropdown, dropdown, uploader));

	/* Opening it uploads its own bounds and nothing else. */
	const UploadPlan opening = uploader.PlanFrame();
	REQUIRE(opening.regions.size() == 1);
	CHECK(opening.regions[0].width == dropdown.width);
	CHECK(opening.regions[0].height == dropdown.height);

	/* While it is open, nothing keeps being uploaded. */
	CHECK(uploader.PlanFrame().IsEmpty());

	REQUIRE(transients.Close(7, uploader));
	CHECK(transients.IsEmpty());

	/* Closing invalidates exactly the bounds it occupied. */
	const UploadPlan closing = uploader.PlanFrame();
	REQUIRE(closing.regions.size() == 1);
	CHECK(closing.regions[0].left == dropdown.left);
	CHECK(closing.regions[0].top == dropdown.top);
	CHECK(closing.regions[0].width == dropdown.width);
	CHECK(closing.regions[0].height == dropdown.height);

	/* And the frame after that is quiet: the world is back. */
	CHECK(uploader.PlanFrame().IsEmpty());

	/* Closing one that is not open is refused rather than ignored. */
	REQUIRE_FALSE(transients.Close(7, uploader));
}

TEST_CASE("W05-010 a tooltip that follows the pointer leaves no copies")
{
	OverlayUploader uploader = ReadyUploader();
	TransientOverlay transients;

	OverlayRect tooltip{100, 100, 80, 24};
	REQUIRE(transients.Open(3, TransientKind::Tooltip, tooltip, uploader));
	uploader.PlanFrame();

	for (int step = 0; step < 20; ++step) {
		const OverlayRect previous = tooltip;
		tooltip = OverlayRect{tooltip.left + 12, tooltip.top + 6, tooltip.width, tooltip.height};
		REQUIRE(transients.Move(3, tooltip, uploader));

		const UploadPlan plan = uploader.PlanFrame();
		REQUIRE_FALSE(plan.IsEmpty());

		/* Both the old place and the new one are uploaded, so nothing of the
		 * tooltip is left where it was. */
		for (const OverlayRect &corner : {previous, tooltip}) {
			bool covered = false;
			for (const OverlayRect &region : plan.regions) {
				if (region.left <= corner.left && region.top <= corner.top &&
						region.left + region.width >= corner.left + corner.width &&
						region.top + region.height >= corner.top + corner.height) {
					covered = true;
				}
			}
			INFO("step " << step);
			REQUIRE(covered);
		}
	}

	REQUIRE_FALSE(transients.Move(99, tooltip, uploader));
}

TEST_CASE("W05-010 a click inside a transient never reaches the world")
{
	OverlayUploader uploader = ReadyUploader();
	TransientOverlay transients;

	const OverlayRect menu{0, 16, 120, 200};
	const OverlayRect dropdown{60, 100, 160, 120};
	REQUIRE(transients.Open(1, TransientKind::Menu, menu, uploader));
	REQUIRE(transients.Open(2, TransientKind::Dropdown, dropdown, uploader));

	/* Inside the menu only. */
	REQUIRE(transients.ConsumesPointer(10, 30));
	CHECK(transients.PointerOwner(10, 30)->id == 1);

	/* Where they overlap, the one opened later wins. */
	REQUIRE(transients.ConsumesPointer(70, 110));
	CHECK(transients.PointerOwner(70, 110)->id == 2);

	/* Inside the dropdown only. */
	CHECK(transients.PointerOwner(200, 150)->id == 2);

	/* Outside both, the pointer is nobody's and reaches the world. */
	CHECK_FALSE(transients.ConsumesPointer(400, 300));
	CHECK(transients.PointerOwner(400, 300) == nullptr);

	/* The half-open rule: the right and bottom edges are outside. */
	CHECK(transients.ConsumesPointer(menu.left + menu.width - 1, menu.top));
	CHECK_FALSE(transients.ConsumesPointer(menu.left + menu.width, 250));
}

TEST_CASE("W05-010 a tooltip is shown but takes no input")
{
	OverlayUploader uploader = ReadyUploader();
	TransientOverlay transients;

	const OverlayRect tooltip{300, 200, 100, 30};
	REQUIRE(transients.Open(5, TransientKind::Tooltip, tooltip, uploader));

	/* It is drawn — it occludes the hole — but a click goes past it. */
	const std::vector<OverlayWindow> windows = transients.AsWindows();
	REQUIRE(windows.size() == 1);
	CHECK(TotalArea(ComputeViewportHole(MAIN_VIEWPORT, windows, 0)) == static_cast<uint64_t>(MAIN_VIEWPORT.width) * MAIN_VIEWPORT.height - 100ull * 30);
	CHECK_FALSE(transients.ConsumesPointer(350, 210));
}

TEST_CASE("W05-010 the hole is cut around an open transient and whole again after it")
{
	OverlayUploader uploader = ReadyUploader();
	TransientOverlay transients;
	const uint64_t whole = static_cast<uint64_t>(MAIN_VIEWPORT.width) * MAIN_VIEWPORT.height;

	CHECK(TotalArea(ComputeViewportHole(MAIN_VIEWPORT, transients.AsWindows(), 0)) == whole);

	REQUIRE(transients.Open(1, TransientKind::Dropdown, OverlayRect{100, 100, 200, 150}, uploader));
	CHECK(TotalArea(ComputeViewportHole(MAIN_VIEWPORT, transients.AsWindows(), 0)) == whole - 200ull * 150);

	transients.CloseAll(uploader);
	CHECK(transients.IsEmpty());
	CHECK(TotalArea(ComputeViewportHole(MAIN_VIEWPORT, transients.AsWindows(), 0)) == whole);
}

TEST_CASE("W05-010 a hundred open and close cycles leave nothing behind")
{
	OverlayUploader uploader = ReadyUploader();
	TransientOverlay transients;

	for (uint32_t cycle = 0; cycle < 100; ++cycle) {
		const OverlayRect bounds{static_cast<int32_t>(cycle % 5) * 60, 40 + static_cast<int32_t>(cycle % 7) * 30, 120, 80};
		REQUIRE(transients.Open(cycle, TransientKind::Dropdown, bounds, uploader));
		REQUIRE(uploader.PlanFrame().regions.size() == 1);
		REQUIRE(transients.Close(cycle, uploader));
		REQUIRE(uploader.PlanFrame().regions.size() == 1);
		REQUIRE(uploader.PlanFrame().IsEmpty());
	}

	CHECK(transients.IsEmpty());
	CHECK(transients.Opened() == 100);
	CHECK(transients.Closed() == 100);
	CHECK(transients.NextDepth() == TRANSIENT_BASE_Z);
	CHECK(transients.Describe().find("100 opened") != std::string::npos);
}
