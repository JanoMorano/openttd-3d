/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/placement.h"
#include "../world3d/frontend/world_input.h"
#include "../world3d/math/screen_ray.h"
#include "../world3d/coordinate.h"
#include "../tile_type.h"
#include "../world3d/frontend/construction_commands.h"
#include "world3d_v2_info_fixture.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../terraform_cmd.h"
using namespace World3D;
using namespace World3D::Frontend;
namespace {
constexpr PlacementContext CONTEXT{9, 0, 64, 64, true};
Picking::PickResult Hit(float x, float z) { return {{RenderObjectCategory::Tile, 0, 9}, Picking::PickLayer::Terrain, 1, {x, 0, z}, {0, 1, 0}, {uint32_t(x), uint32_t(z)}}; }
UI::UiInputResult Event(UI::UiEventKind kind, bool ctrl = false, bool shift = false) {
	UI::UiInputResult out; out.consumed = false;
	out.world = UI::UiInputEvent{kind, {}, UI::UiButton::Left}; out.world->control = ctrl; out.world->shift = shift; return out;
}
}
TEST_CASE("W40-002 placement matches native point and rectangle snapping")
{
	for (float x : {12.f, 12.49f, 12.5f, 12.99f, 13.f}) for (float z : {13.f, 13.49f, 13.5f, 14.f}) {
		const auto hit = Hit(x, z);
		const auto native = WorldTransform::ToOpenTTD(hit.point);
		const Picking::PickTile point{uint32_t((int(native.x) + TILE_SIZE / 2) / TILE_SIZE), uint32_t((int(native.y) + TILE_SIZE / 2) / TILE_SIZE)};
		const Picking::PickTile rectangle{uint32_t(int(native.x) / TILE_SIZE), uint32_t(int(native.y) / TILE_SIZE)};
		for (auto tool : {LandscapeTool::Raise, LandscapeTool::Lower, LandscapeTool::Level}) CHECK(ResolvePlacement(hit, {tool}, CONTEXT) == point);
		for (auto tool : {LandscapeTool::Clear, LandscapeTool::Trees, LandscapeTool::Canal, LandscapeTool::River, LandscapeTool::Sea}) CHECK(ResolvePlacement(hit, {tool}, CONTEXT) == rectangle);
	}
	CHECK(ResolvePlacement(Hit(12.5f, 13.5f), {LandscapeTool::Raise}, CONTEXT) == Picking::PickTile{13, 14});
	CHECK(ResolvePlacement(Hit(12.5f, 13.5f), {LandscapeTool::Clear}, CONTEXT) == Picking::PickTile{12, 13});
	auto invalid = Hit(0, 0); invalid.point.x = -0.01f; CHECK_FALSE(ResolvePlacement(invalid, {LandscapeTool::Raise}, CONTEXT));
	invalid.point.x = NAN; CHECK_FALSE(ResolvePlacement(invalid, {LandscapeTool::Clear}, CONTEXT));
	CHECK_FALSE(ResolvePlacement(Hit(64, 1), {LandscapeTool::Clear}, CONTEXT));
	CHECK_FALSE(ResolvePlacement(Hit(1, 1), {}, CONTEXT));
}
TEST_CASE("W40-002 four actual camera yaws retain the same placement coordinates")
{
	const RenderObjectKey key{RenderObjectCategory::Tile, 0, 9};
	const std::vector<PresentedPickTriangle> facets{
		{{Vec3{12, 0, 13}, {12, 0, 14}, {13, 0, 14}}, key, Picking::PickLayer::Terrain, {12, 13}},
		{{Vec3{12, 0, 13}, {13, 0, 14}, {13, 0, 13}}, key, Picking::PickLayer::Terrain, {12, 13}}};
	WorldInput input; const SceneStamp stamp{1, 1, 9}; REQUIRE(input.Present(stamp, facets));
	for (float yaw : {0, 90, 180, 270}) {
		CameraState camera; camera.target = {12.25f, 0, 13.25f}; camera.yaw = yaw; camera.pitch = 55; camera.distance = 16;
		const auto matrices = BuildCameraMatrices(camera, {{{0, 0, 0}, {64, 8, 64}}, 801.f / 601}); REQUIRE(matrices);
		const auto ray = ScreenPointToRay(*matrices, 801, 601, 400, 300); REQUIRE(ray);
		const auto hit = input.PickPresented(*ray, Event(UI::UiEventKind::Down), stamp); REQUIRE(hit);
		CHECK(ResolvePlacement(*hit, {LandscapeTool::Level}, CONTEXT) == Picking::PickTile{12, 13});
	}
}
TEST_CASE("W40-002 drag submits its exact preview once with release modifiers")
{
	PlacementGesture drag; const PlacementTool tool{LandscapeTool::Raise};
	auto update = drag.Route(Event(UI::UiEventKind::Down), Hit(10.25f, 12.75f), tool, CONTEXT);
	REQUIRE(update.preview); CHECK_FALSE(update.submission); CHECK(drag.Captured());
	update = drag.Route(Event(UI::UiEventKind::Move, true, true), Hit(14.75f, 11.25f), tool, CONTEXT);
	REQUIRE(update.preview); CHECK_FALSE(update.submission);
	const ConstructionIntent expected{9, 0, LevelIntent{{10, 13}, {15, 11}, true, LevelAction::Raise}};
	CHECK(*update.preview == expected);
	update = drag.Route(Event(UI::UiEventKind::Up, true, true), Hit(14.75f, 11.25f), tool, CONTEXT);
	REQUIRE(update.submission); CHECK(*update.submission == expected); CHECK(update.submission == update.preview); CHECK(update.estimate_only); CHECK_FALSE(drag.Captured());
	CHECK_FALSE(drag.Route(Event(UI::UiEventKind::Up), Hit(14, 11), tool, CONTEXT).submission);
}
TEST_CASE("W40-002 cancel UI focus map actor tool and missing hit never submit")
{
	for (int reason = 0; reason < 7; ++reason) {
		PlacementGesture drag; PlacementTool tool{LandscapeTool::Clear}; auto context = CONTEXT;
		REQUIRE(drag.Route(Event(UI::UiEventKind::Down), Hit(10, 11), tool, context).preview);
		auto event = Event(UI::UiEventKind::Move); std::optional<Picking::PickResult> hit = Hit(12, 13);
		switch (reason) {
			case 0: event.cancel_world = true; break;
			case 1: event.consumed = true; break;
			case 2: event.world->kind = UI::UiEventKind::FocusLost; break;
			case 3: ++context.epoch; break;
			case 4: ++context.company; break;
			case 5: tool.kind = LandscapeTool::Trees; break;
			case 6: event.world->kind = UI::UiEventKind::Up; hit.reset(); break;
		}
		CHECK_FALSE(drag.Route(event, hit, tool, context).submission); CHECK_FALSE(drag.Captured());
		CHECK_FALSE(drag.Route(Event(UI::UiEventKind::Up), Hit(12, 13), tool, context).submission);
	}
}

