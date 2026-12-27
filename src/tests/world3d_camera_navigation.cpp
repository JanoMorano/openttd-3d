/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_camera_navigation.cpp Fit/centering fixtures using real map and object pools. */

#include "../world3d/math/camera_navigation.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/world3d.h"
#include "../world3d/render_data.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../town.h"
#include "../station_base.h"
#include "../train.h"
#include "../gfx_type.h"

using namespace World3D;

static void CheckNavigationFit(const CameraState &state, const CameraDomain &domain, const Bounds3 &bounds)
{
	const auto matrices = BuildCameraMatrices(state, domain);
	REQUIRE(matrices.has_value());
	for (float x : {bounds.min.x, bounds.max.x}) {
		for (float y : {bounds.min.y, bounds.max.y}) {
			for (float z : {bounds.min.z, bounds.max.z}) {
				const std::array<float, 4> point{x, y, z, 1};
				std::array<double, 4> clip{};
				for (int row = 0; row < 4; ++row) {
					for (int col = 0; col < 4; ++col) clip[row] += matrices->view_projection.values[col * 4 + row] * point[col];
				}
				REQUIRE(clip[3] > 0);
				CHECK(std::abs(clip[0] / clip[3]) <= 1.0 / 1.1 + 1e-5);
				CHECK(std::abs(clip[1] / clip[3]) <= 1.0 / 1.1 + 1e-5);
				CHECK(clip[2] / clip[3] >= 0);
				CHECK(clip[2] / clip[3] <= 1);
			}
		}
	}
}

TEST_CASE("W06-012 fits every corner with margin and preserves orbit")
{
	for (float aspect : {0.25f, 1.0f, 4.0f}) {
		const CameraDomain domain{{{0, 0, 0}, {4096, 64, 4096}}, aspect};
		for (float yaw : {0.0f, 45.0f, 90.0f, 270.0f}) {
			for (float pitch : {20.0f, 55.0f, 85.0f}) {
				CameraState state;
				state.yaw = yaw;
				state.pitch = pitch;
				const Bounds3 bounds{{100, 2, 200}, {120, 6, 230}};
				REQUIRE(CenterCameraOnBounds(state, domain, bounds));
				CHECK(state.target.x == 110);
				CHECK(state.target.y == 4);
				CHECK(state.target.z == 215);
				CHECK(state.yaw == yaw);
				CHECK(state.pitch == pitch);
				CheckNavigationFit(state, domain, bounds);
			}
		}
	}
}

TEST_CASE("W06-012 missing or malformed bounds leave complete state unchanged")
{
	const CameraDomain domain{{{0, 0, 0}, {256, 64, 256}}, 1};
	CameraState state;
	REQUIRE(ValidateCameraState(state, domain));
	const auto before = BuildCameraMatrices(state, domain)->view_projection.values;
	for (std::optional<Bounds3> bounds : {std::optional<Bounds3>{}, std::optional<Bounds3>{{{NAN, 0, 0}, {1, 1, 1}}}, std::optional<Bounds3>{{{2, 0, 0}, {1, 1, 1}}}}) {
		CHECK_FALSE(CenterCameraOnBounds(state, domain, bounds));
		CHECK(BuildCameraMatrices(state, domain)->view_projection.values == before);
		CHECK(state.distance == 32);
	}
	state.mode = CameraMode::DebugFreeFly;
	CHECK_FALSE(CenterCameraOnBounds(state, domain, Bounds3{{0, 0, 0}, {1, 1, 1}}));
	CHECK(state.mode == CameraMode::DebugFreeFly);
	state.mode = CameraMode::Strategy;
	state.target.x = NAN;
	CHECK_FALSE(CenterCameraOnBounds(state, domain, Bounds3{{10, 0, 10}, {11, 1, 11}}));
	CHECK(std::isnan(state.target.x));
	CHECK(state.distance == 32);
}

struct NavigationPoolCleanup {
	~NavigationPoolCleanup()
	{
		SetRendererAvailable(false);
		Invalidate();
		_vehicle_pool.CleanPool();
		_station_pool.CleanPool();
		_town_pool.CleanPool();
	}
};

