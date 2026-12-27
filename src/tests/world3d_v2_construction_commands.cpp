/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/construction_commands.h"
#include "world3d_v2_info_fixture.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../terraform_cmd.h"
#include "../landscape_cmd.h"
#include "../tree_cmd.h"
#include "../water_cmd.h"
#include "../window_gui.h"
#include "../window_func.h"
#include "../core/random_func.hpp"
#include "../table/strings.h"
#include "../network/network_internal.h"
#include "../network/network.h"
#include <thread>
using namespace World3D;
using namespace World3D::Frontend;

TEST_CASE("W40-001 preserves native off-origin terraform error tile", "[.world3d-native]")
{
	InfoFixture fixture; ConstructionCommands commands;
	REQUIRE(Company::GetNumItems()); auto *company = *Company::Iterate().begin();
	AutoRestoreBackup current(_current_company, company->index), local(_local_company, company->index);
	AutoRestoreBackup pause(_pause_mode, PauseModes{});
	const auto epoch = Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 0).generation;
	const auto before = InfoMapBytes();
	bool found = false;
	for (TileIndex tile : Map::Iterate()) {
		if (!IsValidTile(tile)) continue;
		const auto native = Command<Commands::TerraformLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, tile, {tile, SLOPE_N, true});
		const auto blocker = std::get<2>(native);
		if (std::get<0>(native).Succeeded() || blocker == INVALID_TILE || blocker == tile) continue;
		const auto actual = commands.QueryConstruction({epoch, company->index.base(), TerraformIntent{{TileX(tile), TileY(tile)}, SLOPE_N, true}});
		CHECK(actual.error_tile == Picking::PickTile{TileX(blocker), TileY(blocker)});
		CHECK(actual.additional_cash == std::get<1>(native));
		CHECK(actual.cost.GetErrorMessage() == std::get<0>(native).GetErrorMessage());
		found = true; break;
	}
	REQUIRE(found);
	CHECK(InfoMapBytes() == before);
}

namespace {
// Independent reference goes straight through the original engine, not the V2 adapter.
CommandCost ReferenceCommand(const ConstructionAction &action, bool estimate)
{
	const auto tile = [](Picking::PickTile p) { return TileXY(p.x, p.y); };
	return std::visit([&](const auto &a) -> CommandCost {
		using T = std::decay_t<decltype(a)>;
		if constexpr (std::is_same_v<T, TerraformIntent>) return ExtractCommandCost(Command<Commands::TerraformLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, estimate, tile(a.tile), {tile(a.tile), static_cast<Slope>(a.corners), a.raise}));
		else if constexpr (std::is_same_v<T, LevelIntent>) return ExtractCommandCost(Command<Commands::LevelLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, estimate, tile(a.end), {tile(a.end), tile(a.start), a.diagonal, static_cast<LevelMode>(a.mode)}));
		else if constexpr (std::is_same_v<T, ClearIntent>) return ExtractCommandCost(Command<Commands::ClearArea>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, estimate, tile(a.end), {tile(a.end), tile(a.start), a.diagonal}));
		else if constexpr (std::is_same_v<T, TreeIntent>) return Command<Commands::PlantTree>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, estimate, tile(a.end), {tile(a.end), tile(a.start), a.type, a.diagonal});
		else if constexpr (std::is_same_v<T, WaterIntent>) return Command<Commands::BuildCanal>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, estimate, tile(a.end), {tile(a.end), tile(a.start), static_cast<WaterClass>(a.kind), a.diagonal});
		else throw std::invalid_argument("use the W41 native road reference");
	}, action);
}
ConstructionAction ActionAt(unsigned kind, TileIndex tile)
{
	const Picking::PickTile a{TileX(tile), TileY(tile)}, b{a.x + 1, a.y + 1};
	switch (kind) {
		case 0: return TerraformIntent{a, SLOPE_N, true};
		case 1: return LevelIntent{a, b, false, LevelAction::Raise};
		case 2: return ClearIntent{a, b, true};
		case 3: return TreeIntent{a, b, 255, true};
		default: return WaterIntent{a, b, WaterKind::Canal, false};
	}
}
}

