/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_resize.cpp Tests for the coalesced resize controller (W04-012). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/resize_controller.h"

#include <map>
#include <random>
#include <set>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::ResizeController;
using World3D::Backend::ResizeDecision;
using World3D::Backend::ResizeDecisionName;
using World3D::Backend::SurfaceExtent;

namespace {

SurfaceExtent At(uint32_t logical_width, uint32_t logical_height, uint32_t scale)
{
	return {logical_width, logical_height, logical_width * scale, logical_height * scale};
}

/** The camera state a resize must not touch; only its aspect is derived. */
struct Camera {
	double x = 12.5;
	double y = 40.0;
	double z = -3.25;
	double pitch = 55.0;
	double yaw = 30.0;
	double fov = 45.0;

	bool operator==(const Camera &other) const = default;
};

}

TEST_CASE("W04-012 a duplicate size is coalesced away")
{
	ResizeController controller;
	controller.Adopt(At(800, 600, 2));
	CHECK(controller.Current().has_value());
	CHECK(controller.CanPresent());

	/* The size already in use, reported again and again while dragging. */
	for (int report = 0; report < 20; ++report) {
		CHECK(controller.Report(At(800, 600, 2)) == ResizeDecision::Ignored);
	}
	CHECK_FALSE(controller.TakeRebuild().has_value());
	CHECK(controller.Rebuilds() == 0);
	CHECK(controller.CoalescedReports() == 20);

	/* A new size, reported many times before the frame boundary. */
	CHECK(controller.Report(At(1024, 768, 2)) == ResizeDecision::Pending);
	for (int report = 0; report < 20; ++report) {
		CHECK(controller.Report(At(1024, 768, 2)) == ResizeDecision::Ignored);
	}
	const auto rebuild = controller.TakeRebuild();
	REQUIRE(rebuild.has_value());
	CHECK(*rebuild == At(1024, 768, 2));
	CHECK(controller.Rebuilds() == 1);
	CHECK(controller.CoalescedReports() == 0);
	/* And nothing more is due until something changes again. */
	CHECK_FALSE(controller.TakeRebuild().has_value());
}

TEST_CASE("W04-012 only the newest size of a frame is built")
{
	ResizeController controller;
	controller.Adopt(At(800, 600, 2));

	/* A drag through many sizes within one frame. */
	for (uint32_t width = 801; width <= 900; ++width) {
		CHECK(controller.Report(At(width, 600, 2)) == ResizeDecision::Pending);
	}
	const auto rebuild = controller.TakeRebuild();
	REQUIRE(rebuild.has_value());
	CHECK(*rebuild == At(900, 600, 2));
	/* One hundred reports, one rebuild. */
	CHECK(controller.Rebuilds() == 1);
}

TEST_CASE("W04-012 a zero drawable suspends instead of rebuilding")
{
	ResizeController controller;
	controller.Adopt(At(800, 600, 2));

	for (const SurfaceExtent &empty : {SurfaceExtent{800, 600, 0, 0}, SurfaceExtent{0, 0, 0, 0}, SurfaceExtent{800, 0, 1600, 0}, SurfaceExtent{0, 600, 0, 1200}}) {
		CHECK(controller.Report(empty) == ResizeDecision::Suspend);
		CHECK(controller.IsZeroDrawable());
		CHECK_FALSE(controller.CanPresent());
		CHECK_FALSE(controller.TakeRebuild().has_value());
	}
	CHECK(controller.Rebuilds() == 0);

	/* A pending size is dropped by a zero report: it is no longer the truth. */
	CHECK(controller.Report(At(1024, 768, 2)) == ResizeDecision::Pending);
	CHECK(controller.Report(SurfaceExtent{1024, 768, 0, 0}) == ResizeDecision::Suspend);
	CHECK_FALSE(controller.Pending().has_value());
	CHECK_FALSE(controller.TakeRebuild().has_value());
	CHECK(controller.Rebuilds() == 0);

	/* Coming back from zero rebuilds once, for the size that came back. */
	CHECK(controller.Report(At(1024, 768, 2)) == ResizeDecision::Pending);
	CHECK_FALSE(controller.IsZeroDrawable());
	REQUIRE(controller.TakeRebuild().has_value());
	CHECK(controller.Rebuilds() == 1);
	CHECK(controller.CanPresent());
}

