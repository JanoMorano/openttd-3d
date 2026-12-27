/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_camera_modes.cpp Exact mode return and real local command submission safety. */

#include "../world3d/math/camera_modes.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/world3d.h"
#include "../world3d/render_data.h"
#include "../settings_internal.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../gfx_type.h"
#include "../command_func.h"
#include "../landscape_cmd.h"
#include "../company_func.h"
#include "../network/network.h"
#include "../genworld.h"

using namespace World3D;

static std::array<float, 9> ModeScalars(const CameraState &state)
{
	return {state.target.x, state.target.y, state.target.z, state.yaw, state.pitch, state.distance, state.fov, state.near_plane, state.far_plane};
}

TEST_CASE("W06-015 mode snapshot returns every unchanged strategy scalar")
{
	CameraState state{{12.25f, 3.5f, 45.75f}, 123.5f, 40.25f, 32.125f, 60, 0.05f, 512};
	const auto before = ModeScalars(state);
	CameraModeController modes;
#ifndef NDEBUG
	REQUIRE(modes.SetFreeFly(state, true));
	CHECK(state.mode == CameraMode::DebugFreeFly);
	REQUIRE(modes.SetFreeFly(state, true)); // must not overwrite the original snapshot
	state.target = {1, 2, 3};
	state.yaw = 270;
	state.fov = 80;
	REQUIRE(modes.SetFreeFly(state, false));
#else
	CHECK_FALSE(modes.SetFreeFly(state, true));
#endif
	CHECK(state.mode == CameraMode::Strategy);
	CHECK(ModeScalars(state) == before);
	REQUIRE(modes.SetFreeFly(state, false));
	CHECK(ModeScalars(state) == before);
}

struct ModeCommandBoundary : CommandHelperBase {
	static bool Refuses(Commands command, bool network_command = false)
	{
		return std::get<0>(InternalPostBefore(command, GetCommandFlags(command), TileXY(10, 10), StringID{}, network_command));
	}
};

struct ModeCleanup {
	CompanyID local = _local_company, current = _current_company;
	bool networking = _networking, generating = _generating_world;
	PauseModes pause = _pause_mode;
#ifndef NDEBUG
	bool freefly = _settings_client.gui.world3d_debug_freefly;
#endif
	~ModeCleanup()
	{
		SetDebugFreeFly(false);
		SetRendererAvailable(false);
		Invalidate();
		_local_company = local; _current_company = current;
		_networking = networking; _generating_world = generating; _pause_mode = pause;
#ifndef NDEBUG
		_settings_client.gui.world3d_debug_freefly = freefly;
#endif
	}
};

TEST_CASE("W06-015 production Debug control restores strategy and rejects local construction only")
{
	ModeCleanup cleanup;
	Map::Allocate(64, 64);
	for (auto tile : Map::Iterate()) {
		if (IsInnerTile(tile)) { MakeClear(tile, ClearGround::Grass, 3); } else { MakeVoid(tile); }
		SetTileHeight(tile, 0);
	}
	_local_company = _current_company = CompanyID{0};
	_networking = false; _generating_world = false; _pause_mode = {};
	SetRendererAvailable(true);
	REQUIRE(HandleKeypress(WKC_CTRL | WKC_F3));
	REQUIRE(CenterOnOpenTTDPosition(200, 312, 32, 1));
	const auto strategy = GetStrategyCameraState(1);
	REQUIRE(strategy.has_value());
	const auto frame = GetRenderFrame(1).view_projection;
	CHECK_FALSE(IsDebugFreeFly());
	CHECK_FALSE(ModeCommandBoundary::Refuses(Commands::LandscapeClear));
#ifndef NDEBUG
	REQUIRE(SetDebugFreeFly(true));
	CHECK(IsDebugFreeFly());
	CHECK(_settings_client.gui.world3d_debug_freefly);
	float x, y, z;
	CameraPosition(x, y, z);
	const Vec3 start{x, y, z};
	REQUIRE(HandleKeypress('W'));
	CameraPosition(x, y, z);
	CHECK(std::abs(std::hypot(x - start.x, z - start.z) - 1) < 1e-4);
	const Vec3 moved{x, y, z};
	REQUIRE(HandleKeypress(WKC_SHIFT | 'W'));
	CameraPosition(x, y, z);
	CHECK(std::abs(std::hypot(x - moved.x, z - moved.z) - 4) < 1e-4);
	REQUIRE(HandleKeypress('E'));
	REQUIRE(HandleKeypress(WKC_SHIFT | 'Q'));
	CameraPosition(x, y, z);
	CHECK(y == start.y - 3);
	CHECK_FALSE(CenterOnOpenTTDPosition(16, 16, 0, 1));
	CHECK_FALSE(HandleBookmarkKeypress(WKC_CTRL | WKC_ALT | WKC_SHIFT | '0', 1, false));
	CHECK(ModeCommandBoundary::Refuses(Commands::LandscapeClear));
	CHECK(ModeCommandBoundary::Refuses(Commands::BuildVehicle));
	CHECK_FALSE(ModeCommandBoundary::Refuses(Commands::ChangeBankBalance));
	CHECK_FALSE(ModeCommandBoundary::Refuses(Commands::LandscapeClear, true));
	_networking = true;
	CHECK(ModeCommandBoundary::Refuses(Commands::LandscapeClear));
	_networking = false;
	const auto tile = TileXY(10, 10);
	CHECK_FALSE(Command<Commands::LandscapeClear>::Post(tile));
	CHECK(GetTileType(tile) == TileType::Clear);
	CHECK(GetClearGround(tile) == ClearGround::Grass);
	CHECK(GetClearDensity(tile) == 3);
	CHECK(TileHeight(tile) == 0);
	_current_company = CompanyID{1};
	CHECK_FALSE(ModeCommandBoundary::Refuses(Commands::LandscapeClear));
	_current_company = _local_company;
	_generating_world = true;
	CHECK_FALSE(ModeCommandBoundary::Refuses(Commands::LandscapeClear));
	_generating_world = false;
	REQUIRE(SetDebugFreeFly(false));
#else
	CHECK_FALSE(SetDebugFreeFly(true));
	CHECK_FALSE(HandleKeypress('W'));
	CHECK_FALSE(HandleKeypress(WKC_SHIFT | 'E'));
#endif
	CHECK_FALSE(IsDebugFreeFly());
	const auto restored = GetStrategyCameraState(1);
	REQUIRE(restored.has_value());
	CHECK(ModeScalars(*restored) == ModeScalars(*strategy));
	CHECK(restored->mode == strategy->mode);
	CHECK(GetRenderFrame(1).view_projection == frame);
	CHECK_FALSE(ModeCommandBoundary::Refuses(Commands::LandscapeClear));
}

TEST_CASE("W06-015 Debug setting is local default-off and absent in Release")
{
	ModeCleanup cleanup;
	const auto *setting = GetSettingFromName("gui.world3d_debug_freefly");
#ifndef NDEBUG
	REQUIRE(setting != nullptr);
	CHECK(setting->flags.Test(SettingFlag::NotInSave));
	CHECK(setting->flags.Test(SettingFlag::NoNetworkSync));
	_settings_client.gui.world3d_debug_freefly = true;
	setting->ResetToDefault(nullptr);
	CHECK_FALSE(_settings_client.gui.world3d_debug_freefly);
#else
	CHECK(setting == nullptr);
#endif
}
