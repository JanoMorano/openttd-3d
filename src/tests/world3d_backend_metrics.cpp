/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_metrics.cpp Tests for the renderer metrics and leak counters (W04-022). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/metrics.h"
#include "../world3d/backend/null_backend.h"

#include <chrono>
#include <string>

#include "../safeguards.h"

using World3D::Backend::Error;
using World3D::Backend::ErrorCategory;
using World3D::Backend::RendererMetrics;
using World3D::Backend::ResourceKind;
using World3D::Backend::SurfaceExtent;

namespace {

constexpr SurfaceExtent WINDOW{800, 600, 1600, 1200};

constexpr std::array<ResourceKind, 4> ALL_KINDS = {ResourceKind::Mesh, ResourceKind::Material, ResourceKind::Texture, ResourceKind::Instance};

}

TEST_CASE("W04-022 one hundred lifecycle cycles drain every live count")
{
	RendererMetrics metrics;

	for (int cycle = 0; cycle < 100; ++cycle) {
		INFO("cycle " << cycle);
		World3D::Backend::NullRenderBackend backend;
		REQUIRE(backend.Initialize(WINDOW));

		/* A handful of resources of every family, as a frame would make. */
		const auto mesh = backend.CreateMesh("chunk");
		const auto material = backend.CreateMaterial("grass");
		const auto texture = backend.CreateTexture("grass-albedo");
		const auto instance = backend.CreateInstance("chunk-0-0");
		REQUIRE(mesh.IsOk());
		REQUIRE(material.IsOk());
		REQUIRE(texture.IsOk());
		REQUIRE(instance.IsOk());
		for (ResourceKind kind : ALL_KINDS) metrics.Created(kind);
		CHECK(metrics.Live(ResourceKind::Mesh) == 1);

		REQUIRE(backend.BeginFrame());
		REQUIRE(backend.Submit());
		REQUIRE(backend.EndFrame());
		metrics.FramePresented();

		REQUIRE(backend.Resize(SurfaceExtent{1024, 768, 2048, 1536}));
		metrics.TargetsRebuilt();

		/* Shutdown releases what the caller left behind, and the counters
		 * follow the same path. */
		REQUIRE(backend.DestroyMesh(mesh.Value()));
		REQUIRE(backend.DestroyMaterial(material.Value()));
		REQUIRE(backend.DestroyTexture(texture.Value()));
		REQUIRE(backend.DestroyInstance(instance.Value()));
		for (ResourceKind kind : ALL_KINDS) metrics.Destroyed(kind);
		REQUIRE(backend.Shutdown());

		CHECK(metrics.IsDrained());
		CHECK(backend.LiveMeshes() == 0);
	}

	/* Nothing accumulated across a hundred cycles. */
	CHECK(metrics.IsDrained());
	for (ResourceKind kind : ALL_KINDS) {
		INFO(World3D::Backend::ResourceKindName(kind));
		CHECK(metrics.Live(kind) == 0);
		CHECK(metrics.TotalCreated(kind) == 100);
		CHECK(metrics.TotalDestroyed(kind) == 100);
	}
	CHECK(metrics.Frames() == 100);
	CHECK(metrics.Rebuilds() == 100);
	CHECK(metrics.Failures() == 0);
	CHECK_FALSE(metrics.LastError().has_value());
}

TEST_CASE("W04-022 the last error is retained and readable")
{
	RendererMetrics metrics;
	CHECK_FALSE(metrics.LastError().has_value());

	metrics.Failed(Error(ErrorCategory::DeviceLost, "the drawable was lost", Error(ErrorCategory::Internal, "nextDrawable returned nil")));
	REQUIRE(metrics.LastError().has_value());
	CHECK(metrics.LastError()->Category() == ErrorCategory::DeviceLost);
	CHECK(metrics.LastError()->Depth() == 2);
	CHECK(metrics.Failures() == 1);
	CHECK(metrics.Describe().find("nextDrawable returned nil") != std::string::npos);

	/* A later failure replaces it; the count keeps rising. */
	metrics.Failed(Error(ErrorCategory::MissingResource, "shader missing"));
	CHECK(metrics.LastError()->Category() == ErrorCategory::MissingResource);
	CHECK(metrics.Failures() == 2);

	/* Resetting the counters keeps the last error: it is what a support dump
	 * is about, and the shutdown that follows is usually because of it. */
	metrics.ResetCounters();
	CHECK(metrics.IsDrained());
	CHECK(metrics.Frames() == 0);
	REQUIRE(metrics.LastError().has_value());
	CHECK(metrics.LastError()->Category() == ErrorCategory::MissingResource);
	CHECK(metrics.Failures() == 2);
}

TEST_CASE("W04-022 recovery and rebuild counters follow what happened")
{
	RendererMetrics metrics;
	metrics.RecoveryAttempted();
	metrics.RecoverySucceeded();
	metrics.RecoveryAttempted();
	CHECK(metrics.RecoveryAttempts() == 2);
	CHECK(metrics.Recoveries() == 1);
	CHECK(metrics.Describe().find("recoveries 1/2") != std::string::npos);

	for (int rebuild = 0; rebuild < 7; ++rebuild) metrics.TargetsRebuilt();
	CHECK(metrics.Rebuilds() == 7);

	/* A destroy of something that was never created cannot make a count
	 * negative; it stays at zero and is still counted as a destroy. */
	metrics.Destroyed(ResourceKind::Mesh);
	CHECK(metrics.Live(ResourceKind::Mesh) == 0);
	CHECK(metrics.TotalDestroyed(ResourceKind::Mesh) == 1);
}

TEST_CASE("W04-022 counting costs nothing measurable")
{
	/* The counters are plain integer adds next to work that allocates GPU
	 * resources. The bound here is deliberately generous: what it rules out is
	 * a counter that allocates, locks or formats on the hot path. */
	using Clock = std::chrono::steady_clock;
	constexpr int ROUNDS = 1'000'000;

	RendererMetrics metrics;
	const Clock::time_point started = Clock::now();
	for (int round = 0; round < ROUNDS; ++round) {
		metrics.Created(ResourceKind::Mesh);
		metrics.FramePresented();
		metrics.Destroyed(ResourceKind::Mesh);
	}
	const auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(Clock::now() - started);

	CHECK(metrics.Frames() == ROUNDS);
	CHECK(metrics.IsDrained());
	/* Three million counter operations in well under a frame's worth of a
	 * 60 Hz budget would be 16 ms; allow ten times that for a loaded machine. */
	INFO("three million counter operations took " << elapsed.count() << " us");
	CHECK(elapsed.count() < 160'000);
}
