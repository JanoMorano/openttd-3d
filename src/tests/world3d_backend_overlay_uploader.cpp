/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_overlay_uploader.cpp Tests for the dirty-region overlay uploader (W05-006). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/overlay_uploader.h"

#include <algorithm>
#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::ConvertPalettedToOverlay;
using World3D::Backend::ErrorCategory;
using World3D::Backend::MAX_UPLOAD_REGIONS;
using World3D::Backend::OverlayBuffer;
using World3D::Backend::OverlayColour;
using World3D::Backend::OverlayPalette;
using World3D::Backend::OverlayPixel;
using World3D::Backend::OverlayRect;
using World3D::Backend::OverlayRowBytes;
using World3D::Backend::OverlayRowOffset;
using World3D::Backend::OverlayUploader;
using World3D::Backend::PalettedSource;
using World3D::Backend::SurfaceExtent;
using World3D::Backend::UploadPlan;

namespace {

constexpr uint32_t WIDTH = 1600;
constexpr uint32_t HEIGHT = 1200;
constexpr uint64_t FULL_BYTES = static_cast<uint64_t>(WIDTH) * HEIGHT * 4;

/** An uploader sized to the overlay, with its opening full upload consumed. */
OverlayUploader Ready(uint32_t width = WIDTH, uint32_t height = HEIGHT)
{
	OverlayUploader uploader;
	REQUIRE(uploader.Resize(width, height));
	const UploadPlan opening = uploader.PlanFrame();
	REQUIRE(opening.full);
	REQUIRE(opening.regions.size() == 1);
	return uploader;
}

/** A deterministic sequence, so a failing stress run can be repeated. */
struct Lcg {
	uint64_t state;
	uint32_t Next(uint32_t bound)
	{
		this->state = this->state * 6364136223846793005ull + 1442695040888963407ull;
		return static_cast<uint32_t>((this->state >> 33) % bound);
	}
};

}

TEST_CASE("W05-006 a static GUI uploads nothing after its first frame")
{
	OverlayUploader uploader;
	REQUIRE(uploader.Resize(WIDTH, HEIGHT));

	const UploadPlan first = uploader.PlanFrame();
	CHECK(first.full);
	CHECK(first.regions.size() == 1);
	CHECK(first.bytes == FULL_BYTES);

	for (int frame = 0; frame < 999; ++frame) {
		const UploadPlan plan = uploader.PlanFrame();
		REQUIRE(plan.IsEmpty());
		REQUIRE(plan.bytes == 0);
		REQUIRE_FALSE(plan.full);
	}

	CHECK(uploader.Frames() == 1000);
	CHECK(uploader.UploadingFrames() == 1);
	CHECK(uploader.Uploads() == 1);
	CHECK(uploader.FullUploads() == 1);
	CHECK(uploader.Bytes() == FULL_BYTES);
}

TEST_CASE("W05-006 one window update uploads its own bounds and nothing else")
{
	OverlayUploader uploader = Ready();
	const OverlayRect window{320, 180, 240, 160};
	uploader.MarkDirty(window);

	const UploadPlan plan = uploader.PlanFrame();
	REQUIRE(plan.regions.size() == 1);
	CHECK_FALSE(plan.full);
	CHECK(plan.regions[0].left == window.left);
	CHECK(plan.regions[0].top == window.top);
	CHECK(plan.regions[0].width == window.width);
	CHECK(plan.regions[0].height == window.height);
	CHECK(plan.bytes == static_cast<uint64_t>(window.width) * window.height * 4);
	CHECK(plan.bytes < FULL_BYTES / 40); ///< A small fraction of what a full upload costs.

	/* The next frame has nothing left to say. */
	CHECK(uploader.PlanFrame().IsEmpty());
}

