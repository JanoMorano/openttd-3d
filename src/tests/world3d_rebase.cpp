/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_rebase.cpp Render-origin precision and continuity fixtures. */

#include "../world3d/math/rebase.h"
#include "../world3d/coordinate.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include <limits>

using namespace World3D;

TEST_CASE("W06-003 rebase threshold is eight chunks with signed boundary snapping")
{
	WorldRebase rebase;
	CHECK_FALSE(rebase.Update({127.5f, 10, -127.5f}));
	CHECK(rebase.Update({128, 10, -127.5f}));
	CHECK(rebase.Origin().x == 128);
	CHECK(rebase.Origin().y == 0);
	CHECK(rebase.Origin().z == -128);
	CHECK_FALSE(rebase.Update({128, 10, -127.5f}));
	CHECK(rebase.Update({-0.5f, 10, -127.5f}));
	CHECK(rebase.Origin().x == -16);
	CHECK(rebase.Origin().z == -128);
	for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
		CHECK_FALSE(rebase.Update({bad, 0, 0}));
		CHECK_FALSE(rebase.Update({0, bad, 0}));
		CHECK_FALSE(rebase.Update({0, 0, bad}));
		CHECK(rebase.Origin().x == -16);
		CHECK(rebase.Origin().z == -128);
	}
}

TEST_CASE("W06-003 maximum map vertices and camera relative positions survive rebasing")
{
	WorldRebase rebase;
	const Vec3 point{4095.5f, 63.75f, 4095.25f};
	const auto tile = WorldTransform::TileAt(point);
	REQUIRE(tile.has_value());
	for (Vec3 camera : {Vec3{4095, 30, 4095}, {3952, 30, 3952}, {-128.5f, 30, -128.5f}}) {
		const Vec3 before = rebase.ToRender(point);
		const Vec3 before_camera = rebase.ToRender(camera);
		REQUIRE(rebase.Update(camera));
		const Vec3 after = rebase.ToRender(point);
		const Vec3 after_camera = rebase.ToRender(camera);
		CHECK(after.x - after_camera.x == before.x - before_camera.x);
		CHECK(after.y - after_camera.y == before.y - before_camera.y);
		CHECK(after.z - after_camera.z == before.z - before_camera.z);
		const Vec3 restored = rebase.ToWorld(after);
		CHECK(restored.x == point.x);
		CHECK(restored.y == point.y);
		CHECK(restored.z == point.z);
		const Vec3 neighbour = rebase.ToRender({point.x + 1.0f / 16, point.y + 0.25f, point.z + 1.0f / 16});
		CHECK(neighbour.x - after.x == 1.0f / 16);
		CHECK(neighbour.y - after.y == 0.25f);
		CHECK(neighbour.z - after.z == 1.0f / 16);
		const auto unchanged = WorldTransform::TileAt(point);
		REQUIRE(unchanged.has_value());
		CHECK(unchanged->x == tile->x);
		CHECK(unchanged->y == tile->y);
	}
}