TEST_CASE("W40-001 foreign construction never touches native state")
{
	ConstructionCommands commands; ConstructionIntent intent;
	ConstructionResult result;
	std::thread foreign([&] { result = commands.CommitConstruction(intent); }); foreign.join();
	CHECK(result.disposition == ConstructionDisposition::Rejected);
	CHECK(result.rejection == ConstructionRejection::WrongThread);
	CHECK(commands.QueryConstruction(intent).rejection == ConstructionRejection::StaleWorld);
}

TEST_CASE("W40-001 native query is readonly and commit raises once with exact cost", "[.world3d-native]")
{
	InfoFixture fixture; ConstructionCommands commands;
	REQUIRE(Company::GetNumItems()); auto *company = *Company::Iterate().begin();
	AutoRestoreBackup current(_current_company, company->index), local(_local_company, company->index);
	AutoRestoreBackup pause(_pause_mode, PauseModes{});
	UnInitWindowSystem();
	TileIndex target = INVALID_TILE;
	CommandCost expected{INVALID_STRING_ID};
	for (auto tile : Map::Iterate()) if (IsValidTile(tile) && IsTileType(tile, TileType::Clear)) {
		expected = ExtractCommandCost(Command<Commands::TerraformLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, tile, {tile, SLOPE_N, true}));
		if (expected.Succeeded()) { target = tile; break; }
	}
	REQUIRE(target != INVALID_TILE);
	const auto epoch = Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 0).generation;
	const ConstructionIntent intent{epoch, company->index.base(), TerraformIntent{{TileX(target), TileY(target)}, SLOPE_N, true}};
	const auto before = InfoMapBytes(); const auto money = company->money; const auto height = TileHeight(target);
	const auto random = _random;
	const auto query = commands.QueryConstruction(intent);
	CHECK(query.disposition == ConstructionDisposition::Estimated);
	CHECK(query.cost.GetCost() == expected.GetCost()); CHECK(query.cost.Succeeded() == expected.Succeeded());
	CHECK(InfoMapBytes() == before); CHECK(company->money == money);
	CHECK(_random.state[0] == random.state[0]); CHECK(_random.state[1] == random.state[1]);
	SECTION("local command executes immediately") {
		const auto result = commands.CommitConstruction(intent);
		CHECK(result.disposition == ConstructionDisposition::Executed);
		CHECK(result.cost.GetCost() == expected.GetCost()); CHECK(result.cost.Succeeded());
	}
	SECTION("native server queue executes exactly once only on its assigned frame") {
		AutoRestoreBackup networking(_networking, true), server(_network_server, true);
		AutoRestoreBackup frame(_frame_counter), max_frame(_frame_counter_max);
		struct Queues { Queues() { NetworkFreeLocalCommandQueue(); } ~Queues() { NetworkFreeLocalCommandQueue(); } } queues;
		const auto queued = commands.CommitConstruction(intent);
		CHECK(queued.disposition == ConstructionDisposition::Queued);
		CHECK(InfoMapBytes() == before); CHECK(company->money == money);
		NetworkDistributeCommands();
		_frame_counter = _frame_counter_max + 1;
		NetworkExecuteLocalCommandQueue();
		NetworkExecuteLocalCommandQueue(); // A duplicate poll must not apply the command twice.
	}
	CHECK(TileHeight(target) == height + 1); CHECK(company->money == money - expected.GetCost());
	for ([[maybe_unused]] auto *window : Window::Iterate()) FAIL("V2 command opened a Classic window");

	auto stale = intent; ++stale.epoch;
	CHECK(commands.CommitConstruction(stale).rejection == ConstructionRejection::StaleWorld);
	auto wrong = intent; wrong.company = COMPANY_SPECTATOR.base();
	CHECK(commands.CommitConstruction(wrong).rejection == ConstructionRejection::WrongCompany);
	auto invalid = intent; invalid.action = TerraformIntent{{UINT32_MAX, 1}, SLOPE_N, true};
	CHECK(commands.QueryConstruction(invalid).rejection == ConstructionRejection::InvalidArguments);
	const auto after = InfoMapBytes();
	AutoRestoreBackup paused(_pause_mode, PauseModes{PauseMode::Normal});
	AutoRestoreBackup pause_level(_settings_game.construction.command_pause_level, CommandPauseLevel::NoActions);
	{
		const auto blocked = commands.CommitConstruction(intent);
		CHECK(blocked.disposition == ConstructionDisposition::Failed);
		CHECK(blocked.cost.GetErrorMessage() == STR_ERROR_NOT_ALLOWED_WHILE_PAUSED);
		CHECK(InfoMapBytes() == after);
	}
}

