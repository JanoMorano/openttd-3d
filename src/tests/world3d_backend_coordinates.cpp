/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_coordinates.cpp Tests for the shared coordinate transforms (W05-015). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/coordinates.h"

#include <array>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::ClampToDrawable;
using World3D::Backend::DrawablePoint;
using World3D::Backend::IsOnDrawable;
using World3D::Backend::LogicalPoint;
using World3D::Backend::LogicalPointToDrawable;
using World3D::Backend::OverlayRect;
using World3D::Backend::SurfaceExtent;
using World3D::Backend::ToDrawable;
using World3D::Backend::ToDrawableRect;
using World3D::Backend::ToLogical;

namespace {

constexpr SurfaceExtent AT_1X{800, 600, 800, 600};
constexpr SurfaceExtent AT_1_5X{800, 600, 1200, 900};
constexpr SurfaceExtent AT_2X{800, 600, 1600, 1200};
constexpr std::array<SurfaceExtent, 3> SCALES{AT_1X, AT_1_5X, AT_2X};

struct Lcg {
	uint64_t state;
	uint32_t Next(uint32_t bound)
	{
		this->state = this->state * 6364136223846793005ull + 1442695040888963407ull;
		return static_cast<uint32_t>((this->state >> 33) % bound);
	}
};

}

TEST_CASE("W09-040 native GUI coordinates use the canvas rather than the physical drawable")
{
	using World3D::Backend::GuiCanvasCoordinates;
	using World3D::Backend::ToLogicalRect;
	struct Case { SurfaceExtent native; uint32_t width, height; DrawablePoint cursor; OverlayRect viewport; };
	for (const auto &c : std::array<Case, 3>{{
		{{960, 540, 960, 540}, 960, 540, {720, 270}, {0, 30, 960, 490}},
		{{960, 540, 1920, 1080}, 1920, 1080, {1440, 540}, {0, 60, 1920, 980}},
		{{960, 540, 1920, 1080}, 960, 540, {720, 270}, {0, 30, 960, 490}},
	}}) {
		const auto canvas = GuiCanvasCoordinates(c.native, c.width, c.height);
		REQUIRE(canvas);
		const auto point = ToLogical(c.cursor, *canvas);
		CHECK(point.x == 720);
		CHECK(point.y == 270);
		const auto rect = ToLogicalRect(c.viewport, *canvas);
		CHECK(rect.left == 0);
		CHECK(rect.top == 30);
		CHECK(rect.width == 960);
		CHECK(rect.height == 490);
		CHECK(ToDrawable(point, c.native) == DrawablePoint{c.native.drawable_width == 960 ? 720 : 1440, c.native.drawable_height == 540 ? 270 : 540});
	}
	for (const auto &bad : std::array<SurfaceExtent, 3>{{{0, 540, 1920, 1080}, {960, 0, 1920, 1080}, {960, 540, 800, 600}}}) {
		CHECK_FALSE(GuiCanvasCoordinates(bad, 960, 540));
	}
	CHECK_FALSE(GuiCanvasCoordinates({960, 540, 1920, 1080}, 960, 1080));
	CHECK_FALSE(GuiCanvasCoordinates({960, 540, 1920, 1080}, 1920, 540));
	CHECK_FALSE(GuiCanvasCoordinates({960, 540, 1920, 1080}, 0, 540));
}

