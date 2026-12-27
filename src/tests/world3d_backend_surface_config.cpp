/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_surface_config.cpp Tests for the native-surface descriptor (W04-003) and the renderer configuration (W04-004). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/config.h"
#include "../world3d/backend/native_surface.h"

#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::BackendApi;
using World3D::Backend::BackendApiName;
using World3D::Backend::ErrorCategory;
using World3D::Backend::IsSupportedMsaaSampleCount;
using World3D::Backend::NativeSurface;
using World3D::Backend::QualityPreset;
using World3D::Backend::RendererConfig;
using World3D::Backend::Status;
using World3D::Backend::SurfaceExtent;
using World3D::Backend::SurfacePlatform;
using World3D::Backend::SurfacePlatformName;
using World3D::Backend::VsyncMode;

namespace {

/** Stands in for a window the system owns: it notices if anyone frees it. */
struct OwnedWindow {
	static inline int live = 0;
	int token = 0;

	OwnedWindow() { ++live; }
	~OwnedWindow() { --live; }
	OwnedWindow(const OwnedWindow &) = delete;
	OwnedWindow &operator=(const OwnedWindow &) = delete;
};

NativeSurface MakeSurface(OwnedWindow &window, uint32_t logical_width, uint32_t logical_height, float scale)
{
	NativeSurface surface;
	surface.handle = &window;
	surface.platform = SurfacePlatform::MacOSMetal;
	surface.scale = scale;
	surface.extent = {logical_width, logical_height, static_cast<uint32_t>(static_cast<float>(logical_width) * scale), static_cast<uint32_t>(static_cast<float>(logical_height) * scale)};
	return surface;
}

}

TEST_CASE("W04-003 a surface descriptor releases nothing it points at")
{
	OwnedWindow window;
	REQUIRE(OwnedWindow::live == 1);
	{
		NativeSurface surface = MakeSurface(window, 800, 600, 2.0f);
		REQUIRE(surface.IsValid());
		{
			/* Copies are free and carry no ownership. */
			const NativeSurface copy = surface;
			const NativeSurface assigned = copy;
			CHECK(copy == surface);
			CHECK(assigned == surface);
			CHECK(assigned.handle == &window);
		}
		CHECK(OwnedWindow::live == 1);
	}
	/* The descriptors are gone; the window the system owns is untouched. */
	CHECK(OwnedWindow::live == 1);
	CHECK(window.token == 0);
}

TEST_CASE("W04-003 a descriptor is valid only when handle, extent and scale agree")
{
	OwnedWindow window;
	CHECK(MakeSurface(window, 800, 600, 1.0f).IsValid());
	CHECK(MakeSurface(window, 800, 600, 2.0f).IsValid());
	CHECK(MakeSurface(window, 1440, 900, 2.0f).IsValid());

	/* No handle: nothing to present to. */
	NativeSurface handleless = MakeSurface(window, 800, 600, 2.0f);
	handleless.handle = nullptr;
	CHECK_FALSE(handleless.IsValid());

	/* Empty window. */
	CHECK_FALSE(MakeSurface(window, 0, 600, 1.0f).IsValid());
	CHECK_FALSE(MakeSurface(window, 800, 0, 1.0f).IsValid());

	/* A drawable that does not follow the scale: the usual resize race. */
	NativeSurface stale = MakeSurface(window, 800, 600, 2.0f);
	stale.extent.drawable_width = 800;
	CHECK_FALSE(stale.IsValid());
	NativeSurface mismatched_scale = MakeSurface(window, 800, 600, 2.0f);
	mismatched_scale.scale = 1.0f;
	CHECK_FALSE(mismatched_scale.IsValid());

	/* Scales outside what a display reports. */
	NativeSurface shrunk = MakeSurface(window, 800, 600, 2.0f);
	shrunk.scale = 0.5f;
	CHECK_FALSE(shrunk.IsValid());
	NativeSurface absurd = MakeSurface(window, 800, 600, 2.0f);
	absurd.scale = 9.0f;
	CHECK_FALSE(absurd.IsValid());

	/* Every platform has a distinct, non-empty name. */
	std::vector<std::string_view> names;
	for (SurfacePlatform platform : {SurfacePlatform::MacOSMetal, SurfacePlatform::WindowsD3D11, SurfacePlatform::LinuxOpenGL}) {
		names.push_back(SurfacePlatformName(platform));
		CHECK_FALSE(names.back().empty());
	}
	std::sort(names.begin(), names.end());
	CHECK(std::adjacent_find(names.begin(), names.end()) == names.end());
}