TEST_CASE("W40-001 every typed action preserves native results and query state", "[.world3d-native]")
{
	InfoFixture fixture; ConstructionCommands commands;
	REQUIRE(Company::GetNumItems()); auto *company = *Company::Iterate().begin();
	AutoRestoreBackup current(_current_company, company->index), local(_local_company, company->index);
	AutoRestoreBackup pause(_pause_mode, PauseModes{});
	UnInitWindowSystem();
	const auto epoch = Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 0).generation;
	const Picking::PickTile a{10, 12}, b{12, 13};
	const auto start = TileXY(a.x, a.y), end = TileXY(b.x, b.y);
	const auto before = InfoMapBytes(); const auto money = company->money; const auto random = _random;
	const auto check = [&](ConstructionAction action, CommandCost expected) {
		const auto actual = commands.QueryConstruction({epoch, company->index.base(), std::move(action)});
		CHECK(actual.disposition == (expected.Succeeded() ? ConstructionDisposition::Estimated : ConstructionDisposition::Failed));
		CHECK(actual.cost.GetCost() == expected.GetCost()); CHECK(actual.cost.GetErrorMessage() == expected.GetErrorMessage());
		CHECK(actual.cost.GetExpensesType() == expected.GetExpensesType()); CHECK(actual.cost.GetErrorOwner() == expected.GetErrorOwner());
		CHECK(InfoMapBytes() == before); CHECK(company->money == money);
		CHECK(_random.state[0] == random.state[0]); CHECK(_random.state[1] == random.state[1]);
	};
	for (bool diagonal : {false, true}) {
		check(ClearIntent{a, b, diagonal}, ExtractCommandCost(Command<Commands::ClearArea>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, end, {end, start, diagonal})));
		check(LevelIntent{a, b, diagonal, LevelAction::Raise}, ExtractCommandCost(Command<Commands::LevelLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, end, {end, start, diagonal, LevelMode::Raise})));
		check(LevelIntent{a, b, diagonal, LevelAction::Lower}, ExtractCommandCost(Command<Commands::LevelLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, end, {end, start, diagonal, LevelMode::Lower})));
		check(TreeIntent{a, b, 255, diagonal}, Command<Commands::PlantTree>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, end, {end, start, 255, diagonal}));
		check(WaterIntent{a, b, WaterKind::Canal, diagonal}, Command<Commands::BuildCanal>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, end, {end, start, WaterClass::Canal, diagonal}));
	}
	// Native invalid climate/tree and normal-mode river permission errors survive intact.
	check(TreeIntent{a, b, 254, false}, Command<Commands::PlantTree>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, end, {end, start, 254, false}));
	check(WaterIntent{a, b, WaterKind::River, false}, Command<Commands::BuildCanal>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, end, {end, start, WaterClass::River, false}));
	{
		AutoRestoreBackup spectator_current(_current_company, COMPANY_SPECTATOR), spectator_local(_local_company, COMPANY_SPECTATOR);
		const auto expected = ExtractCommandCost(Command<Commands::TerraformLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, start, {start, SLOPE_N, true}));
		REQUIRE(expected.Failed());
		const auto actual = commands.QueryConstruction({epoch, COMPANY_SPECTATOR.base(), TerraformIntent{a, SLOPE_N, true}});
		CHECK(actual.disposition == ConstructionDisposition::Failed); CHECK(actual.cost.GetErrorMessage() == expected.GetErrorMessage());
		CHECK(commands.CommitConstruction({epoch, COMPANY_SPECTATOR.base(), TerraformIntent{a, SLOPE_N, true}}).disposition == ConstructionDisposition::Failed);
	}
	CHECK(InfoMapBytes() == before); CHECK(company->money == money);
	for ([[maybe_unused]] auto *window : Window::Iterate()) FAIL("query opened a Classic window");
}