TEST_CASE("W40-002 border policy and each tool retain original command arguments")
{
	for (bool freeform : {false, true}) {
		auto context = CONTEXT; context.freeform_edges = freeform;
		PlacementGesture drag;
		drag.Route(Event(UI::UiEventKind::Down), Hit(60, 60), {LandscapeTool::Clear}, context);
		const auto result = drag.Route(Event(UI::UiEventKind::Up, true), Hit(63.25f, 63.25f), {LandscapeTool::Clear}, context);
		REQUIRE(result.submission); REQUIRE(std::holds_alternative<ClearIntent>(result.submission->action));
		const auto action = std::get<ClearIntent>(result.submission->action);
		CHECK(action.start == Picking::PickTile{60, 60});
		CHECK(action.end == (freeform ? Picking::PickTile{63, 63} : Picking::PickTile{62, 62})); CHECK(action.diagonal);
	}
	for (auto tool : {LandscapeTool::Lower, LandscapeTool::Level, LandscapeTool::Trees, LandscapeTool::Canal, LandscapeTool::River, LandscapeTool::Sea}) {
		PlacementGesture drag; const PlacementTool selected{tool, 7};
		drag.Route(Event(UI::UiEventKind::Down), Hit(10, 11), selected, CONTEXT);
		const auto result = drag.Route(Event(UI::UiEventKind::Up, true), Hit(12, 13), selected, CONTEXT);
		REQUIRE(result.submission);
		if (tool <= LandscapeTool::Level) {
			const auto &action = std::get<LevelIntent>(result.submission->action);
			CHECK(action.mode == (tool == LandscapeTool::Lower ? LevelAction::Lower : LevelAction::Level));
		} else if (tool == LandscapeTool::Trees) {
			const auto &action = std::get<TreeIntent>(result.submission->action); CHECK(action.type == 7); CHECK(action.diagonal);
		} else {
			const auto &action = std::get<WaterIntent>(result.submission->action);
			CHECK(action.kind == (tool == LandscapeTool::Canal ? WaterKind::Canal : tool == LandscapeTool::River ? WaterKind::River : WaterKind::Sea)); CHECK(action.diagonal);
		}
	}
	PlacementGesture drag;
	drag.Route(Event(UI::UiEventKind::Down), Hit(10, 11), {LandscapeTool::Clear}, CONTEXT);
	auto escape = Event(UI::UiEventKind::KeyDown); escape.world->key = UI::UiKey::Escape;
	CHECK_FALSE(drag.Route(escape, Hit(12, 13), {LandscapeTool::Clear}, CONTEXT).submission); CHECK_FALSE(drag.Captured());
}