TEST_CASE("W06-012 production navigation fits town station and whole consist by ID")
{
	REQUIRE(Town::GetNumItems() == 0);
	REQUIRE(BaseStation::GetNumItems() == 0);
	REQUIRE(Vehicle::GetNumItems() == 0);
	NavigationPoolCleanup cleanup;
	Map::Allocate(64, 64);
	for (auto tile : Map::Iterate()) {
		if (IsInnerTile(tile)) { MakeClear(tile, ClearGround::Grass, 3); } else { MakeVoid(tile); }
		SetTileHeight(tile, 0);
	}
	const CameraDomain domain{{{0, 0, 0}, {64, 63.75f, 64}}, 1};
	SetRendererAvailable(true);
	REQUIRE(HandleKeypress(WKC_CTRL | WKC_F3));
	const auto initial = GetStrategyCameraState(1);
	REQUIRE(initial.has_value());
	CHECK_FALSE(CenterOnTown(TownID::Invalid(), 1));
	CHECK_FALSE(CenterOnStation(StationID::Invalid(), 1));
	CHECK_FALSE(CenterOnVehicle(VehicleID::Invalid(), 1));
	CHECK(GetStrategyCameraState(1)->target.x == initial->target.x);
	CHECK(GetStrategyCameraState(1)->distance == initial->distance);
	REQUIRE(CenterOnOpenTTDPosition(136, 200, 32, 1));
	CHECK(GetStrategyCameraState(1)->distance == initial->distance); // W39-009: scrolling is not fit-to-point zoom.
	CHECK(GetStrategyCameraState(1)->target.x == 8.5f);
	CHECK(GetStrategyCameraState(1)->target.y == 1);
	CHECK(GetStrategyCameraState(1)->target.z == 12.5f);
	REQUIRE(CenterOnOpenTTDPosition(136, 200, -1, 1));
	CHECK(GetStrategyCameraState(1)->target.y == 0);
	const auto before_invalid_point = GetRenderFrame(1).view_projection;
	CHECK_FALSE(CenterOnOpenTTDPosition(-1, 200, -1, 1));
	CHECK_FALSE(CenterOnOpenTTDPosition(1024, 200, -1, 1));
	CHECK_FALSE(CenterOnOpenTTDPosition(136, 200, -1, 0));
	CHECK(GetRenderFrame(1).view_projection == before_invalid_point);

	REQUIRE(Town::CanAllocateItem(2));
	Town *town = Town::Create(TileXY(45, 45));
	Town *foreign = Town::Create(TileXY(55, 55));
	for (auto tile : {TileXY(2, 4), TileXY(20, 30)}) { SetTileType(tile, TileType::House); SetTownIndex(tile, town->index); }
	SetTileType(TileXY(55, 55), TileType::House);
	SetTownIndex(TileXY(55, 55), foreign->index);
	REQUIRE(CenterOnTown(town->index, 1));
	auto centered = GetStrategyCameraState(1);
	CHECK(centered->target.x == 24);
	CHECK(centered->target.z == 25);
	CHECK(centered->yaw == initial->yaw);
	CHECK(centered->pitch == initial->pitch);
	CheckNavigationFit(*centered, domain, {{2, 0, 4}, {46, 0, 46}});

	REQUIRE(Station::CanAllocateItem());
	Station *station = Station::Create(TileXY(30, 10));
	station->spread = TileArea(TileXY(30, 10), 10, 5);
	REQUIRE(CenterOnStation(station->index, 1));
	centered = GetStrategyCameraState(1);
	CHECK(centered->target.x == 35);
	CHECK(centered->target.z == 12.5f);
	CheckNavigationFit(*centered, domain, {{30, 0, 10}, {40, 0, 15}});

	REQUIRE(Vehicle::CanAllocateItem(2));
	Train *front = Vehicle::Create<Train>();
	Train *tail = Vehicle::Create<Train>();
	front->x_pos = 160; front->y_pos = 320; front->z_pos = 32;
	front->bounds = SpriteBounds{{-2, -3, -4}, {10, 10, 8}, {}};
	tail->x_pos = 320; tail->y_pos = 160; tail->z_pos = 64;
	tail->bounds = SpriteBounds{{-2, -3, 0}, {8, 12, 8}, {}};
	front->SetNext(tail);
	REQUIRE(CenterOnVehicle(tail->index, 1));
	centered = GetStrategyCameraState(1);
	CHECK(centered->target.x == 15.125f);
	CHECK(centered->target.y == 1.5625f);
	CHECK(centered->target.z == 15.125f);
	CheckNavigationFit(*centered, domain, {{9.875f, 0.875f, 9.8125f}, {20.375f, 2.25f, 20.4375f}});
	CHECK(GetRenderFrame(1).view_projection == BuildCameraMatrices(*centered, domain)->view_projection.values);
	const auto before_missing = GetRenderFrame(1).view_projection;
	CHECK_FALSE(CenterOnVehicle(VehicleID::Invalid(), 1));
	CHECK(GetRenderFrame(1).view_projection == before_missing);
	CHECK(HandleKeypress(WKC_CTRL | WKC_F3));
	CHECK_FALSE(CenterOnTown(town->index, 1));
	CHECK(GetRenderFrame(1).view_projection == before_missing);
}
