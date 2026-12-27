/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_overlay_buffer.cpp Tests for the GUI overlay backing storage (W05-004). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/overlay_buffer.h"

#include <string>

#include "../safeguards.h"

using World3D::Backend::ErrorCategory;
using World3D::Backend::OverlayBuffer;
using World3D::Backend::OVERLAY_BYTES_PER_PIXEL;
using World3D::Backend::Status;
using World3D::Backend::SurfaceExtent;

namespace {

constexpr SurfaceExtent WINDOW_2X{800, 600, 1600, 1200};
constexpr SurfaceExtent WINDOW_1X{1024, 768, 1024, 768};

}

TEST_CASE("W05-004 the buffer is sized to the drawable and starts transparent")
{
	OverlayBuffer buffer;
	CHECK_FALSE(buffer.IsAllocated());
	CHECK(buffer.Size() == 0);
	CHECK(buffer.IsAligned());

	REQUIRE(buffer.Resize(WINDOW_2X));
	/* Device pixels, not points: an overlay sized in points would have to be
	 * resampled, which is the blur the classic GUI must not acquire. */
	CHECK(buffer.Width() == 1600);
	CHECK(buffer.Height() == 1200);
	CHECK(buffer.Size() == static_cast<size_t>(1600) * 1200 * OVERLAY_BYTES_PER_PIXEL);
	CHECK(buffer.Pitch() == static_cast<size_t>(1600) * OVERLAY_BYTES_PER_PIXEL);
	CHECK(buffer.IsAligned());
	CHECK(buffer.IsFullyTransparent());
	CHECK(buffer.Allocations() == 1);
}

TEST_CASE("W05-004 a resize to the same size keeps the allocation")
{
	OverlayBuffer buffer;
	REQUIRE(buffer.Resize(WINDOW_2X));
	const uint8_t *before = buffer.Pixels().data();

	/* A window being dragged reports its size again and again. */
	for (int repeat = 0; repeat < 50; ++repeat) REQUIRE(buffer.Resize(WINDOW_2X));
	CHECK(buffer.Allocations() == 1);
	CHECK(buffer.Pixels().data() == before);

	/* A different size reallocates once and starts transparent again. */
	buffer.Pixels()[0] = 0xFF;
	CHECK_FALSE(buffer.IsFullyTransparent());
	REQUIRE(buffer.Resize(WINDOW_1X));
	CHECK(buffer.Allocations() == 2);
	CHECK(buffer.Width() == 1024);
	CHECK(buffer.Height() == 768);
	CHECK(buffer.IsFullyTransparent());

	/* Coming back to the first size is a third allocation, not a resurrection
	 * of the first one. */
	REQUIRE(buffer.Resize(WINDOW_2X));
	CHECK(buffer.Allocations() == 3);
	CHECK(buffer.IsFullyTransparent());
}

TEST_CASE("W05-004 writing and clearing keep the buffer usable")
{
	OverlayBuffer buffer;
	REQUIRE(buffer.Resize(SurfaceExtent{4, 2, 8, 4}));
	CHECK(buffer.Size() == 8 * 4 * 4);

	for (uint8_t &value : buffer.Pixels()) value = 0x7F;
	CHECK_FALSE(buffer.IsFullyTransparent());
	buffer.Clear();
	CHECK(buffer.IsFullyTransparent());
	/* Clearing is not a reallocation. */
	CHECK(buffer.Allocations() == 1);
	CHECK(buffer.IsAllocated());
}

TEST_CASE("W05-004 shutdown releases the storage and leaves nothing behind")
{
	OverlayBuffer buffer;
	REQUIRE(buffer.Resize(WINDOW_2X));
	CHECK(buffer.IsAllocated());

	buffer.Release();
	CHECK_FALSE(buffer.IsAllocated());
	CHECK(buffer.Size() == 0);
	CHECK(buffer.Width() == 0);
	CHECK(buffer.Height() == 0);
	CHECK(buffer.Releases() == 1);
	/* Releasing twice is not a second release of anything. */
	buffer.Release();
	CHECK(buffer.Releases() == 1);

	/* Every allocation has been released: allocations and releases agree
	 * across a full cycle. */
	OverlayBuffer cycled;
	for (int cycle = 0; cycle < 20; ++cycle) {
		REQUIRE(cycled.Resize(WINDOW_2X));
		cycled.Release();
	}
	CHECK(cycled.Allocations() == 20);
	CHECK(cycled.Releases() == 20);
	CHECK_FALSE(cycled.IsAllocated());
}

TEST_CASE("W05-004 an impossible extent is rejected as data")
{
	OverlayBuffer buffer;
	for (const SurfaceExtent &bad : {SurfaceExtent{}, SurfaceExtent{800, 600, 0, 0}, SurfaceExtent{0, 0, 1600, 1200}}) {
		const Status status = buffer.Resize(bad);
		REQUIRE_FALSE(status.IsOk());
		CHECK(status.GetError().Category() == ErrorCategory::InvalidData);
	}
	CHECK_FALSE(buffer.IsAllocated());

	/* Beyond what the upload path admits, it is data rather than an
	 * allocation the machine cannot serve. */
	const Status enormous = buffer.Resize(SurfaceExtent{20000, 20000, 20000, 20000});
	REQUIRE_FALSE(enormous.IsOk());
	CHECK(enormous.GetError().Category() == ErrorCategory::InvalidData);
	CHECK(enormous.GetError().Message().find("more than the") != std::string::npos);
	CHECK(buffer.Allocations() == 0);
}