TEST_CASE("W05-006 regions merge when merging costs no extra pixels")
{
	OverlayUploader uploader = Ready();

	SECTION("overlapping rectangles become one")
	{
		uploader.MarkDirty(OverlayRect{100, 100, 200, 200});
		uploader.MarkDirty(OverlayRect{200, 200, 200, 200});
		const UploadPlan plan = uploader.PlanFrame();
		REQUIRE(plan.regions.size() == 1);
		CHECK(plan.regions[0].left == 100);
		CHECK(plan.regions[0].top == 100);
		CHECK(plan.regions[0].width == 300);
		CHECK(plan.regions[0].height == 300);
	}

	SECTION("a rectangle inside another disappears into it")
	{
		uploader.MarkDirty(OverlayRect{100, 100, 400, 400});
		uploader.MarkDirty(OverlayRect{200, 200, 50, 50});
		const UploadPlan plan = uploader.PlanFrame();
		REQUIRE(plan.regions.size() == 1);
		CHECK(plan.bytes == 400ull * 400 * 4);
	}

	SECTION("two flush edges become one contiguous upload")
	{
		uploader.MarkDirty(OverlayRect{0, 0, 100, 50});
		uploader.MarkDirty(OverlayRect{0, 50, 100, 50});
		const UploadPlan plan = uploader.PlanFrame();
		REQUIRE(plan.regions.size() == 1);
		CHECK(plan.regions[0].height == 100);
		CHECK(plan.bytes == 100ull * 100 * 4);
	}

	SECTION("rectangles that only touch at a corner stay apart")
	{
		uploader.MarkDirty(OverlayRect{0, 0, 100, 100});
		uploader.MarkDirty(OverlayRect{100, 100, 100, 100});
		const UploadPlan plan = uploader.PlanFrame();
		REQUIRE(plan.regions.size() == 2);
		CHECK(plan.bytes == 2ull * 100 * 100 * 4);
	}

	SECTION("distant rectangles stay apart")
	{
		uploader.MarkDirty(OverlayRect{0, 0, 100, 100});
		uploader.MarkDirty(OverlayRect{1000, 900, 100, 100});
		const UploadPlan plan = uploader.PlanFrame();
		REQUIRE(plan.regions.size() == 2);
		CHECK(OverlayUploader::AreDisjoint(plan.regions));
	}

	SECTION("a chain merges transitively in one pass")
	{
		uploader.MarkDirty(OverlayRect{0, 0, 100, 100});
		uploader.MarkDirty(OverlayRect{400, 0, 100, 100});
		uploader.MarkDirty(OverlayRect{0, 0, 500, 100});
		const UploadPlan plan = uploader.PlanFrame();
		REQUIRE(plan.regions.size() == 1);
		CHECK(plan.regions[0].width == 500);
	}
}

TEST_CASE("W05-006 dirty rectangles are clipped to the overlay")
{
	OverlayUploader uploader = Ready();

	SECTION("partly outside is clipped")
	{
		uploader.MarkDirty(OverlayRect{-50, -50, 100, 100});
		const UploadPlan plan = uploader.PlanFrame();
		REQUIRE(plan.regions.size() == 1);
		CHECK(plan.regions[0].left == 0);
		CHECK(plan.regions[0].top == 0);
		CHECK(plan.regions[0].width == 50);
		CHECK(plan.regions[0].height == 50);
	}

	SECTION("entirely outside is ignored, not refused")
	{
		uploader.MarkDirty(OverlayRect{static_cast<int32_t>(WIDTH) + 10, 0, 100, 100});
		uploader.MarkDirty(OverlayRect{0, static_cast<int32_t>(HEIGHT), 100, 100});
		CHECK(uploader.PendingRegions() == 0);
		CHECK(uploader.PlanFrame().IsEmpty());
	}

	SECTION("an empty rectangle is ignored")
	{
		uploader.MarkDirty(OverlayRect{10, 10, 0, 100});
		uploader.MarkDirty(OverlayRect{10, 10, 100, 0});
		CHECK(uploader.PendingRegions() == 0);
	}
}

