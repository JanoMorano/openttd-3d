/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_camera_bookmarks.cpp Bookmark precision, local config and GUI-first bindings. */

#include "../world3d/math/camera_bookmarks.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/world3d.h"
#include "../settings_type.h"
#include "../settings_internal.h"
#include "../ini_type.h"
#include "../fileio_func.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../gfx_type.h"
#include <cstdlib>

using namespace World3D;

static void CheckBookmark(const CameraState &state)
{
	CHECK(std::abs(state.target.x - 12.25f) < 1e-5f);
	CHECK(std::abs(state.target.y - 3.5f) < 1e-5f);
	CHECK(std::abs(state.target.z - 45.75f) < 1e-5f);
	CHECK(std::abs(state.yaw - 123.5f) < 1e-5f);
	CHECK(std::abs(state.pitch - 40.25f) < 1e-5f);
	CHECK(std::abs(state.distance - 32.125f) < 1e-5f);
}

TEST_CASE("W06-014 bookmark codec preserves six scalars and rejects malformed records")
{
	const auto bookmark = DecodeCameraBookmark("1 12.25 3.5 45.75 123.5 40.25 32.125");
	REQUIRE(bookmark.has_value());
	const auto encoded = EncodeCameraBookmark(*bookmark);
	REQUIRE(encoded.has_value());
	const auto decoded = DecodeCameraBookmark(*encoded);
	REQUIRE(decoded.has_value());
	for (float aspect : {0.25f, 1.0f, 4.0f}) {
		CameraState state;
		REQUIRE(RestoreCameraBookmark(state, {{ {0, 0, 0}, {64, 64, 64} }, aspect}, *decoded));
		CheckBookmark(state);
		CHECK(state.fov == 45);
	}
	for (const char *bad : {"", "2 1 2 3 45 55 32", "1 1 2 3 45 55", "1 1 2 3 45 55 32 extra", "1 nan 2 3 45 55 32", "1 1 2 3 360 55 32", "1 1 2 3 45 19 32", "1 1 2 3 45 86 32", "1 1 2 3 45 55 0"}) CHECK_FALSE(DecodeCameraBookmark(bad));
	auto invalid = *bookmark;
	invalid.target.x = NAN;
	CHECK_FALSE(EncodeCameraBookmark(invalid));
	CameraState state;
	CHECK_FALSE(RestoreCameraBookmark(state, {{{0, 0, 0}, {64, 64, 64}}, 0}, *bookmark));
	CHECK(state.target.x == 0);
	CHECK(state.distance == 32);
	state.mode = CameraMode::DebugFreeFly;
	CHECK_FALSE(RestoreCameraBookmark(state, {{{0, 0, 0}, {64, 64, 64}}, 1}, *bookmark));
	CHECK(state.mode == CameraMode::DebugFreeFly);
}

struct BookmarkCleanup {
	decltype(_settings_client.gui.world3d_camera_bookmarks) saved = _settings_client.gui.world3d_camera_bookmarks;
	bool smoothing = _settings_client.gui.world3d_camera_smoothing;
	std::vector<Searchpath> paths = _valid_searchpaths;
	~BookmarkCleanup() { SetRendererAvailable(false); Invalidate(); _settings_client.gui.world3d_camera_bookmarks = saved; _settings_client.gui.world3d_camera_smoothing = smoothing; _valid_searchpaths = paths; }
};

TEST_CASE("W06-014 ten production hotkey slots preserve GUI priority and current game settings")
{
	BookmarkCleanup cleanup;
	_settings_client.gui.world3d_camera_bookmarks.fill({});
	Map::Allocate(64, 64);
	for (auto tile : Map::Iterate()) {
		if (IsInnerTile(tile)) { MakeClear(tile, ClearGround::Grass, 3); } else { MakeVoid(tile); }
		SetTileHeight(tile, 0);
	}
	CHECK_FALSE(HandleBookmarkKeypress(WKC_CTRL | WKC_ALT | WKC_SHIFT | '0', 1, false));
	SetRendererAvailable(true);
	REQUIRE(HandleKeypress(WKC_CTRL | WKC_F3));
	const auto presentation = _settings_game.game_creation.world_presentation;
	for (int slot = 0; slot < 10; ++slot) {
		REQUIRE(CenterOnOpenTTDPosition(16 * (slot + 2), 16 * (slot + 3), 32, 1));
		REQUIRE(HandleBookmarkKeypress(WKC_CTRL | WKC_ALT | WKC_SHIFT | ('0' + slot), 1, false));
	}
	for (int slot = 0; slot < 10; ++slot) {
		REQUIRE(HandleBookmarkKeypress(WKC_CTRL | WKC_ALT | ('0' + slot), 1, false));
		CHECK(GetStrategyCameraState(1)->target.x == slot + 2);
		CHECK(GetStrategyCameraState(1)->target.z == slot + 3);
		CHECK(GetStrategyCameraState(1)->target.y == 1);
	}
	const auto before = GetStrategyCameraState(1);
	CHECK_FALSE(HandleBookmarkKeypress(WKC_CTRL | WKC_ALT | '0', 1, true));
	CHECK_FALSE(HandleBookmarkKeypress(WKC_CTRL | '0', 1, false));
	CHECK_FALSE(HandleBookmarkKeypress(WKC_CTRL | WKC_ALT | WKC_META | '0', 1, false));
	CHECK_FALSE(HandleBookmarkKeypress(WKC_CTRL | WKC_ALT | '0', 0, false));
	_settings_client.gui.world3d_camera_bookmarks[0] = "broken";
	CHECK_FALSE(HandleBookmarkKeypress(WKC_CTRL | WKC_ALT | '0', 1, false));
	CHECK(GetStrategyCameraState(1)->target.x == before->target.x);
	CHECK(GetStrategyCameraState(1)->target.z == before->target.z);
	CHECK(_settings_game.game_creation.world_presentation == presentation);
}

