/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_snapshot_interpolation.cpp Authoritative bounded transform fixtures. */
#include "../world3d/snapshot/interpolation.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include <limits>

using namespace World3D::Snapshot;

namespace {
VehicleRecord VehicleAt(SourcePosition p, Facing facing)
{
	VehicleRecord v; v.key = {World3D::RenderObjectCategory::Vehicle, 0, 1}; v.position = p; v.direction = facing; return v;
}
const SnapshotTiming Before{1, 100, false, 100}, After{2, 200, false, 100};
}

TEST_CASE("W07-013 positions and eight-direction headings use the shortest authoritative segment")
{
	auto a = VehicleAt({0, 0, 0}, Facing::NW), b = VehicleAt({16, 16, 32}, Facing::N);
	const auto half = Interpolate(&a, &b, Before, After, 250);
	REQUIRE(half); CHECK(half->position == std::array<double, 3>{8, 8, 16});
	CHECK(half->facing_steps == 7.5);
	a.direction = Facing::N; b.direction = Facing::NW;
	CHECK(Interpolate(&a, &b, Before, After, 250)->facing_steps == 7.5);
	a.direction = Facing::S; b.direction = Facing::N;
	CHECK(Interpolate(&a, &b, Before, After, 250)->facing_steps == 6);
	const SnapshotTiming slow_before{1, 1000, false, 100}, slow_after{2, 2000, false, 100};
	for (uint64_t time = 2000; time <= 3000; ++time) {
		const auto r = Interpolate(&a, &b, slow_before, slow_after, time);
		CHECK(r->position[0] >= 0); CHECK(r->position[0] <= 16);
		CHECK(r->position[1] >= 0); CHECK(r->position[1] <= 16);
		CHECK(r->position[2] >= 0); CHECK(r->position[2] <= 32);
	}
	CHECK(a.position.x == 0); CHECK(b.position.x == 16);
}

TEST_CASE("W07-013 teleport threshold uses real source units and safe widened arithmetic")
{
	auto a = VehicleAt({}, Facing::N), b = VehicleAt({32, 0, 0}, Facing::E);
	CHECK(Interpolate(&a, &b, Before, After, 250)->position[0] == 16);
	b.position.x = 33; CHECK(Interpolate(&a, &b, Before, After, 250)->position[0] == 33);
	b.position = {0, 0, 64}; CHECK(Interpolate(&a, &b, Before, After, 250)->position[2] == 32);
	b.position.z = 65; CHECK(Interpolate(&a, &b, Before, After, 250)->position[2] == 65);
	b.position = {16, 0, 0}; CHECK(Interpolate(&a, &b, Before, After, 250, true)->position[0] == 16);
	a.position.x = INT32_MIN; b.position.x = INT32_MAX;
	CHECK(Interpolate(&a, &b, Before, After, 250)->position[0] == double(INT32_MAX));
}

TEST_CASE("W07-013 lifetime deletion pause and unknown heading never invent motion or fading")
{
	auto a = VehicleAt({}, Facing::N), b = VehicleAt({16, 0, 0}, Facing::Unknown);
	CHECK_FALSE(Interpolate(&a, static_cast<const VehicleRecord *>(nullptr), Before, After, 250));
	CHECK(Interpolate(static_cast<const VehicleRecord *>(nullptr), &b, Before, After, 250)->position[0] == 16);
	CHECK_FALSE(Interpolate(&a, &b, Before, After, 250)->facing_steps);
	b.key.generation = 2; CHECK(Interpolate(&a, &b, Before, After, 250)->position[0] == 16);
	b.key = a.key; b.key.category = World3D::RenderObjectCategory::Effect;
	CHECK(Interpolate(&a, &b, Before, After, 250)->position[0] == 16);
	b.key = a.key; auto paused = After; paused.paused = true;
	CHECK(Interpolate(&a, &b, Before, paused, 250)->position[0] == 16);
	CHECK(Interpolate(&a, &b, Before, paused, UINT64_MAX)->position[0] == 16);
	EffectRecord e, f; e.key = f.key = {World3D::RenderObjectCategory::Effect, 7, 1};
	e.direction = Facing::N; f.direction = Facing::E; f.position.x = 16;
	const auto effect = Interpolate(&e, &f, Before, After, 250);
	REQUIRE(effect); CHECK(effect->position[0] == 8); CHECK(effect->facing_steps == 1);
}
