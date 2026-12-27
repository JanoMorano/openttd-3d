/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../gui.h"
#include "../gfx_func.h"
#include "../window_gui.h"
#include "../window_func.h"
#include "../settings_internal.h"
#include "../textfile_type.h"
#include "../widgets/settings_widget.h"
#include "world3d_v2_info_fixture.h"
#include <filesystem>

extern std::string _config_file;

TEST_CASE("Geometry detail native Graphics tab opens selects and reopens", "[.world3d-native]")
{
	namespace fs = std::filesystem;
	const char *tmp = std::getenv("TMPDIR"); REQUIRE(tmp);
	const auto workspace = fs::canonical(fs::path(__FILE__).parent_path().parent_path().parent_path());
	const auto scratch = fs::canonical(tmp); const auto relative = scratch.lexically_relative(workspace / "build/v2");
	REQUIRE_FALSE(relative.empty()); REQUIRE_FALSE(relative.is_absolute()); REQUIRE(*relative.begin() != "..");
	const auto config = scratch / "missing-menu.cfg"; REQUIRE_FALSE(fs::exists(config));
	AutoRestoreBackup config_restore(_config_file, config.string());
	AutoRestoreBackup save_config(_save_config, false);
	AutoRestoreBackup client(_settings_client);
	InfoFixture fixture;
	REQUIRE(VideoDriver::GetInstance()->GetName() == "null");
	AutoRestoreBackup mode(_game_mode, GameMode::Menu);
	const auto *setting = GetSettingFromName("gui.world3d_geometry_detail");
	REQUIRE(setting != nullptr);
	setting->ResetToDefault(nullptr);
	CHECK(_settings_client.gui.world3d_geometry_detail == 1);

	/* Real window layout and callbacks; null-driver mock fonts cannot paint glyphs. */
	std::vector<uint32_t> pixels(800 * 600);
	DrawPixelInfo surface{pixels.data(), 0, 0, 800, 600, 800, ZoomLevel::Normal};
	AutoRestoreBackup screen(_screen, surface);
	AutoRestoreBackup dpi(_cur_dpi, &surface);
	UpdateGUIZoom();
	InitWindowSystem();
	struct Cleanup { ~Cleanup() { UnInitWindowSystem(); } } cleanup;

	const auto open_graphics = [] {
		ShowGameOptions();
		auto *window = FindWindowById(WindowClass::GameOptions, GameOptionsWindowNumber::GameOptions);
		REQUIRE(window != nullptr);
		window->OnClick({}, WID_GO_TAB_GRAPHICS, 1);
		const auto *widget = window->GetWidget<NWidgetBase>(WID_GO_WORLD3D_GEOMETRY_DETAIL);
		REQUIRE(widget != nullptr);
		REQUIRE(widget->current_x > 0);
		REQUIRE(widget->current_y > 0);
		CHECK(GetWidgetFromPos(window, widget->pos_x + widget->current_x / 2,
			widget->pos_y + widget->current_y / 2) == WID_GO_WORLD3D_GEOMETRY_DETAIL);
		return window;
	};

	auto *window = open_graphics();
	for (int value : {0, 1, 2, 3, 1}) {
		CAPTURE(value);
		window->OnClick({}, WID_GO_WORLD3D_GEOMETRY_DETAIL, 1);
		REQUIRE(FindWindowByClass(WindowClass::DropdownMenu) != nullptr);
		window->OnDropdownSelect(WID_GO_WORLD3D_GEOMETRY_DETAIL, value, 0);
		CloseWindowByClass(WindowClass::DropdownMenu);
		CHECK(_settings_client.gui.world3d_geometry_detail == value);
		CloseWindowByClass(WindowClass::GameOptions);
		window = open_graphics();
		CHECK(_settings_client.gui.world3d_geometry_detail == value);
	}
	for (const auto &[widget, setting] : {std::pair{WID_GO_WORLD3D_TEXTURE_QUALITY, &_settings_client.gui.world3d_texture_quality}, std::pair{WID_GO_WORLD3D_SHADOWS, &_settings_client.gui.world3d_shadows}}) for (int value : {1, 2, 3, 0}) {
		CAPTURE(value);
		window->OnClick({}, widget, 1);
		REQUIRE(FindWindowByClass(WindowClass::DropdownMenu) != nullptr);
		window->OnDropdownSelect(widget, value, 0);
		CloseWindowByClass(WindowClass::DropdownMenu);
		CHECK(*setting == value);
	}
	for (const auto &[button, setting] : {std::pair{WID_GO_WORLD3D_CLOUDS_BUTTON, &_settings_client.gui.world3d_clouds}, std::pair{WID_GO_WORLD3D_WATER_BUTTON, &_settings_client.gui.world3d_water_reflections}}) {
		const bool before = *setting;
		CHECK(window->IsWidgetLowered(button) == before);
		window->OnClick({}, button, 1);
		CHECK(*setting != before);
		CHECK(window->IsWidgetLowered(button) != before);
		window->OnClick({}, button, 1);
		CHECK(*setting == before);
	}
}
