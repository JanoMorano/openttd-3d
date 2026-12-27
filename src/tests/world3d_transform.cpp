/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_transform.cpp Authoritative coordinate and inverse fixtures. */

#include "../world3d/coordinate.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../landscape.h"
#include "../map_type.h"
#include "../tile_type.h"
#include <limits>

using namespace World3D;

TEST_CASE("One height level is a quarter of a tile, like in the catalog pictures")
{
	const auto low=WorldTransform::TileCorner(7,11,3,SLOPE_SW,3);
	const auto high=WorldTransform::TileCorner(7,11,3,SLOPE_SW,0);
	CHECK(high.x-low.x==1.f);
	CHECK(high.y-low.y==.25f);
	CHECK(high.z==low.z);
	const auto native=WorldTransform::FromOpenTTD({16,16,TILE_HEIGHT});
	CHECK(native.y==.25f);
	CHECK(WorldTransform::ToOpenTTD({1,.25f,1}).z==TILE_HEIGHT);
}

TEST_CASE("W06-002 world transform preserves corners and maximum heights")
{
	const float offsets[4][2] = {{1, 0}, {1, 1}, {0, 1}, {0, 0}};
	const Slope slopes[19] = {SLOPE_FLAT, SLOPE_W, SLOPE_S, SLOPE_SW, SLOPE_E,
		SLOPE_EW, SLOPE_SE, SLOPE_WSE, SLOPE_N, SLOPE_NW, SLOPE_NS, SLOPE_NWS,
		SLOPE_NE, SLOPE_ENW, SLOPE_SEN, SLOPE_STEEP_W, SLOPE_STEEP_S, SLOPE_STEEP_E, SLOPE_STEEP_N};
	for (Slope slope : slopes) {
		for (uint8_t corner = 0; corner < 4; ++corner) {
			const auto point = WorldTransform::TileCorner(MAX_MAP_SIZE - 1, 11, MAX_TILE_HEIGHT, slope, corner);
			CHECK(point.x == MAX_MAP_SIZE - 1 + offsets[corner][0]);
			CHECK(point.z == 11 + offsets[corner][1]);
			CHECK(point.y == (MAX_TILE_HEIGHT + GetSlopeZInCorner(slope, static_cast<Corner>(corner))) * 0.25f);
		}
	}
}

TEST_CASE("W06-002 fractional source coordinates round trip without axis swap")
{
	for (OpenTTDPosition source : {OpenTTDPosition{16.5f, 31.25f, 8.5f}, {-4.5f, 20.5f, -2.5f}, {65535.5f, 65471.5f, 2040.0f}}) {
		const Vec3 world = WorldTransform::FromOpenTTD(source);
		CHECK(world.x == source.x / 16);
		CHECK(world.z == source.y / 16);
		CHECK(world.y == source.z / 32);
		const auto restored = WorldTransform::ToOpenTTD(world);
		CHECK(restored.x == source.x);
		CHECK(restored.y == source.y);
		CHECK(restored.z == source.z);
	}
	const auto centre = WorldTransform::TileCentre(7, 11, 3);
	CHECK(centre.x == 7.5f);
	CHECK(centre.z == 11.5f);
	CHECK(centre.y == 0.75f);
	const auto legacy = Coordinate::WorldPosition(17, 33, 9);
	const auto current = WorldTransform::FromOpenTTD({17, 33, 9});
	CHECK(legacy.x == current.x);
	CHECK(legacy.y == current.y);
	CHECK(legacy.z == current.z);
}

TEST_CASE("W06-002 inverse tile lookup uses signed floor and rejects invalid values")
{
	for (const auto [point, expected] : {
		std::pair{Vec3{7.99f, 3, 11.01f}, TileCoordinate{7, 11}},
		std::pair{Vec3{-0.01f, 0, -16.01f}, TileCoordinate{-1, -17}},
		std::pair{Vec3{4095.99f, 0, 4095.99f}, TileCoordinate{4095, 4095}},
		std::pair{Vec3{4096, 0, 0}, TileCoordinate{4096, 0}},
	}) {
		const auto tile = WorldTransform::TileAt(point);
		REQUIRE(tile.has_value());
		CHECK(tile->x == expected.x);
		CHECK(tile->y == expected.y);
	}
	for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
		CHECK_FALSE(WorldTransform::TileAt({bad, 0, 0}));
		CHECK_FALSE(WorldTransform::TileAt({0, bad, 0}));
		CHECK_FALSE(WorldTransform::TileAt({0, 0, bad}));
	}
	CHECK_FALSE(WorldTransform::TileAt({2147483648.0f, 0, 0}));
	CHECK_FALSE(WorldTransform::TileAt({-4294967296.0f, 0, 0}));
}
