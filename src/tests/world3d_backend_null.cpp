/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_null.cpp Tests for the headless null render backend (W04-006). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/null_backend.h"

#include <string>

#include "../safeguards.h"

using World3D::Backend::ErrorCategory;
using World3D::Backend::IRenderBackend;
using World3D::Backend::LifecycleState;
using World3D::Backend::MeshHandle;
using World3D::Backend::NullRenderBackend;
using World3D::Backend::QualityPreset;
using World3D::Backend::RendererConfig;
using World3D::Backend::Status;
using World3D::Backend::SurfaceExtent;
using World3D::Backend::TextureHandle;

namespace {

constexpr SurfaceExtent WINDOW_2X{800, 600, 1600, 1200};
constexpr SurfaceExtent WINDOW_1X{1024, 768, 1024, 768};

/** Drives one backend through every legal path of the W04-002 lifecycle. */
void DriveEveryLegalPath(NullRenderBackend &backend)
{
	REQUIRE(backend.Initialize(WINDOW_2X));

	/* A full frame, then a frame without a GUI pass. */
	REQUIRE(backend.BeginFrame());
	REQUIRE(backend.Submit());
	REQUIRE(backend.CompositeGui());
	REQUIRE(backend.EndFrame());
	REQUIRE(backend.BeginFrame());
	REQUIRE(backend.Submit());
	REQUIRE(backend.EndFrame());

	/* Resources appear and disappear around frames. */
	const auto mesh = backend.CreateMesh("terrain-chunk");
	REQUIRE(mesh.IsOk());
	const auto material = backend.CreateMaterial("grass");
	REQUIRE(material.IsOk());
	const auto texture = backend.CreateTexture("grass-albedo");
	REQUIRE(texture.IsOk());
	const auto instance = backend.CreateInstance("chunk-0-0");
	REQUIRE(instance.IsOk());

	REQUIRE(backend.BeginFrame());
	REQUIRE(backend.Submit());
	REQUIRE(backend.CompositeGui());
	REQUIRE(backend.EndFrame());

	REQUIRE(backend.DestroyInstance(instance.Value()));
	REQUIRE(backend.Resize(WINDOW_1X));
	REQUIRE(backend.Suspend());
	REQUIRE(backend.Resize(WINDOW_2X));
	REQUIRE(backend.Resume());
	REQUIRE(backend.DestroyTexture(texture.Value()));
	REQUIRE(backend.Shutdown());
}

}

TEST_CASE("W04-006 every legal path runs headless")
{
	NullRenderBackend backend;
	DriveEveryLegalPath(backend);

	CHECK(backend.State() == LifecycleState::ShutDown);
	CHECK(backend.FrameCount() == 3);
	/* Shutdown released whatever the caller left behind. */
	CHECK(backend.LiveMeshes() == 0);
	CHECK(backend.LiveMaterials() == 0);
	CHECK(backend.LiveTextures() == 0);
	CHECK(backend.LiveInstances() == 0);

	/* The record is the whole story of the run. */
	const std::string text = backend.RecordText();
	CHECK(text.find("Initialize 800x600 drawable 1600x1200") != std::string::npos);
	CHECK(text.find("Create mesh terrain-chunk") != std::string::npos);
	CHECK(text.find("Destroy instance") != std::string::npos);
	CHECK(text.find("EndFrame frame 3") != std::string::npos);
	CHECK(text.find("Shutdown meshes 1 materials 1 textures 0 instances 0") != std::string::npos);
}

TEST_CASE("W04-006 two runs of the same path record byte-identical output")
{
	NullRenderBackend first;
	NullRenderBackend second;
	DriveEveryLegalPath(first);
	DriveEveryLegalPath(second);

	CHECK(first.RecordText() == second.RecordText());
	CHECK(first.Record().size() == second.Record().size());
	CHECK(first.FrameCount() == second.FrameCount());
	/* A third run in the same process, interleaved with the others, matches too. */
	NullRenderBackend third;
	DriveEveryLegalPath(third);
	CHECK(third.RecordText() == first.RecordText());
	CHECK_FALSE(first.RecordText().empty());
}