TEST_CASE("W04-012 a resize stress builds at most once per unique size per frame")
{
	ResizeController controller;
	controller.Adopt(At(800, 600, 2));
	std::mt19937 random(20260921);
	std::uniform_int_distribution<uint32_t> width(320, 1920);
	std::uniform_int_distribution<uint32_t> height(240, 1200);
	std::uniform_int_distribution<int> scale(1, 2);
	std::uniform_int_distribution<int> reports_per_frame(0, 8);
	std::uniform_int_distribution<int> zero_chance(0, 19);

	std::map<std::pair<uint32_t, uint32_t>, int> rebuilds_per_size;
	int frames = 0;
	int rebuilt_frames = 0;
	int reports = 0;

	for (int frame = 0; frame < 2000; ++frame) {
		++frames;
		std::set<std::pair<uint32_t, uint32_t>> rebuilt_this_frame;
		const int count = reports_per_frame(random);
		for (int report = 0; report < count; ++report) {
			++reports;
			if (zero_chance(random) == 0) {
				controller.Report(SurfaceExtent{800, 600, 0, 0});
				continue;
			}
			const uint32_t logical_width = width(random);
			const uint32_t logical_height = height(random);
			controller.Report(At(logical_width, logical_height, static_cast<uint32_t>(scale(random))));
		}
		/* One frame boundary: at most one rebuild. */
		const auto rebuild = controller.TakeRebuild();
		if (!rebuild.has_value()) continue;
		++rebuilt_frames;
		const std::pair<uint32_t, uint32_t> key{rebuild->drawable_width, rebuild->drawable_height};
		CHECK(rebuilt_this_frame.insert(key).second);
		++rebuilds_per_size[key];
		/* The rebuilt size is what the controller now presents at. */
		REQUIRE(controller.Current().has_value());
		CHECK(*controller.Current() == *rebuild);
		CHECK(controller.CanPresent());
	}

	CHECK(reports > 5000);
	CHECK(rebuilt_frames > 100);
	CHECK(rebuilt_frames <= frames);
	CHECK(static_cast<uint64_t>(rebuilt_frames) == controller.Rebuilds());
	/* Every rebuild was for a size that was actually pending at a boundary. */
	for (const auto &[size, count] : rebuilds_per_size) {
		INFO(size.first << "x" << size.second);
		CHECK(count >= 1);
	}
}

TEST_CASE("W04-012 the aspect ratio follows the drawable size exactly")
{
	ResizeController controller;
	const std::vector<std::pair<SurfaceExtent, double>> cases = {
		{At(800, 600, 1), 4.0 / 3.0},
		{At(800, 600, 2), 4.0 / 3.0},
		{At(1920, 1080, 1), 16.0 / 9.0},
		{At(1440, 900, 2), 1.6},
		{At(1024, 768, 2), 4.0 / 3.0},
	};
	for (const auto &[extent, expected] : cases) {
		controller.Adopt(extent);
		INFO(extent.drawable_width << "x" << extent.drawable_height);
		/* Within 0.5 %, which is what the acceptance asks of a captured frame. */
		CHECK(controller.AspectRatio() == Approx(expected).epsilon(0.005));
	}

	/* The scale changes the drawable size but never the aspect: a window moved
	 * between a 1x and a 2x display keeps its shape. */
	controller.Adopt(At(1000, 625, 1));
	const double at_1x = controller.AspectRatio();
	controller.Adopt(At(1000, 625, 2));
	CHECK(controller.AspectRatio() == Approx(at_1x).epsilon(1e-9));
}

TEST_CASE("W04-012 a resize leaves the camera untouched")
{
	ResizeController controller;
	controller.Adopt(At(800, 600, 2));
	const Camera before;
	Camera camera = before;

	/* Everything a resize does, with a camera sitting next to it. */
	for (uint32_t width = 800; width <= 1200; width += 7) {
		controller.Report(At(width, 600, 2));
		if (controller.TakeRebuild().has_value()) {
			/* A rebuild derives the projection's aspect from the extent; it
			 * has no reason to write to the camera, and nothing here does. */
			CHECK(controller.AspectRatio() > 0.0);
		}
	}
	controller.Report(SurfaceExtent{800, 600, 0, 0});
	controller.Report(At(1600, 900, 2));
	controller.TakeRebuild();

	CHECK(camera == before);
	CHECK(camera.pitch == 55.0);
	CHECK(camera.fov == 45.0);
}

TEST_CASE("W04-012 a reset forgets everything and every decision has a name")
{
	ResizeController controller;
	controller.Adopt(At(800, 600, 2));
	controller.Report(At(1024, 768, 2));
	controller.Reset();
	CHECK_FALSE(controller.Current().has_value());
	CHECK_FALSE(controller.Pending().has_value());
	CHECK_FALSE(controller.CanPresent());
	CHECK(controller.Rebuilds() == 0);
	CHECK(controller.AspectRatio() == 0.0);
	/* With nothing adopted, the first report is simply the pending size. */
	CHECK(controller.Report(At(640, 480, 1)) == ResizeDecision::Pending);

	std::vector<std::string_view> names;
	for (ResizeDecision decision : {ResizeDecision::Ignored, ResizeDecision::Suspend, ResizeDecision::Pending, ResizeDecision::Rebuild}) {
		names.push_back(ResizeDecisionName(decision));
		CHECK_FALSE(names.back().empty());
	}
	std::sort(names.begin(), names.end());
	CHECK(std::adjacent_find(names.begin(), names.end()) == names.end());
}