TEST_CASE("W05-006 a resize or a mode entry forces a full upload")
{
	OverlayUploader uploader = Ready();

	SECTION("a resize discards the dirt it made irrelevant")
	{
		uploader.MarkDirty(OverlayRect{10, 10, 100, 100});
		REQUIRE(uploader.Resize(800, 600));
		CHECK(uploader.PendingRegions() == 0);
		CHECK(uploader.WantsFullUpload());

		const UploadPlan plan = uploader.PlanFrame();
		CHECK(plan.full);
		REQUIRE(plan.regions.size() == 1);
		CHECK(plan.regions[0].width == 800);
		CHECK(plan.regions[0].height == 600);
		CHECK(plan.bytes == 800ull * 600 * 4);

		/* And the frame after it is quiet again. */
		CHECK(uploader.PlanFrame().IsEmpty());
	}

	SECTION("entering the mode does the same without a resize")
	{
		uploader.MarkDirty(OverlayRect{10, 10, 100, 100});
		uploader.RequireFullUpload();
		CHECK(uploader.PendingRegions() == 0);
		const UploadPlan plan = uploader.PlanFrame();
		CHECK(plan.full);
		CHECK(plan.bytes == FULL_BYTES);
	}

	SECTION("a resize to nothing is refused and changes nothing")
	{
		const World3D::Backend::Status status = uploader.Resize(0, 600);
		REQUIRE_FALSE(status);
		CHECK(status.GetError().Category() == ErrorCategory::InvalidData);
		CHECK(uploader.Width() == WIDTH);
	}
}

TEST_CASE("W05-006 too many regions collapse into one bounding box")
{
	OverlayUploader uploader = Ready();

	/* Scatter more separate rectangles than the uploader will call for. */
	for (size_t index = 0; index <= MAX_UPLOAD_REGIONS; ++index) {
		uploader.MarkDirty(OverlayRect{static_cast<int32_t>(index) * 80, 0, 20, 20});
	}

	const UploadPlan plan = uploader.PlanFrame();
	REQUIRE(plan.regions.size() == 1);
	CHECK_FALSE(plan.full);
	CHECK(plan.regions[0].left == 0);
	CHECK(plan.regions[0].top == 0);
	CHECK(plan.regions[0].width == static_cast<int32_t>(MAX_UPLOAD_REGIONS) * 80 + 20);
	CHECK(plan.regions[0].height == 20);
}

TEST_CASE("W05-006 a region's rows are read at the overlay's own pitch")
{
	OverlayPalette palette;
	for (size_t index = 0; index < 256; ++index) {
		palette.SetEntry(static_cast<uint8_t>(index), OverlayColour{static_cast<uint8_t>(index), static_cast<uint8_t>(255 - index), static_cast<uint8_t>(index / 2)});
	}

	constexpr uint32_t W = 32;
	constexpr uint32_t H = 24;
	std::vector<uint8_t> indices(static_cast<size_t>(W) * H);
	for (size_t at = 0; at < indices.size(); ++at) indices[at] = static_cast<uint8_t>(at % 256);

	OverlayBuffer buffer;
	REQUIRE(buffer.Resize(SurfaceExtent{W, H, W, H}));
	REQUIRE(ConvertPalettedToOverlay(PalettedSource{indices.data(), W, H, W}, palette, {}, buffer));

	OverlayUploader uploader = Ready(W, H);
	const OverlayRect region{5, 7, 11, 9};
	uploader.MarkDirty(region);
	const UploadPlan plan = uploader.PlanFrame();
	REQUIRE(plan.regions.size() == 1);

	/* Copy the region out exactly as an upload would, then compare it with the
	 * overlay read pixel by pixel. */
	const std::span<const uint8_t> pixels = buffer.Pixels();
	std::vector<uint8_t> payload;
	for (int32_t row = 0; row < region.height; ++row) {
		const size_t offset = OverlayRowOffset(buffer, region, row);
		REQUIRE(offset + OverlayRowBytes(region) <= pixels.size());
		payload.insert(payload.end(), pixels.begin() + offset, pixels.begin() + offset + OverlayRowBytes(region));
	}
	REQUIRE(payload.size() == plan.bytes);

	for (int32_t y = 0; y < region.height; ++y) {
		for (int32_t x = 0; x < region.width; ++x) {
			const std::span<const uint8_t> expected = OverlayPixel(buffer, region.left + x, region.top + y);
			const size_t at = (static_cast<size_t>(y) * region.width + x) * 4;
			INFO("region pixel " << x << "," << y);
			CHECK(payload[at + 0] == expected[0]);
			CHECK(payload[at + 1] == expected[1]);
			CHECK(payload[at + 2] == expected[2]);
			CHECK(payload[at + 3] == expected[3]);
		}
	}
}

