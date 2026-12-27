/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/construction/tool_state.h"
#include "../world3d/world3d.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../window_gui.h"
#include "../window_func.h"
#include "../tilehighlight_func.h"
#include "../viewport_func.h"
#include "../gfx_func.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../core/backup_type.hpp"
#include "../openttd.h"
#include "../table/sprites.h"
#include "mock_environment.h"
#include "../safeguards.h"
using namespace World3D::Construction;
TEST_CASE("W11-001 original placement transitions are observed without a second tool authority") {
	MockEnvironment::Instance();AutoRestoreBackup mode(_game_mode,GameMode::Editor);
	AutoRestoreBackup highlight(_thd);AutoRestoreBackup cursor(_cursor);AutoRestoreBackup control(_ctrl_pressed,false);AutoRestoreBackup shift(_shift_pressed,false);
	World3D::Snapshot::StopTickSnapshotSource();Map::Allocate(64,64);
	for(auto tile:Map::Iterate()) {if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,4);}
	WindowDesc desc(WindowPosition::Manual,"",0,0,WindowClass::ScenarioGenerateLandscape,WindowClass::None,{},{});
	auto *owner=new Window(desc);owner->window_class=WindowClass::ScenarioGenerateLandscape;owner->window_number=731;
	struct Cleanup {~Cleanup(){if(auto *w=FindWindowById(WindowClass::ScenarioGenerateLandscape,731))w->Close();Window::DeleteClosedWindows();World3D::SetRendererAvailable(false);World3D::Snapshot::StopTickSnapshotSource();World3D::Invalidate();}} cleanup;
	World3D::SetRendererAvailable(false);World3D::Invalidate();World3D::SetRendererAvailable(true);
	CHECK_FALSE(ReadWorldToolState());REQUIRE(World3D::HandleKeypress(WKC_CTRL|WKC_F3));
	SetObjectToPlaceWnd(SPR_CURSOR_MOUSE,PAL_NONE,HT_POINT,owner);
	auto state=ReadWorldToolState();REQUIRE(state);
	CHECK(state->owner==WindowClass::ScenarioGenerateLandscape);CHECK(state->number==731);CHECK(state->style==HT_POINT);CHECK(state->drag==SpecialMouseMode::None);
	REQUIRE(state->cursor.size()==1);CHECK(state->cursor[0].image.sprite==SPR_CURSOR_MOUSE);CHECK(state->cursor[0].image.pal==PAL_NONE);
	state->cursor[0].image.sprite=0;CHECK(_cursor.sprites[0].image.sprite==SPR_CURSOR_MOUSE);state->style=HT_RECT;CHECK(_thd.place_mode==HT_POINT);
	_ctrl_pressed=true;_shift_pressed=true;VpStartPlaceSizing(TileXY(10,11),VPM_X_AND_Y,DDSP_LEVEL_AREA);
	state=ReadWorldToolState();REQUIRE(state);CHECK(state->style==HT_SPECIAL);CHECK(state->method==VPM_X_AND_Y);CHECK(state->process==DDSP_LEVEL_AREA);CHECK(state->drag==SpecialMouseMode::Sizing);
	CHECK(state->start.x==160);CHECK(state->start.y==176);CHECK(state->end.x==160);CHECK(state->end.y==176);CHECK(state->control);CHECK(state->shift);
	ResetObjectToPlace();CHECK_FALSE(ReadWorldToolState());
	SetObjectToPlaceWnd(SPR_CURSOR_MOUSE,PAL_NONE,HT_RECT,owner);REQUIRE(ReadWorldToolState());
	REQUIRE(World3D::HandleKeypress(WKC_CTRL|WKC_F3));CHECK_FALSE(ReadWorldToolState());CHECK(_thd.place_mode==HT_RECT);
	REQUIRE(World3D::HandleKeypress(WKC_CTRL|WKC_F3));REQUIRE(ReadWorldToolState());
	_thd.window_number=732;CHECK_FALSE(ReadWorldToolState());_thd.window_number=731;
	owner->Close();CHECK_FALSE(ReadWorldToolState());
}