TEST_CASE("W06-014 local config rejects malformed slots and clears stale records")
{
	BookmarkCleanup cleanup;
	/* Exercise the table actually consumed by game-save/network loading, not a copy of GUI fields. */
	for (const auto &entry : GetSaveLoadSettingTable()) CHECK(GetSettingDesc(entry)->GetName().find("world3d_camera") == std::string::npos);
	CHECK(GetSettingFromName("gui.world3d_camera_bookmarks") == nullptr);
	const auto *smoothing = GetSettingFromName("gui.world3d_camera_smoothing");
	REQUIRE(smoothing != nullptr);
	CHECK(smoothing->flags.Test(SettingFlag::NotInSave));
	CHECK(smoothing->flags.Test(SettingFlag::NoNetworkSync));
	_settings_client.gui.world3d_camera_smoothing = true;
	smoothing->ResetToDefault(nullptr);
	CHECK_FALSE(_settings_client.gui.world3d_camera_smoothing);
	IniFile ini;
	auto &group = ini.GetOrCreateGroup("world3d_camera_bookmarks");
	group.GetOrCreateItem("0").SetValue("1 12.25 3.5 45.75 123.5 40.25 32.125");
	group.GetOrCreateItem("1").SetValue("broken");
	group.GetOrCreateItem("10").SetValue("1 1 2 3 45 55 32");
	_settings_client.gui.world3d_camera_bookmarks.fill("stale");
	LoadCameraBookmarks(ini);
	REQUIRE(DecodeCameraBookmark(_settings_client.gui.world3d_camera_bookmarks[0]));
	for (int slot = 1; slot < 10; ++slot) CHECK(_settings_client.gui.world3d_camera_bookmarks[slot].empty());
	SaveCameraBookmarks(ini);
	CHECK(ini.GetGroup("world3d_camera_bookmarks")->items.size() == 1);
	IniFile empty;
	LoadCameraBookmarks(empty);
	for (const auto &value : _settings_client.gui.world3d_camera_bookmarks) CHECK(value.empty());
}

TEST_CASE("W06-014 config process", "[.config]")
{
	BookmarkCleanup cleanup;
	_valid_searchpaths = {Searchpath::WorkingDir};
	const char *operation = std::getenv("WORLD3D_BOOKMARK_PROCESS");
	REQUIRE(operation != nullptr);
	const std::string path = "build/W06-014/openttd.cfg";
	IniFile ini;
	if (std::string_view(operation) == "write") {
		_settings_client.gui.world3d_camera_bookmarks.fill("1 12.25 3.5 45.75 123.5 40.25 32.125");
		SaveCameraBookmarks(ini);
		REQUIRE(ini.SaveToDisk(path));
	} else {
		REQUIRE(std::string_view(operation) == "read");
		_settings_client.gui.world3d_camera_bookmarks.fill({});
		ini.LoadFromDisk(path, Subdirectory::None);
		REQUIRE(ini.GetGroup("world3d_camera_bookmarks") != nullptr);
		LoadCameraBookmarks(ini);
		for (const auto &value : _settings_client.gui.world3d_camera_bookmarks) {
			const auto bookmark = DecodeCameraBookmark(value);
			REQUIRE(bookmark.has_value());
			CameraState state;
			REQUIRE(RestoreCameraBookmark(state, {{{0, 0, 0}, {64, 64, 64}}, 1}, *bookmark));
			CheckBookmark(state);
		}
	}
}