TEST_CASE("W05-006 a plan covers every dirty pixel exactly once")
{
	constexpr uint32_t W = 64;
	constexpr uint32_t H = 48;
	Lcg random{0x5EED5EEDu};

	uint64_t planned_bytes = 0;
	uint64_t dirty_pixels = 0;

	for (int frame = 0; frame < 200; ++frame) {
		OverlayUploader uploader = Ready(W, H);
		std::vector<uint8_t> wanted(static_cast<size_t>(W) * H, 0);

		const uint32_t count = 1 + random.Next(8);
		for (uint32_t index = 0; index < count; ++index) {
			const int32_t left = static_cast<int32_t>(random.Next(W));
			const int32_t top = static_cast<int32_t>(random.Next(H));
			const int32_t width = 1 + static_cast<int32_t>(random.Next(20));
			const int32_t height = 1 + static_cast<int32_t>(random.Next(16));
			uploader.MarkDirty(OverlayRect{left, top, width, height});
			for (int32_t y = top; y < std::min<int32_t>(top + height, H); ++y) {
				for (int32_t x = left; x < std::min<int32_t>(left + width, W); ++x) wanted[static_cast<size_t>(y) * W + x] = 1;
			}
		}

		const UploadPlan plan = uploader.PlanFrame();
		REQUIRE(OverlayUploader::AreDisjoint(plan.regions));

		std::vector<uint8_t> covered(static_cast<size_t>(W) * H, 0);
		for (const OverlayRect &region : plan.regions) {
			REQUIRE(region.left >= 0);
			REQUIRE(region.top >= 0);
			REQUIRE(region.left + region.width <= static_cast<int32_t>(W));
			REQUIRE(region.top + region.height <= static_cast<int32_t>(H));
			for (int32_t y = region.top; y < region.top + region.height; ++y) {
				for (int32_t x = region.left; x < region.left + region.width; ++x) {
					const size_t at = static_cast<size_t>(y) * W + x;
					REQUIRE(covered[at] == 0); ///< Disjoint, so never twice.
					covered[at] = 1;
				}
			}
		}

		for (size_t at = 0; at < wanted.size(); ++at) {
			if (wanted[at] != 0) REQUIRE(covered[at] == 1);
		}

		dirty_pixels += static_cast<uint64_t>(std::count(wanted.begin(), wanted.end(), 1));
		planned_bytes += plan.bytes;
	}

	/* The plans are not allowed to be lazy: uploading the whole overlay every
	 * frame would also cover every dirty pixel, so hold the total payload below
	 * a quarter of what that would have cost. */
	const uint64_t whole_overlay = 200ull * W * H * 4;
	INFO("planned " << planned_bytes << " bytes for " << dirty_pixels << " dirty pixels, against " << whole_overlay);
	CHECK(planned_bytes < whole_overlay / 4);
	CHECK(planned_bytes >= dirty_pixels * 4);
}

TEST_CASE("W05-006 the uploader describes what it has done")
{
	OverlayUploader uploader = Ready(800, 600);
	uploader.MarkDirty(OverlayRect{0, 0, 10, 10});
	uploader.PlanFrame();
	const std::string description = uploader.Describe();
	CHECK(description.find("800x600") != std::string::npos);
	CHECK(description.find("2 frames") != std::string::npos);
	CHECK(description.find("1 full") != std::string::npos);
}