TEST_CASE("W40-002 resolved drag queries original native coordinates without mutation", "[.world3d-native]")
{
	InfoFixture fixture; REQUIRE(Company::GetNumItems()); auto *company = *Company::Iterate().begin();
	AutoRestoreBackup current(_current_company, company->index), local(_local_company, company->index);
	const auto epoch = Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 0).generation;
	const PlacementContext context{epoch, company->index.base(), Map::SizeX(), Map::SizeY(), _settings_game.construction.freeform_edges};
	auto start = Hit(10.75f, 12.25f), end = Hit(13.49f, 11.75f); start.key.generation = end.key.generation = epoch;
	PlacementGesture drag; const PlacementTool tool{LandscapeTool::Level};
	const auto before = InfoMapBytes(); const auto money = company->money;
	drag.Route(Event(UI::UiEventKind::Down), start, tool, context);
	const auto update = drag.Route(Event(UI::UiEventKind::Up, true, true), end, tool, context);
	REQUIRE(update.submission); REQUIRE(update.estimate_only);
	CHECK(std::get<LevelIntent>(update.submission->action) == LevelIntent{{11, 12}, {13, 12}, true, LevelAction::Level});
	ConstructionCommands commands; const auto actual = commands.QueryConstruction(*update.submission);
	const auto native = ExtractCommandCost(Command<Commands::LevelLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, TileXY(13, 12), {TileXY(13, 12), TileXY(11, 12), true, LevelMode::Level}));
	CHECK(actual.cost.Succeeded() == native.Succeeded()); CHECK(actual.cost.GetCost() == native.GetCost()); CHECK(actual.cost.GetErrorMessage() == native.GetErrorMessage());
	CHECK(InfoMapBytes() == before); CHECK(company->money == money);
}

TEST_CASE("W40-002 Editor water Ctrl chooses sea while Normal Ctrl is diagonal canal")
{
	for (bool editor : {false, true}) for (bool control : {false, true}) {
		auto context = CONTEXT; context.editor = editor;
		PlacementGesture drag; const PlacementTool tool{LandscapeTool::Canal};
		drag.Route(Event(UI::UiEventKind::Down), Hit(10, 11), tool, context);
		const auto result = drag.Route(Event(UI::UiEventKind::Up, control), Hit(12, 13), tool, context);
		REQUIRE(result.submission); const auto &water = std::get<WaterIntent>(result.submission->action);
		CHECK(water.kind == (editor && control ? WaterKind::Sea : WaterKind::Canal));
		CHECK(water.diagonal == (!editor && control));
	}
}