TEST_CASE("W05-015 a point round-trips within one physical pixel at every scale")
{
	Lcg random{0x51DE51DEu};
	for (const SurfaceExtent &extent : SCALES) {
		const double scale_x = static_cast<double>(extent.drawable_width) / extent.logical_width;
		const double scale_y = static_cast<double>(extent.drawable_height) / extent.logical_height;

		/* The corners first, then a thousand points between them. */
		std::vector<LogicalPoint> points{
			LogicalPoint{0.0, 0.0},
			LogicalPoint{static_cast<double>(extent.logical_width) - 1, 0.0},
			LogicalPoint{0.0, static_cast<double>(extent.logical_height) - 1},
			LogicalPoint{static_cast<double>(extent.logical_width) - 1, static_cast<double>(extent.logical_height) - 1},
		};
		for (int index = 0; index < 1000; ++index) {
			points.push_back(LogicalPoint{random.Next(extent.logical_width * 4) / 4.0, random.Next(extent.logical_height * 4) / 4.0});
		}

		for (const LogicalPoint &point : points) {
			const DrawablePoint device = ToDrawable(point, extent);
			INFO("point " << point.x << "," << point.y << " on " << extent.drawable_width << "x" << extent.drawable_height);
			REQUIRE(IsOnDrawable(device, extent));

			const LogicalPoint back = ToLogical(device, extent);
			/* Within one physical pixel, expressed in logical units. */
			REQUIRE(std::abs(back.x - point.x) <= 1.0 / scale_x + 1e-9);
			REQUIRE(std::abs(back.y - point.y) <= 1.0 / scale_y + 1e-9);
		}
	}
}

TEST_CASE("W05-015 the point rule is the one W02-012 already established")
{
	/* These are the published fixtures of the W02-012 coordinate contract,
	 * `tools/world3d/coordinate-contract/main.cpp`, which asserts them against
	 * that task's own implementation. They are an oracle written before this
	 * header existed: odd extents, where a tie and an edge both fall between
	 * pixels, at 1x, 1.5x and 2x. */
	struct Fixture {
		SurfaceExtent extent;
		int32_t centre_x;
		int32_t centre_y;
	};
	const std::array<Fixture, 3> fixtures{
		Fixture{SurfaceExtent{801, 603, 801, 603}, 401, 302},
		Fixture{SurfaceExtent{801, 603, 1202, 905}, 601, 453},
		Fixture{SurfaceExtent{801, 603, 1602, 1206}, 801, 603},
	};

	for (const Fixture &fixture : fixtures) {
		INFO("drawable " << fixture.extent.drawable_width << "x" << fixture.extent.drawable_height);

		/* An exact half rounds to the larger coordinate. */
		REQUIRE(ToDrawable(LogicalPoint{400.5, 301.5}, fixture.extent) == DrawablePoint{fixture.centre_x, fixture.centre_y});

		/* Negative values clamp to the origin. */
		REQUIRE(ToDrawable(LogicalPoint{-20.0, -0.25}, fixture.extent) == DrawablePoint{0, 0});

		/* The logical edge, and just inside it, both land on the last pixel. */
		const DrawablePoint last{static_cast<int32_t>(fixture.extent.drawable_width) - 1, static_cast<int32_t>(fixture.extent.drawable_height) - 1};
		REQUIRE(ToDrawable(LogicalPoint{801.0, 603.0}, fixture.extent) == last);
		REQUIRE(ToDrawable(LogicalPoint{800.49, 602.49}, fixture.extent) == last);
	}
}

TEST_CASE("W05-015 a point outside the logical window clamps to the drawable")
{
	for (const SurfaceExtent &extent : SCALES) {
		CHECK(ToDrawable(LogicalPoint{-100.0, -100.0}, extent) == DrawablePoint{0, 0});
		const DrawablePoint far_corner = ToDrawable(LogicalPoint{1e9, 1e9}, extent);
		CHECK(far_corner.x == static_cast<int32_t>(extent.drawable_width) - 1);
		CHECK(far_corner.y == static_cast<int32_t>(extent.drawable_height) - 1);
		CHECK(IsOnDrawable(far_corner, extent));
	}

	/* A coordinate that is not a number is not a position; it converts to the
	 * origin rather than to whatever the cast would have produced. */
	CHECK(LogicalPointToDrawable(std::nan(""), 800, 1600) == 0);
}

