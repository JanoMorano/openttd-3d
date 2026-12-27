/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/nature_tools.h"
#include "world3d_v2_info_fixture.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../tree_cmd.h"
#include "../water_cmd.h"
#include "../landscape_cmd.h"
#include "../core/random_func.hpp"
using namespace World3D;
using namespace World3D::Frontend;
namespace {
UI::UiInputResult NatureEvent(UI::UiEventKind kind,bool shift=false) {
	UI::UiInputResult out; out.consumed=false; out.world=UI::UiInputEvent{kind,{},UI::UiButton::Left}; out.world->shift=shift; return out;
}
CommandCost NatureReference(PlacementTool tool,TileIndex tile,bool estimate) {
	if (tool.kind==LandscapeTool::Trees) return Command<Commands::PlantTree>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,tile,{tile,tile,tool.tree_type,false});
	if (tool.kind==LandscapeTool::Clear) return ExtractCommandCost(Command<Commands::ClearArea>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,tile,{tile,tile,false}));
	const auto water=tool.kind==LandscapeTool::Canal ? WaterClass::Canal : tool.kind==LandscapeTool::River ? WaterClass::River : WaterClass::Sea;
	return Command<Commands::BuildCanal>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,tile,{tile,tile,water,false});
}
}
TEST_CASE("W40-005 nature routing matches native climate and mode policy after reload", "[.world3d-native]")
{
	for (unsigned climate=0; climate<4; ++climate) for (bool editor : {false,true})
	for (PlacementTool tool : {PlacementTool{LandscapeTool::Trees}, {LandscapeTool::Trees,254}, {LandscapeTool::Clear}, {LandscapeTool::Canal}, {LandscapeTool::River}, {LandscapeTool::Sea}}) {
		CAPTURE(climate,editor,tool.kind,tool.tree_type);
		TileIndex target=INVALID_TILE; CommandCost expected; Money expected_money{}; Randomizer expected_random{}; std::vector<uint64_t> expected_map;
		{
			InfoFixture fixture; auto *company=*Company::Iterate().begin();
			AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index);
			AutoRestoreBackup mode(_game_mode,editor ? GameMode::Editor : GameMode::Normal); AutoRestoreBackup pause(_pause_mode,PauseModes{});
			AutoRestoreBackup landscape(_settings_game.game_creation.landscape,static_cast<LandscapeType>(climate));
			const bool forbidden=tool.tree_type==254 || (!editor && (tool.kind==LandscapeTool::River || tool.kind==LandscapeTool::Sea));
			for (TileIndex tile : Map::Iterate()) if (IsValidTile(tile) && TileX(tile)>0 && TileY(tile)>0 && IsTileType(tile,tool.kind==LandscapeTool::Clear ? TileType::Trees : TileType::Clear)) {
				if (forbidden || NatureReference(tool,tile,true).Succeeded()) { target=tile; break; }
			}
			REQUIRE(target!=INVALID_TILE); expected=NatureReference(tool,target,false);
			CHECK(expected.Failed()==forbidden); expected_map=InfoMapBytes(); expected_money=company->money; expected_random=_random;
		}
		{
			InfoFixture fixture; auto *company=*Company::Iterate().begin();
			AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index);
			AutoRestoreBackup mode(_game_mode,editor ? GameMode::Editor : GameMode::Normal); AutoRestoreBackup pause(_pause_mode,PauseModes{});
			AutoRestoreBackup landscape(_settings_game.game_creation.landscape,static_cast<LandscapeType>(climate));
			const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;
			const PlacementContext context{epoch,company->index.base(),Map::SizeX(),Map::SizeY(),_settings_game.construction.freeform_edges,editor};
			const SceneStamp stamp{1,1,epoch}; const Picking::PickResult hit{{RenderObjectCategory::Tile,target.base(),epoch},Picking::PickLayer::Terrain,1,{float(TileX(target))+.1f,0,float(TileY(target))+.1f},{0,1,0},{TileX(target),TileY(target)}};
			const auto before=InfoMapBytes(); const auto money=company->money; const auto random=_random; NatureTools tools;
			const auto preview=tools.Route(NatureEvent(UI::UiEventKind::Down),hit,tool,context,stamp,{}); REQUIRE(preview); REQUIRE(preview.Value().preview);
			CHECK_FALSE(preview.Value().commit); CHECK(InfoMapBytes()==before); CHECK(company->money==money); CHECK(_random.state[0]==random.state[0]); CHECK(_random.state[1]==random.state[1]);
			const auto shifted=tools.Route(NatureEvent(UI::UiEventKind::Up,true),hit,tool,context,stamp,{}); REQUIRE(shifted); CHECK(shifted.Value().estimate_only); CHECK_FALSE(shifted.Value().commit); CHECK(InfoMapBytes()==before);
			REQUIRE(tools.Route(NatureEvent(UI::UiEventKind::Down),hit,tool,context,stamp,{}));
			const auto applied=tools.Route(NatureEvent(UI::UiEventKind::Up),hit,tool,context,stamp,{}); REQUIRE(applied); REQUIRE(applied.Value().commit); REQUIRE(applied.Value().preview);
			CHECK(applied.Value().preview->intent==preview.Value().preview->intent);
			CHECK(applied.Value().commit->cost.Succeeded()==expected.Succeeded()); CHECK(applied.Value().commit->cost.GetErrorMessage()==expected.GetErrorMessage()); CHECK(applied.Value().commit->cost.GetCost()==expected.GetCost());
			CHECK(InfoMapBytes()==expected_map); CHECK(company->money==expected_money); CHECK(_random.state[0]==expected_random.state[0]); CHECK(_random.state[1]==expected_random.state[1]);
			const auto duplicate=tools.Route(NatureEvent(UI::UiEventKind::Up),hit,tool,context,stamp,{}); REQUIRE(duplicate); CHECK_FALSE(duplicate.Value().commit); CHECK(InfoMapBytes()==expected_map);
		}
	}
}

TEST_CASE("W40-005 foreign and malformed nature input rejects before native access")
{
	NatureTools tools; bool rejected=false;
	std::thread worker([&] { rejected=!tools.Route(NatureEvent(UI::UiEventKind::Down),{}, {LandscapeTool::Trees},{},{},{}); }); worker.join(); CHECK(rejected);
	CHECK_FALSE(tools.Route(NatureEvent(UI::UiEventKind::Down),{}, {LandscapeTool::Raise},{},{},{}));
}