TEST_CASE("W04-004 every configuration default is what a new installation runs")
{
	const RendererConfig config;
	CHECK(config.api == BackendApi::Auto);
	CHECK_FALSE(config.validation);
	CHECK(config.vsync == VsyncMode::On);
	CHECK(config.msaa_samples == 0);
	CHECK(config.anisotropy == 8);
	CHECK(config.quality == QualityPreset::Default);
	CHECK(config.resource_path.empty());
	CHECK(config.Validate().IsOk());
	/* Defaults are a value, not a construction side effect. */
	CHECK(config == RendererConfig{});
}

TEST_CASE("W04-004 MSAA accepts 0, 2, 4 and 8 and rejects everything else")
{
	for (uint32_t samples : {0u, 2u, 4u, 8u}) {
		CHECK(IsSupportedMsaaSampleCount(samples));
		RendererConfig config;
		config.msaa_samples = samples;
		INFO("msaa " << samples);
		CHECK(config.Validate().IsOk());
	}
	for (uint32_t samples : {1u, 3u, 5u, 6u, 7u, 16u, 32u, 4096u}) {
		CHECK_FALSE(IsSupportedMsaaSampleCount(samples));
		RendererConfig config;
		config.msaa_samples = samples;
		const Status status = config.Validate();
		INFO("msaa " << samples);
		REQUIRE_FALSE(status.IsOk());
		CHECK(status.GetError().Category() == ErrorCategory::InvalidData);
		CHECK(status.GetError().Message().find("MSAA") != std::string::npos);
	}
}

TEST_CASE("W04-004 anisotropy accepts 1 to 16 and rejects outside it")
{
	for (uint32_t anisotropy = 1; anisotropy <= 16; ++anisotropy) {
		RendererConfig config;
		config.anisotropy = anisotropy;
		INFO("anisotropy " << anisotropy);
		CHECK(config.Validate().IsOk());
	}
	for (uint32_t anisotropy : {0u, 17u, 64u, 1000u}) {
		RendererConfig config;
		config.anisotropy = anisotropy;
		const Status status = config.Validate();
		INFO("anisotropy " << anisotropy);
		REQUIRE_FALSE(status.IsOk());
		CHECK(status.GetError().Category() == ErrorCategory::InvalidData);
		CHECK(status.GetError().Message().find("anisotropy") != std::string::npos);
	}
}

TEST_CASE("W04-004 an out-of-range setting is rejected before anything is created")
{
	/* Stands in for the engine: every object a creation would make is counted,
	 * so "nothing was created" is observed rather than assumed. */
	int created = 0;
	const auto create = [&created](const RendererConfig &config) -> Status {
		const Status valid = config.Validate();
		if (!valid) return valid;
		++created;
		return Status::Ok();
	};

	RendererConfig bad;
	bad.msaa_samples = 3;
	bad.anisotropy = 17;
	const Status rejected = create(bad);
	REQUIRE_FALSE(rejected.IsOk());
	CHECK(rejected.GetError().Category() == ErrorCategory::InvalidData);
	CHECK(created == 0);

	/* The first failing field decides the message, and validation is pure: the
	 * same configuration validates the same way every time. */
	CHECK(bad.Validate().GetError().Message() == rejected.GetError().Message());
	CHECK(created == 0);

	REQUIRE(create(RendererConfig{}).IsOk());
	CHECK(created == 1);
}

TEST_CASE("W04-004 every enumerated value has a distinct, non-empty name")
{
	std::vector<std::string_view> names;
	for (BackendApi api : {BackendApi::Auto, BackendApi::Metal, BackendApi::Direct3D11, BackendApi::OpenGL3Plus, BackendApi::Null}) {
		names.push_back(BackendApiName(api));
		CHECK_FALSE(names.back().empty());
		RendererConfig config;
		config.api = api;
		CHECK(config.Validate().IsOk());
	}
	std::sort(names.begin(), names.end());
	CHECK(std::adjacent_find(names.begin(), names.end()) == names.end());

	for (VsyncMode mode : {VsyncMode::Off, VsyncMode::On, VsyncMode::Adaptive}) {
		RendererConfig config;
		config.vsync = mode;
		CHECK(config.Validate().IsOk());
		CHECK_FALSE(World3D::Backend::VsyncModeName(mode).empty());
	}
	for (QualityPreset preset : {QualityPreset::Low, QualityPreset::Default, QualityPreset::High}) {
		RendererConfig config;
		config.quality = preset;
		CHECK(config.Validate().IsOk());
		CHECK_FALSE(World3D::Backend::QualityPresetName(preset).empty());
	}
}