TEST_CASE("W05-015 a rectangle covers every pixel it touches")
{
	for (const SurfaceExtent &extent : SCALES) {
		const double scale_x = static_cast<double>(extent.drawable_width) / extent.logical_width;
		const double scale_y = static_cast<double>(extent.drawable_height) / extent.logical_height;

		Lcg random{0xBEEF0001u};
		for (int round = 0; round < 500; ++round) {
			const OverlayRect logical{
				static_cast<int32_t>(random.Next(extent.logical_width - 10)),
				static_cast<int32_t>(random.Next(extent.logical_height - 10)),
				1 + static_cast<int32_t>(random.Next(9)),
				1 + static_cast<int32_t>(random.Next(9)),
			};
			const OverlayRect device = ToDrawableRect(logical, extent);
			INFO("rect " << logical.left << "," << logical.top << " " << logical.width << "x" << logical.height);

			/* Every device pixel the logical rectangle covers is inside it. */
			REQUIRE(static_cast<double>(device.left) <= logical.left * scale_x);
			REQUIRE(static_cast<double>(device.top) <= logical.top * scale_y);
			REQUIRE(device.left + device.width >= (logical.left + logical.width) * scale_x);
			REQUIRE(device.top + device.height >= (logical.top + logical.height) * scale_y);

			/* And it is not wastefully larger: one pixel of slack per edge. */
			REQUIRE(device.width <= static_cast<int32_t>(std::ceil(logical.width * scale_x)) + 1);
			REQUIRE(device.height <= static_cast<int32_t>(std::ceil(logical.height * scale_y)) + 1);
		}
	}
}

TEST_CASE("W05-015 adjacent rectangles leave no gap, and overlap by at most a pixel")
{
	/* Flooring the near edge and ceiling the far one means a row of adjacent
	 * logical rectangles never leaves a device pixel uncovered. At a fractional
	 * scale two neighbours may claim the pixel they share, which is the price
	 * of covering: an overlap costs one pixel uploaded twice and the uploader
	 * merges it away, while a gap would leave a seam of stale pixels down the
	 * screen. At integer scales there is no overlap at all. */
	for (const SurfaceExtent &extent : SCALES) {
		const bool integer_scale = extent.drawable_width % extent.logical_width == 0;
		int32_t previous_right = -1;
		int32_t overlaps = 0;
		for (int32_t left = 0; left + 7 <= static_cast<int32_t>(extent.logical_width); left += 7) {
			const OverlayRect device = ToDrawableRect(OverlayRect{left, 0, 7, 7}, extent);
			INFO("tile at " << left << " on " << extent.drawable_width);
			if (previous_right >= 0) {
				REQUIRE(device.left <= previous_right); ///< No gap, ever.
				REQUIRE(device.left >= previous_right - 1); ///< And at most one pixel of overlap.
				if (device.left < previous_right) ++overlaps;
			}
			previous_right = device.left + device.width;
		}
		INFO("scale " << extent.drawable_width << "/" << extent.logical_width);
		if (integer_scale) REQUIRE(overlaps == 0);
	}
}

TEST_CASE("W05-015 rectangles clamp to the drawable and empty ones stay empty")
{
	const SurfaceExtent extent = AT_2X;

	const OverlayRect clipped = ClampToDrawable(OverlayRect{-50, -20, 100, 100}, extent);
	CHECK(clipped.left == 0);
	CHECK(clipped.top == 0);
	CHECK(clipped.width == 50);
	CHECK(clipped.height == 80);

	CHECK(ClampToDrawable(OverlayRect{5000, 0, 10, 10}, extent).IsEmpty());
	CHECK(ClampToDrawable(OverlayRect{0, 0, 0, 10}, extent).IsEmpty());
	CHECK(ToDrawableRect(OverlayRect{0, 0, 0, 10}, extent).IsEmpty());

	/* A rectangle already inside the drawable is returned untouched. */
	const OverlayRect inside{100, 100, 200, 150};
	const OverlayRect same = ClampToDrawable(inside, extent);
	CHECK(same.left == inside.left);
	CHECK(same.width == inside.width);
	CHECK(same.height == inside.height);
}
