/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_cocoa_surface.cpp Tests for the Cocoa surface adapter's conversion rules (W04-010). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../video/cocoa/world3d_cocoa_surface.h"

#include <string>
#include <thread>

#include "../safeguards.h"

using World3D::Backend::ErrorCategory;
using World3D::Backend::NativeSurface;
using World3D::Backend::SurfacePlatform;

namespace {

/** Stands in for the borrowed NSView; only its address is ever used. */
int borrowed_view_storage = 0;
void *const BORROWED_VIEW = &borrowed_view_storage;

World3DCocoaViewMetrics Metrics(double logical_width, double logical_height, double scale)
{
	World3DCocoaViewMetrics metrics;
	metrics.logical_width = logical_width;
	metrics.logical_height = logical_height;
	metrics.drawable_width = logical_width * scale;
	metrics.drawable_height = logical_height * scale;
	metrics.backing_scale = scale;
	metrics.has_window = true;
	metrics.on_main_thread = true;
	return metrics;
}

}

TEST_CASE("W04-010 a 1x and a 2x view both describe a valid surface")
{
	for (double scale : {1.0, 2.0}) {
		const auto described = World3DDescribeCocoaSurface(BORROWED_VIEW, Metrics(800, 600, scale));
		INFO("scale " << scale);
		REQUIRE(described.IsOk());
		const NativeSurface &surface = described.Value();
		CHECK(surface.handle == BORROWED_VIEW);
		CHECK(surface.platform == SurfacePlatform::MacOSMetal);
		CHECK(surface.extent.logical_width == 800);
		CHECK(surface.extent.logical_height == 600);
		CHECK(surface.extent.drawable_width == static_cast<uint32_t>(800 * scale));
		CHECK(surface.extent.drawable_height == static_cast<uint32_t>(600 * scale));
		CHECK(surface.scale == static_cast<float>(scale));
		CHECK(surface.IsValid());
	}
}

TEST_CASE("W04-010 a measurement off the main thread is refused")
{
	World3DCocoaViewMetrics metrics = Metrics(800, 600, 2.0);
	metrics.on_main_thread = false;
	const auto described = World3DDescribeCocoaSurface(BORROWED_VIEW, metrics);
	REQUIRE_FALSE(described.IsOk());
	CHECK(described.GetError().Category() == ErrorCategory::Internal);
	CHECK(described.GetError().Message().find("main thread") != std::string::npos);

	/* And the real reader reports the same fact from a worker thread. */
	World3DCocoaViewMetrics from_worker;
	std::thread worker([&] { from_worker = World3DReadCocoaViewMetrics(BORROWED_VIEW); });
	worker.join();
	CHECK_FALSE(from_worker.on_main_thread);
	CHECK(from_worker.logical_width == 0.0);
	CHECK(World3DReadCocoaViewMetrics(nullptr).on_main_thread);
}

TEST_CASE("W04-010 a view without a window or an area is refused")
{
	World3DCocoaViewMetrics windowless = Metrics(800, 600, 2.0);
	windowless.has_window = false;
	CHECK(World3DDescribeCocoaSurface(BORROWED_VIEW, windowless).GetError().Category() == ErrorCategory::InvalidData);

	CHECK(World3DDescribeCocoaSurface(nullptr, Metrics(800, 600, 2.0)).GetError().Category() == ErrorCategory::InvalidData);
	CHECK(World3DDescribeCocoaSurface(BORROWED_VIEW, Metrics(0, 600, 2.0)).GetError().Category() == ErrorCategory::InvalidData);
	CHECK(World3DDescribeCocoaSurface(BORROWED_VIEW, Metrics(800, 0, 2.0)).GetError().Category() == ErrorCategory::InvalidData);
}

TEST_CASE("W04-010 a drawable that does not follow the backing scale is refused")
{
	/* The shape of a resize race: the sizes and the scale disagree. */
	World3DCocoaViewMetrics stale = Metrics(800, 600, 2.0);
	stale.drawable_width = 800;
	const auto described = World3DDescribeCocoaSurface(BORROWED_VIEW, stale);
	REQUIRE_FALSE(described.IsOk());
	CHECK(described.GetError().Category() == ErrorCategory::InvalidData);
	CHECK(described.GetError().Message().find("does not follow") != std::string::npos);

	World3DCocoaViewMetrics wrong_scale = Metrics(800, 600, 2.0);
	wrong_scale.backing_scale = 1.0;
	CHECK_FALSE(World3DDescribeCocoaSurface(BORROWED_VIEW, wrong_scale).IsOk());

	/* Half-pixel rounding is what AppKit actually reports, and is accepted. */
	World3DCocoaViewMetrics rounded = Metrics(1439.5, 899.5, 2.0);
	const auto accepted = World3DDescribeCocoaSurface(BORROWED_VIEW, rounded);
	REQUIRE(accepted.IsOk());
	CHECK(accepted.Value().extent.logical_width == 1440);
	CHECK(accepted.Value().extent.drawable_width == 2879);
}
