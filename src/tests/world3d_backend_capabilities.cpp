/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_capabilities.cpp Tests for normalised renderer capabilities (W04-017). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/capabilities.h"
#include "../world3d/diagnostics.h"

#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::BackendApi;
using World3D::Backend::CapabilityRegistry;
using World3D::Backend::ErrorCategory;
using World3D::Backend::RendererCapabilities;
using World3D::Backend::Status;

namespace {

/** What a driver might report: unsorted, duplicated, mixed case, out of range. */
RendererCapabilities RawFake()
{
	RendererCapabilities raw;
	raw.api = BackendApi::Metal;
	raw.device = "Apple M4 Max";
	raw.driver = "Metal 3.2";
	raw.max_texture_size = 16384;
	raw.max_render_targets = 8;
	raw.max_anisotropy = 32;
	raw.msaa_sample_counts = {4, 8, 2, 4, 8};
	raw.texture_formats = {"BC7_sRGB", "RGBA8_sRGB", "bc7_srgb", "R8_Unorm"};
	raw.instancing = true;
	raw.timestamp_queries = true;
	return raw;
}

}

TEST_CASE("W04-017 the same raw capabilities always normalise to the same values")
{
	RendererCapabilities first = RawFake();
	RendererCapabilities second = RawFake();
	/* The same facts reported in another order must normalise identically. */
	second.msaa_sample_counts = {8, 8, 2, 4};
	second.texture_formats = {"r8_unorm", "RGBA8_SRGB", "BC7_sRGB"};

	first.Normalise();
	second.Normalise();

	CHECK(first.msaa_sample_counts == std::vector<uint32_t>{1, 2, 4, 8});
	CHECK(first.texture_formats == std::vector<std::string>{"bc7_srgb", "r8_unorm", "rgba8_srgb"});
	CHECK(first.msaa_sample_counts == second.msaa_sample_counts);
	CHECK(first.texture_formats == second.texture_formats);
	CHECK(first.Describe() == second.Describe());
	/* Anisotropy is clamped into the range a configuration may ask for. */
	CHECK(first.max_anisotropy == 16);

	RendererCapabilities minimal;
	minimal.max_anisotropy = 0;
	minimal.Normalise();
	CHECK(minimal.max_anisotropy == 1);
	CHECK(minimal.msaa_sample_counts == std::vector<uint32_t>{1});
}

TEST_CASE("W04-017 diagnostics and tests read identical values")
{
	CapabilityRegistry registry;
	REQUIRE(registry.Publish(RawFake()));

	const RendererCapabilities &live = registry.Get();
	/* What a support dump publishes is the same text a test reads. */
	World3D::BackendDiagnostics diagnostics;
	diagnostics.name = "OGRE-Next";
	diagnostics.api = "Metal";
	diagnostics.adapter = live.device;
	diagnostics.presentation = live.Describe();
	World3D::SetBackendDiagnostics(diagnostics);
	const auto published = World3D::GetBackendDiagnostics();
	REQUIRE(published.has_value());
	CHECK(published->presentation == live.Describe());
	CHECK(published->adapter == "Apple M4 Max");
	World3D::ClearBackendDiagnostics();

	/* Queries answer from the normalised values, whatever case is asked. */
	CHECK(live.SupportsMsaa(4));
	CHECK(live.SupportsMsaa(0)); /* No MSAA is always available. */
	CHECK(live.SupportsMsaa(1));
	CHECK_FALSE(live.SupportsMsaa(16));
	CHECK(live.SupportsFormat("BC7_sRGB"));
	CHECK(live.SupportsFormat("bc7_srgb"));
	CHECK_FALSE(live.SupportsFormat("astc_4x4"));
	CHECK(live.Describe().find("Apple M4 Max") != std::string::npos);
	CHECK(live.Describe().find("msaa 1/2/4/8") != std::string::npos);
}

TEST_CASE("W04-017 capabilities are frozen after initialisation")
{
	CapabilityRegistry registry;
	CHECK_FALSE(registry.IsPublished());
	REQUIRE(registry.Publish(RawFake()));
	CHECK(registry.IsPublished());
	CHECK(registry.Publications() == 1);
	const RendererCapabilities before = registry.Get();

	RendererCapabilities different = RawFake();
	different.device = "Some other GPU";
	const Status rejected = registry.Publish(different);
	REQUIRE_FALSE(rejected.IsOk());
	CHECK(rejected.GetError().Category() == ErrorCategory::Internal);
	CHECK(rejected.GetError().Message().find("frozen") != std::string::npos);
	/* Nothing changed under the caller. */
	CHECK(registry.Get() == before);
	CHECK(registry.Publications() == 1);
}

TEST_CASE("W04-017 a device recreation refreshes the values exactly once")
{
	CapabilityRegistry registry;
	REQUIRE(registry.Publish(RawFake()));
	const RendererCapabilities before = registry.Get();

	RendererCapabilities replacement = RawFake();
	replacement.device = "Apple M4";
	replacement.msaa_sample_counts = {2, 4};
	replacement.max_texture_size = 8192;
	REQUIRE(registry.DeviceRecreated(replacement));

	CHECK(registry.Publications() == 2);
	CHECK(registry.Get() != before);
	CHECK(registry.Get().device == "Apple M4");
	CHECK(registry.Get().max_texture_size == 8192);
	/* The replacement is normalised like any other publication. */
	CHECK(registry.Get().msaa_sample_counts == std::vector<uint32_t>{1, 2, 4});
	CHECK_FALSE(registry.Get().SupportsMsaa(8));

	/* An ordinary publish is still refused afterwards. */
	CHECK_FALSE(registry.Publish(RawFake()).IsOk());
	CHECK(registry.Publications() == 2);

	/* A recreation before anything was published is a defect. */
	CapabilityRegistry empty;
	const Status too_early = empty.DeviceRecreated(RawFake());
	REQUIRE_FALSE(too_early.IsOk());
	CHECK(too_early.GetError().Category() == ErrorCategory::Internal);

	/* After a shutdown the registry starts over. */
	registry.Clear();
	CHECK_FALSE(registry.IsPublished());
	REQUIRE(registry.Publish(RawFake()));
	CHECK(registry.Publications() == 3);
}
