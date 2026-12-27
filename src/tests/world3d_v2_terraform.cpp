/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/terraform_tools.h"
#include "world3d_v2_info_fixture.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../terraform_cmd.h"
#include "../landscape_cmd.h"
using namespace World3D;
using namespace World3D::Frontend;
namespace {
UI::UiInputResult TerrainEvent(UI::UiEventKind kind, bool shift=false) {
	UI::UiInputResult out; out.consumed=false; out.world=UI::UiInputEvent{kind,{},UI::UiButton::Left}; out.world->shift=shift; return out;
}
CommandCost TerrainReference(LandscapeTool tool, TileIndex tile, bool estimate, bool area=false) {
	const auto end=area ? TileXY(TileX(tile)+1,TileY(tile)+1) : tile;
	if (tool == LandscapeTool::Clear) return ExtractCommandCost(Command<Commands::ClearArea>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,tile,false}));
	const auto mode = tool == LandscapeTool::Raise ? LevelMode::Raise : tool == LandscapeTool::Lower ? LevelMode::Lower : LevelMode::Level;
	return ExtractCommandCost(Command<Commands::LevelLand>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,tile,false,mode}));
}
}
TEST_CASE("W40-004 routed terrain edits match original commands after reload", "[.world3d-native]")
{
	for (auto tool : {LandscapeTool::Raise,LandscapeTool::Lower,LandscapeTool::Level,LandscapeTool::Clear}) for (bool area : {false,true}) {
		CAPTURE(tool,area); TileIndex target=INVALID_TILE; CommandCost expected; Money expected_money{}; std::vector<uint64_t> expected_map;
		{
			InfoFixture fixture; auto *company=*Company::Iterate().begin();
			AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index); AutoRestoreBackup pause(_pause_mode,PauseModes{});
			for (TileIndex tile : Map::Iterate()) if (IsValidTile(tile) && TileX(tile)>0 && TileY(tile)>0 && TileX(tile)+2<Map::SizeX() && TileY(tile)+2<Map::SizeY() && IsTileType(tile,TileType::Clear)) {
				auto query=TerrainReference(tool,tile,true,area);
				if (query.Succeeded() || tool==LandscapeTool::Level) { target=tile; break; }
			}
			REQUIRE(target!=INVALID_TILE); expected=TerrainReference(tool,target,false,area); expected_money=company->money; expected_map=InfoMapBytes();
		}
		{
			InfoFixture fixture; auto *company=*Company::Iterate().begin();
			AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index); AutoRestoreBackup pause(_pause_mode,PauseModes{});
			const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;
			const PlacementContext context{epoch,company->index.base(),Map::SizeX(),Map::SizeY(),_settings_game.construction.freeform_edges};
			const UI::UiInputResult down=TerrainEvent(UI::UiEventKind::Down),up=TerrainEvent(UI::UiEventKind::Up);
			Picking::PickResult hit{{RenderObjectCategory::Tile,target.base(),epoch},Picking::PickLayer::Terrain,1,{float(TileX(target))+.1f,0,float(TileY(target))+.1f},{0,1,0},{TileX(target),TileY(target)}};
			TerraformTools tools; const SceneStamp stamp{1,1,epoch}; const auto before=InfoMapBytes(); const auto money=company->money;
			const auto preview=tools.Route(down,hit,tool,context,stamp,{}); REQUIRE(preview); REQUIRE(preview.Value().preview); CHECK_FALSE(preview.Value().commit);
			CHECK(InfoMapBytes()==before); CHECK(company->money==money);
			if (area) { hit.point.x+=1; hit.point.z+=1; ++hit.tile.x; ++hit.tile.y; }
			const auto moved=tools.Route(TerrainEvent(UI::UiEventKind::Move),hit,tool,context,stamp,{}); REQUIRE(moved); REQUIRE(moved.Value().preview); CHECK_FALSE(moved.Value().commit);
			CHECK(InfoMapBytes()==before); CHECK(company->money==money);
			const auto result=tools.Route(up,hit,tool,context,stamp,{}); REQUIRE(result); REQUIRE(result.Value().commit); REQUIRE(result.Value().preview);
			CHECK(result.Value().preview->intent==moved.Value().preview->intent);
			CHECK(result.Value().commit->cost.GetCost()==expected.GetCost()); CHECK(result.Value().commit->cost.GetErrorMessage()==expected.GetErrorMessage());
			CHECK(result.Value().commit->cost.Succeeded()==expected.Succeeded()); CHECK(InfoMapBytes()==expected_map); CHECK(company->money==expected_money);
			const auto duplicate=tools.Route(up,hit,tool,context,stamp,{}); REQUIRE(duplicate); CHECK_FALSE(duplicate.Value().commit); CHECK(InfoMapBytes()==expected_map);
		}
	}
}
TEST_CASE("W40-004 Shift cancel and foreign terrain input cannot mutate map", "[.world3d-native]")
{
	InfoFixture fixture; auto *company=*Company::Iterate().begin();
	AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index); AutoRestoreBackup pause(_pause_mode,PauseModes{});
	const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;
	const PlacementContext context{epoch,company->index.base(),Map::SizeX(),Map::SizeY(),_settings_game.construction.freeform_edges}; const SceneStamp stamp{1,1,epoch};
	const Picking::PickResult hit{{RenderObjectCategory::Tile,0,epoch},Picking::PickLayer::Terrain,1,{10.1f,0,12.1f},{0,1,0},{10,12}};
	const auto before=InfoMapBytes(); const auto money=company->money; TerraformTools tools;
	REQUIRE(tools.Route(TerrainEvent(UI::UiEventKind::Down),hit,LandscapeTool::Raise,context,stamp,{}));
	const auto shifted=tools.Route(TerrainEvent(UI::UiEventKind::Up,true),hit,LandscapeTool::Raise,context,stamp,{}); REQUIRE(shifted);
	CHECK(shifted.Value().estimate_only); REQUIRE(shifted.Value().preview); CHECK_FALSE(shifted.Value().commit);
	REQUIRE(tools.Route(TerrainEvent(UI::UiEventKind::Down),hit,LandscapeTool::Raise,context,stamp,{}));
	auto canceled=TerrainEvent(UI::UiEventKind::Up); canceled.consumed=true; canceled.cancel_world=true;
	const auto cancel=tools.Route(canceled,hit,LandscapeTool::Raise,context,stamp,{}); REQUIRE(cancel); CHECK_FALSE(cancel.Value().commit);
	const auto release=tools.Route(TerrainEvent(UI::UiEventKind::Up),hit,LandscapeTool::Raise,context,stamp,{}); REQUIRE(release); CHECK_FALSE(release.Value().commit);
	bool rejected=false; std::thread worker([&] { rejected=!tools.Route(TerrainEvent(UI::UiEventKind::Down),hit,LandscapeTool::Raise,context,stamp,{}); }); worker.join(); CHECK(rejected);
	CHECK_FALSE(tools.Route(TerrainEvent(UI::UiEventKind::Down),hit,LandscapeTool::Canal,context,stamp,{}));
	CHECK_FALSE(tools.Route(TerrainEvent(UI::UiEventKind::Down),hit,LandscapeTool::Raise,context,{1,1,epoch+1},{}));
	CHECK(InfoMapBytes()==before); CHECK(company->money==money);
}