TEST_CASE("W40-001 each commit matches an independently reloaded native map economy and RNG", "[.world3d-native]")
{
	for (unsigned kind = 0; kind < 5; ++kind) {
		CAPTURE(kind);
		ConstructionAction action; CommandCost expected; std::vector<uint64_t> expected_map;
		Money expected_money{}; Randomizer expected_random{}; std::array<uint32_t, 3> limits{};
		{
			InfoFixture fixture; REQUIRE(Company::GetNumItems()); auto *company = *Company::Iterate().begin();
			AutoRestoreBackup current(_current_company, company->index), local(_local_company, company->index);
			AutoRestoreBackup pause(_pause_mode, PauseModes{});
			bool found = false;
			for (auto tile : Map::Iterate()) if (IsValidTile(tile) && IsTileType(tile, TileType::Clear) && TileX(tile) + 2 < Map::SizeX() && TileY(tile) + 2 < Map::SizeY()) {
				action = ActionAt(kind, tile);
				if (ReferenceCommand(action, true).Succeeded()) { found = true; break; }
			}
			REQUIRE(found); expected = ReferenceCommand(action, false); REQUIRE(expected.Succeeded());
			expected_map = InfoMapBytes(); expected_money = company->money; expected_random = _random;
			limits = {company->terraform_limit, company->clear_limit, company->tree_limit};
		}
		{
			InfoFixture fixture; REQUIRE(Company::GetNumItems()); auto *company = *Company::Iterate().begin();
			AutoRestoreBackup current(_current_company, company->index), local(_local_company, company->index);
			AutoRestoreBackup pause(_pause_mode, PauseModes{});
			const auto epoch = Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 0).generation;
			ConstructionCommands commands; const ConstructionIntent intent{epoch, company->index.base(), action};
			const auto before = InfoMapBytes(); const auto money = company->money;
			CHECK(commands.QueryConstruction(intent).cost.Succeeded()); CHECK(commands.QueryConstruction(intent).cost.Succeeded());
			CHECK(InfoMapBytes() == before); CHECK(company->money == money);
			const auto actual = commands.CommitConstruction(intent);
			REQUIRE(actual.disposition == ConstructionDisposition::Executed);
			CHECK(actual.cost.GetCost() == expected.GetCost()); CHECK(actual.cost.GetExpensesType() == expected.GetExpensesType());
			CHECK(InfoMapBytes() == expected_map); CHECK(company->money == expected_money);
			CHECK(_random.state[0] == expected_random.state[0]); CHECK(_random.state[1] == expected_random.state[1]);
			CHECK(std::array<uint32_t, 3>{company->terraform_limit, company->clear_limit, company->tree_limit} == limits);
		}
	}
}

