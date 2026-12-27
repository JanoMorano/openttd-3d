/* OpenTTD-3D, GNU GPL version 2. Headless original toolbar integration. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "world3d_v2_info_fixture.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../gfx_func.h"
#include "../rail_gui.h"
#include "../road_gui.h"
#include "../dropdown_func.h"
#include "../querystring_gui.h"
#include "../ai/ai.hpp"
#include "../game/game.hpp"
#include "../toolbar_gui.h"
#include "../window_gui.h"
#include "../window_func.h"
#include "../world3d/frontend/render_guard.h"
#include "../widgets/toolbar_widget.h"
#include "../widgets/dropdown_widget.h"
#include "../zoom_func.h"
#include "../safeguards.h"

TEST_CASE("Original toolbar rail and road clicks create live filterable dropdowns headlessly", "[.toolbar-type-dropdown]")
{
	InfoFixture fixture;
	const auto map_before = InfoMapBytes();
	REQUIRE(VideoDriver::GetInstance()->GetName() == "null");
	REQUIRE(Company::GetNumItems() > 0);
	auto *company = *Company::Iterate().begin();
	AutoRestoreBackup local(_local_company, company->index);
	AutoRestoreBackup current(_current_company, company->index);
	AutoRestoreBackup settings(_settings_client);
	AutoRestoreBackup clicked(_left_button_clicked, true);
	AutoRestoreBackup cursor(_cursor);
	AutoRestoreBackup railtype(_last_built_railtype);
	AutoRestoreBackup roadtype(_last_built_roadtype);
	std::vector<uint32_t> pixels(800 * 600);
	DrawPixelInfo surface{pixels.data(), 0, 0, 800, 600, 800, ZoomLevel::Normal};
	AutoRestoreBackup screen(_screen, surface);
	// Exercise OnPaint's state updates while clipping every raster operation.
	DrawPixelInfo clipped{pixels.data(), 0, 0, 0, 0, 800, ZoomLevel::Normal};
	AutoRestoreBackup dpi(_cur_dpi, &clipped);
	UpdateGUIZoom();
	UnInitWindowSystem();
	InitWindowSystem();
	ScreenSizeChanged();
	struct Cleanup {
		~Cleanup()
		{
			UnInitWindowSystem();
			World3D::SetRendererAvailable(false);
			// Match normal game shutdown instead of leaving script VMs to static teardown.
			AI::Uninitialize(false);
			Game::Uninitialize(false);
		}
	} cleanup;
	REQUIRE(World3D::Frontend::ProcessRenderGuard().EnableVoxelMode(true));
	World3D::SetRendererAvailable(true);
	REQUIRE(World3D::RestoreActiveAfterRendererRecreation(true));
	REQUIRE(World3D::IsActive());
	SetupColoursAndInitialWindow();
	auto *toolbar = FindWindowById(WindowClass::MainToolbar, 0);
	REQUIRE(toolbar != nullptr);
	toolbar->OnPaint();
	for (const WidgetID widget : {WID_TN_RAILS, WID_TN_ROADS}) {
		CAPTURE(widget);
		REQUIRE_FALSE(toolbar->IsWidgetDisabled(widget));
		for (unsigned cycle = 0; cycle < 3; ++cycle) {
			toolbar->OnClick({}, widget, 1);
			auto *dropdown = FindWindowByClass(WindowClass::DropdownMenu);
			REQUIRE(dropdown != nullptr);
			CHECK(dropdown->parent == toolbar);
			CHECK(dropdown->width > 0);
			CHECK(dropdown->height > 0);
			CHECK(dropdown->top >= 0);
			CHECK(dropdown->top + dropdown->height <= _screen.height);
			const auto *filter = dropdown->GetWidget<NWidgetBase>(WID_DM_FILTER);
			REQUIRE(filter != nullptr);
			CHECK(filter->current_x > 0);
			CHECK(filter->current_y > 0);
			CHECK(dropdown->IsWidgetFocused(WID_DM_FILTER));
			const auto initial_height = dropdown->GetWidget<NWidgetBase>(WID_DM_ITEMS)->current_y;
			auto *query = dropdown->querystrings.at(WID_DM_FILTER);
			query->text.Assign("__no_transport_matches__");
			dropdown->OnEditboxChanged(WID_DM_FILTER);
			CHECK(dropdown->GetWidget<NWidgetBase>(WID_DM_ITEMS)->current_y == WidgetDimensions::scaled.dropdownlist.Vertical());
			CHECK(dropdown->IsWidgetFocused(WID_DM_FILTER));
			query->text.Assign("");
			dropdown->OnEditboxChanged(WID_DM_FILTER);
			CHECK(dropdown->GetWidget<NWidgetBase>(WID_DM_ITEMS)->current_y == initial_height);
			for (unsigned loop = 0; loop < 3; ++loop) dropdown->OnMouseLoop();
			CHECK(FindWindowByClass(WindowClass::DropdownMenu) == dropdown);
			dropdown->OnFocusLost(false);
			CHECK(FindWindowByClass(WindowClass::DropdownMenu) == nullptr);
		}
		// Drive the dropdown's real selection delay and parent callback, rather
		// than opening the build toolbar directly as the older tests did.
		const auto list = widget == WID_TN_RAILS ? GetRailTypeDropDownList() : GetRoadTypeDropDownList(RoadTramType::Road);
		uint offset = 0;
		const DropDownListItem *choice = nullptr;
		for (const auto &item : list) {
			if (!item->masked && item->Selectable()) { choice = item.get(); break; }
			offset += item->Height();
		}
		REQUIRE(choice != nullptr);
		toolbar->OnClick({}, widget, 1);
		auto *dropdown = FindWindowByClass(WindowClass::DropdownMenu);
		REQUIRE(dropdown != nullptr);
		const auto *items = dropdown->GetWidget<NWidgetBase>(WID_DM_ITEMS);
		_cursor.pos = {dropdown->left + items->pos_x + int(items->current_x / 2), dropdown->top + items->pos_y + int(WidgetDimensions::scaled.dropdownlist.top + offset + 1)};
		REQUIRE(GetWidgetFromPos(dropdown, _cursor.pos.x - dropdown->left, _cursor.pos.y - dropdown->top) == WID_DM_ITEMS);
		dropdown->OnClick({}, WID_DM_ITEMS, 1);
		for (unsigned loop = 0; loop < 4; ++loop) dropdown->OnMouseLoop();
		CHECK(FindWindowByClass(WindowClass::DropdownMenu) == nullptr);
		CHECK(FindWindowByClass(WindowClass::BuildToolbar) != nullptr);
		CHECK((widget == WID_TN_RAILS ? int(_last_built_railtype) : int(_last_built_roadtype)) == choice->result);
		CloseWindowByClass(WindowClass::BuildToolbar);
	}
	// Available list space after reserving the filter is smaller than its padding.
	// Keep a single row rather than wrapping unsigned arithmetic to zero/huge sizes.
	{
		const auto list = GetRailTypeDropDownList();
		REQUIRE_FALSE(list.empty());
		const auto row_height = list.front()->Height();
		for (const auto &item : list) REQUIRE(item->Height() == row_height);
		const uint filter_height = GetCharacterHeight(FontSize::Normal) + WidgetDimensions::scaled.fullbevel.Vertical() * 3;
		AutoRestoreBackup height(_screen.height, toolbar->height + int(filter_height + WidgetDimensions::scaled.dropdownlist.Vertical() - 1));
		auto *statusbar = FindWindowByClass(WindowClass::Statusbar);
		REQUIRE(statusbar != nullptr);
		AutoRestoreBackup status_top(statusbar->top, _screen.height);
		toolbar->OnClick({}, WID_TN_RAILS, 1);
		auto *dropdown = FindWindowByClass(WindowClass::DropdownMenu);
		REQUIRE(dropdown != nullptr);
		const auto *items = dropdown->GetWidget<NWidgetBase>(WID_DM_ITEMS);
		REQUIRE(items != nullptr);
		CHECK(items->current_y > WidgetDimensions::scaled.dropdownlist.Vertical());
		CHECK(items->current_y == row_height + WidgetDimensions::scaled.dropdownlist.Vertical());
		dropdown->Close();
	}
	_local_company = COMPANY_SPECTATOR;
	toolbar->OnPaint();
	for (const WidgetID widget : {WID_TN_RAILS, WID_TN_ROADS}) {
		CHECK(toolbar->IsWidgetDisabled(widget));
		toolbar->OnClick({}, widget, 1);
		CHECK(FindWindowByClass(WindowClass::DropdownMenu) == nullptr);
	}
	CHECK(InfoMapBytes() == map_before);
}