TEST_CASE("W04-006 the null backend is usable through the neutral interface")
{
	NullRenderBackend concrete;
	IRenderBackend &backend = concrete;

	REQUIRE(backend.Initialize(WINDOW_1X));
	REQUIRE(backend.BeginFrame());
	REQUIRE(backend.Submit());
	REQUIRE(backend.EndFrame());
	REQUIRE(backend.Shutdown());
	CHECK(backend.State() == LifecycleState::ShutDown);
	CHECK(concrete.FrameCount() == 1);
}

TEST_CASE("W04-006 the null backend enforces the lifecycle and reports its config")
{
	RendererConfig config;
	config.msaa_samples = 4;
	config.anisotropy = 16;
	config.quality = QualityPreset::High;
	NullRenderBackend backend(config);

	/* Resources need a device: before Initialize there is none. */
	const auto too_early = backend.CreateMesh("early");
	REQUIRE_FALSE(too_early.IsOk());
	CHECK(too_early.GetError().Category() == ErrorCategory::Internal);

	const Status out_of_order = backend.Submit();
	REQUIRE_FALSE(out_of_order.IsOk());
	CHECK(out_of_order.GetError().Category() == ErrorCategory::Internal);

	REQUIRE(backend.Initialize(WINDOW_1X));
	CHECK(backend.Config().msaa_samples == 4);
	CHECK(backend.RecordText().find("msaa=4 anisotropy=16 quality=high") != std::string::npos);

	/* A stale handle is the caller's data, not its order. */
	const auto mesh = backend.CreateMesh("chunk");
	REQUIRE(mesh.IsOk());
	REQUIRE(backend.DestroyMesh(mesh.Value()));
	const Status stale = backend.DestroyMesh(mesh.Value());
	REQUIRE_FALSE(stale.IsOk());
	CHECK(stale.GetError().Category() == ErrorCategory::InvalidData);

	REQUIRE(backend.Shutdown());
	const auto too_late = backend.CreateTexture("late");
	REQUIRE_FALSE(too_late.IsOk());
	CHECK(too_late.GetError().Category() == ErrorCategory::Internal);
}

TEST_CASE("W04-006 an invalid configuration or extent stops initialisation")
{
	RendererConfig broken;
	broken.msaa_samples = 3;
	NullRenderBackend backend(broken);
	const Status rejected = backend.Initialize(WINDOW_1X);
	REQUIRE_FALSE(rejected.IsOk());
	CHECK(rejected.GetError().Category() == ErrorCategory::InvalidData);
	CHECK(backend.State() == LifecycleState::Uninitialised);
	CHECK(backend.Record().empty());

	NullRenderBackend sized;
	const Status empty = sized.Initialize(SurfaceExtent{});
	REQUIRE_FALSE(empty.IsOk());
	CHECK(empty.GetError().Category() == ErrorCategory::InvalidData);
	CHECK(sized.Record().empty());
	/* The backend is still usable with a sound extent. */
	REQUIRE(sized.Initialize(WINDOW_1X));
}

TEST_CASE("W04-006 handles from one null backend do not address another")
{
	NullRenderBackend left;
	NullRenderBackend right;
	REQUIRE(left.Initialize(WINDOW_1X));
	REQUIRE(right.Initialize(WINDOW_1X));

	const auto left_mesh = left.CreateMesh("left");
	const auto right_mesh = right.CreateMesh("right");
	REQUIRE(left_mesh.IsOk());
	REQUIRE(right_mesh.IsOk());

	REQUIRE(left.DestroyMesh(left_mesh.Value()));
	/* The same value still names a live resource in the other backend. */
	CHECK(right.LiveMeshes() == 1);
	REQUIRE(right.DestroyMesh(right_mesh.Value()));
	CHECK(right.LiveMeshes() == 0);
}