TEST_CASE("W40-001 cash errors own their encoded currency arguments", "[.world3d-native]")
{
	InfoFixture fixture; ConstructionCommands commands;
	REQUIRE(Company::GetNumItems()); auto *company = *Company::Iterate().begin();
	AutoRestoreBackup current(_current_company, company->index), local(_local_company, company->index);
	AutoRestoreBackup pause(_pause_mode, PauseModes{});
	TileIndex target = INVALID_TILE;
	for (TileIndex tile : Map::Iterate()) if (IsValidTile(tile) && IsTileType(tile, TileType::Clear)) {
		auto query = Command<Commands::TerraformLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, tile, {tile, SLOPE_N, true});
		if (std::get<0>(query).Succeeded() && std::get<0>(query).GetCost() > 0) { target = tile; break; }
	}
	REQUIRE(target != INVALID_TILE);
	company->money = 0; const auto before = InfoMapBytes();
	auto native = Command<Commands::TerraformLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, false, target, {target, SLOPE_N, true});
	auto &cost = std::get<0>(native); REQUIRE(cost.Failed()); REQUIRE_FALSE(cost.GetEncodedMessage().empty());
	const auto encoded = cost.GetEncodedMessage(); const auto decoded = encoded.GetDecodedString();
	const ConstructionIntent intent{Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 0).generation, company->index.base(), TerraformIntent{{TileX(target), TileY(target)}, SLOPE_N, true}};
	auto actual = commands.CommitConstruction(intent);
	CHECK(actual.cost.GetEncodedMessage() == encoded);
	CHECK(actual.cost.GetErrorMessage() == cost.GetErrorMessage());
	CHECK(commands.QueryConstruction(intent).cost.Succeeded());
	(void)CommandCostWithParam(STR_ERROR_NOT_ENOUGH_CASH_REQUIRES_CURRENCY, Money{987654321});
	CHECK(actual.cost.GetEncodedMessage().GetDecodedString() == decoded);
	CHECK(InfoMapBytes() == before); CHECK(company->money == 0);
}

TEST_CASE("W40-001 partial affordable level retains native missing cash and map", "[.world3d-native]")
{
	ConstructionAction action; Money budget{}, expected_money{}; ConstructionResult expected;
	std::vector<uint64_t> expected_map;
	{
		InfoFixture fixture; REQUIRE(Company::GetNumItems()); auto *company = *Company::Iterate().begin();
		AutoRestoreBackup current(_current_company, company->index), local(_local_company, company->index);
		AutoRestoreBackup pause(_pause_mode, PauseModes{});
		TileIndex start = INVALID_TILE;
		for (TileIndex tile : Map::Iterate()) if (IsValidTile(tile) && IsTileType(tile, TileType::Clear) && TileX(tile)+2 < Map::SizeX() && TileY(tile)+2 < Map::SizeY()) {
			action = ActionAt(1, tile);
			auto first = Command<Commands::TerraformLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, tile, {tile, SLOPE_N, true});
			budget = std::get<0>(first).GetCost();
			if (std::get<0>(first).Succeeded() && budget > 0 && ReferenceCommand(action, true).GetCost() > budget) { start = tile; break; }
		}
		REQUIRE(start != INVALID_TILE); company->money = budget; const auto before = InfoMapBytes();
		const auto end = TileXY(TileX(start)+1, TileY(start)+1);
		auto native = Command<Commands::LevelLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, false, end, {end, start, false, LevelMode::Raise});
		expected.cost = std::get<0>(native); expected.additional_cash = std::get<1>(native);
		if (std::get<2>(native) != INVALID_TILE) expected.error_tile = Picking::PickTile{TileX(std::get<2>(native)), TileY(std::get<2>(native))};
		REQUIRE(expected.cost.Succeeded()); REQUIRE(expected.cost.GetCost() > 0); REQUIRE(expected.additional_cash > 0);
		expected_map = InfoMapBytes(); REQUIRE(expected_map != before); expected_money = company->money;
	}
	{
		InfoFixture fixture; auto *company = *Company::Iterate().begin();
		AutoRestoreBackup current(_current_company, company->index), local(_local_company, company->index);
		AutoRestoreBackup pause(_pause_mode, PauseModes{}); company->money = budget;
		ConstructionCommands commands;
		const auto actual = commands.CommitConstruction({Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 0).generation, company->index.base(), action});
		CHECK(actual.disposition == ConstructionDisposition::Executed);
		CHECK(actual.additional_cash == expected.additional_cash); CHECK(actual.error_tile == expected.error_tile);
		CHECK(actual.cost.GetCost() == expected.cost.GetCost());
		CHECK(InfoMapBytes() == expected_map); CHECK(company->money == expected_money);
	}
}
