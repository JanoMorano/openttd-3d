/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/views/facility_info.h"
#include "world3d_v2_info_fixture.h"
#include "../station_base.h"
#include "../station_cmd.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../road_cmd.h"
#include "../landscape_cmd.h"
#include "../newgrf_roadstop.h"
#include "../window_gui.h"
#include "../window_func.h"
#include "../signal_func.h"
#include <thread>
using namespace World3D;
TEST_CASE("W39-005 invalid and foreign queries never reach native pools")
{
	UI::NativeInfoQueries owner;
	CHECK_FALSE(UI::ReadFacilityInfo(owner, {}, 0));
	CHECK_FALSE(UI::ReadFacilityInfo(owner, {RenderObjectCategory::Vehicle, 0, 1}, 1));
	std::optional<UI::FacilityInfo> foreign; std::thread other([&] { foreign = UI::ReadFacilityInfo(owner, {RenderObjectCategory::Station, 0, 1}, 1); }); other.join(); CHECK_FALSE(foreign);
}
TEST_CASE("W39-005 native command facilities expose exact roots owner cargo and depot lifetimes", "[.world3d-native]")
{
	InfoFixture fixture; UI::NativeInfoQueries queries;
	REQUIRE(Company::GetNumItems()); const auto company = (*Company::Iterate().begin())->index;
	AutoRestoreBackup current(_current_company, company); AutoRestoreBackup local(_local_company, company);
	std::vector<TileIndex> reserved;
	unsigned command_index = 0;
	for (auto tile : Map::Iterate()) if (IsTileType(tile, TileType::Station)) reserved.push_back(tile);
	const auto place = [&](auto command) {
		const auto index = command_index++;
		for (TileIndex tile : Map::Iterate()) if (IsValidTile(tile) &&
			(IsTileType(tile, TileType::Clear) || IsTileType(tile, TileType::Water)) &&
			std::none_of(reserved.begin(), reserved.end(), [&](auto other) { return std::abs(int(TileX(tile))-int(TileX(other))) < 12 && std::abs(int(TileY(tile))-int(TileY(other))) < 12; }) && command(DoCommandFlags{}, tile).Succeeded()) {
			const auto result = command(DoCommandFlag::Execute, tile); CAPTURE(index, tile.base(), result.GetErrorMessage());
			REQUIRE(result.Succeeded()); reserved.push_back(tile); return tile;
		}
		FAIL("no command-valid native facility site"); return INVALID_TILE;
	};
	place([](auto flags, auto tile) { return Command<Commands::BuildRailStation>::Do(flags, tile, RAILTYPE_RAIL, Axis::X, 1, 1, STAT_CLASS_DFLT, 0, StationID::Invalid(), true); });
	UpdateSignalsInBuffer();
	place([](auto flags, auto tile) { return Command<Commands::BuildRoadStop>::Do(flags, tile, 1, 1, RoadStopType::Bus, false, DiagDirection::NW, ROADTYPE_ROAD, RoadStopClassID{0}, 0, StationID::Invalid(), true); });
	place([](auto flags, auto tile) { return Command<Commands::BuildRoadStop>::Do(flags, tile, 1, 1, RoadStopType::Truck, false, DiagDirection::NW, ROADTYPE_ROAD, RoadStopClassID{0}, 0, StationID::Invalid(), true); });
	place([](auto flags, auto tile) { return Command<Commands::BuildAirport>::Do(flags, tile, 0, 0, StationID::Invalid(), true); });
	place([](auto flags, auto tile) { return Command<Commands::BuildDock>::Do(flags, tile, StationID::Invalid(), true); });
	const auto depot = place([](auto flags, auto tile) { return Command<Commands::BuildRoadDepot>::Do(flags, tile, ROADTYPE_ROAD, DiagDirection::NW); });
	UnInitWindowSystem(); // Original save/command fixture authoring is not V2 UI acceptance.
	const auto root = Snapshot::PublishAfterGameTick(); REQUIRE(root); uint8_t facilities = 0;
	const auto before = InfoMapBytes();
	for (const auto *station : Station::Iterate()) {
		const auto key = Snapshot::CurrentSourceKey(RenderObjectCategory::Station, station->index.base());
		CAPTURE(station->index.base(), station->facilities.base(), station->xy.base(), key.generation);
		const auto info = UI::ReadFacilityInfo(queries, key, root->world_epoch);
		if (!station->facilities.Any()) { CHECK_FALSE(info); continue; } // Native ghost: no displayed facility exists.
		REQUIRE(info);
		CHECK(info->key == key); CHECK(info->native_id == station->index.base()); CHECK(info->owner == station->owner.base()); CHECK(info->facilities == station->facilities.base());
		CHECK(info->tile == Picking::PickTile{TileX(station->xy), TileY(station->xy)}); REQUIRE(info->cargo.size() == NUM_CARGO);
		for (size_t i = 0; i < NUM_CARGO; ++i) { CHECK(info->cargo[i].type == i); CHECK(info->cargo[i].amount == station->goods[i].TotalCount()); }
		facilities |= info->facilities;
		auto stale = key; ++stale.generation; CHECK_FALSE(UI::ReadFacilityInfo(queries, stale, root->world_epoch));
	}
	for (auto kind : {StationFacility::Train, StationFacility::BusStop, StationFacility::TruckStop, StationFacility::Airport, StationFacility::Dock}) CHECK((facilities & (1 << to_underlying(kind))) != 0);
	const auto key = Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, depot.base());
	const auto info = UI::ReadFacilityInfo(queries, key, root->world_epoch); REQUIRE(info); REQUIRE(info->lifetime);
	CHECK(info->kind == UI::FacilityKind::Depot); CHECK(info->owner == company.base());
	CHECK(InfoMapBytes() == before);
	REQUIRE(Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, depot).Succeeded()); CHECK_FALSE(UI::ReadFacilityInfo(queries, key, root->world_epoch));
	REQUIRE(Command<Commands::BuildRoadDepot>::Do(DoCommandFlag::Execute, depot, ROADTYPE_ROAD, DiagDirection::NW).Succeeded());
	const auto replacement = UI::ReadFacilityInfo(queries, key, root->world_epoch); REQUIRE(replacement); CHECK(replacement->lifetime != info->lifetime);
	for ([[maybe_unused]] auto *window : Window::Iterate()) FAIL("query opened a Classic window");
}
