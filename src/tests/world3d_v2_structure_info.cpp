/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/views/structure_info.h"
#include "world3d_v2_info_fixture.h"
#include "../town.h"
#include "../industry.h"
#include "../object_base.h"
#include "../object_map.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../landscape_cmd.h"
#include "../object_cmd.h"
#include "../window_func.h"
#include "../window_gui.h"
#include <thread>
using namespace World3D;
TEST_CASE("W39-006 invalid stale categories and foreign reads cannot inspect native structures")
{
	UI::NativeInfoQueries owner;
	CHECK_FALSE(UI::ReadStructureInfo(owner, {}, 0));
	CHECK_FALSE(UI::ReadStructureInfo(owner, {RenderObjectCategory::Vehicle, 0, 1}, 1));
	std::optional<UI::StructureInfo> foreign; std::thread other([&] { foreign = UI::ReadStructureInfo(owner, {RenderObjectCategory::Town, 0, 1}, 1); }); other.join(); CHECK_FALSE(foreign);
}
TEST_CASE("W39-006 original structures copy population production ownership and reject object reuse", "[.world3d-native]")
{
	InfoFixture fixture; UnInitWindowSystem(); UI::NativeInfoQueries queries;
	const auto root = Snapshot::LatestTickSnapshot(); REQUIRE(root);
	REQUIRE(Town::GetNumItems()); REQUIRE(Industry::GetNumItems()); REQUIRE(Object::GetNumItems());
	const auto before = InfoMapBytes();
	bool house_found = false;
	for (TileIndex tile : Map::Iterate()) if (IsTileType(tile, TileType::House)) {
		const auto key = Snapshot::CurrentSourceKey(RenderObjectCategory::House, tile.base());
		const auto info = UI::ReadStructureInfo(queries, key, root->world_epoch); REQUIRE(info);
		CHECK(info->kind == UI::StructureInfoKind::Town); CHECK(info->key == Snapshot::CurrentSourceKey(RenderObjectCategory::Town, GetTownIndex(tile).base())); house_found = true; break;
	}
	CHECK(house_found);
	for (auto *town : Town::Iterate()) {
		const auto key = Snapshot::CurrentSourceKey(RenderObjectCategory::Town, town->index.base());
		const auto info = UI::ReadStructureInfo(queries, key, root->world_epoch); REQUIRE(info);
		CHECK(info->key == key); CHECK(info->kind == UI::StructureInfoKind::Town); CHECK(info->population == town->cache.population); CHECK(info->houses == town->cache.num_houses);
		AutoRestoreBackup population(town->cache.population, town->cache.population+1);
		const auto refreshed = UI::ReadStructureInfo(queries, key, root->world_epoch); REQUIRE(refreshed); CHECK(refreshed->population == info->population+1);
		auto stale = key; ++stale.generation; CHECK_FALSE(UI::ReadStructureInfo(queries, stale, root->world_epoch)); CHECK_FALSE(UI::ReadStructureInfo(queries, key, root->world_epoch+1));
	}
	for (const auto *industry : Industry::Iterate()) {
		const auto key = Snapshot::CurrentSourceKey(RenderObjectCategory::Industry, industry->index.base());
		const auto info = UI::ReadStructureInfo(queries, key, root->world_epoch); REQUIRE(info);
		CHECK(info->key == key); CHECK(info->kind == UI::StructureInfoKind::Industry); CHECK(info->owner == industry->owner.base()); CHECK(info->type == industry->type);
		REQUIRE(info->production.size() == industry->produced.size());
		for (size_t i=0; i<info->production.size(); ++i) { CHECK(info->production[i].type == industry->produced[i].cargo); CHECK(info->production[i].amount == industry->produced[i].history[LAST_MONTH].production); }
	}
	bool object_found = false, hq_found = false; Object *replace = nullptr;
	for (auto *object : Object::Iterate()) {
		const auto key = Snapshot::CurrentSourceKey(RenderObjectCategory::Object, object->index.base());
		const auto info = UI::ReadStructureInfo(queries, key, root->world_epoch); REQUIRE(info);
		CHECK(info->key == key); CHECK(info->owner == GetTileOwner(object->location.tile).base()); CHECK(info->type == object->type);
		if (object->type == OBJECT_HQ) { hq_found = true; CHECK(info->kind == UI::StructureInfoKind::Headquarters); }
		else { object_found = true; CHECK(info->kind == UI::StructureInfoKind::Object); if (object->type == OBJECT_OWNED_LAND) replace = object; }
	}
	CHECK(object_found); CHECK(hq_found); REQUIRE(replace);
	CHECK(InfoMapBytes() == before);
	const auto key = Snapshot::CurrentSourceKey(RenderObjectCategory::Object, replace->index.base()); const auto tile = replace->location.tile;
	AutoRestoreBackup current(_current_company, GetTileOwner(tile));
	REQUIRE(Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute, tile).Succeeded()); CHECK_FALSE(UI::ReadStructureInfo(queries, key, root->world_epoch));
	REQUIRE(Command<Commands::BuildObject>::Do(DoCommandFlag::Execute, tile, OBJECT_OWNED_LAND, 0).Succeeded());
	const auto replacement = Snapshot::CurrentSourceKey(RenderObjectCategory::Object, GetObjectIndex(tile).base());
	CHECK(replacement != key); CHECK_FALSE(UI::ReadStructureInfo(queries, key, root->world_epoch)); CHECK(UI::ReadStructureInfo(queries, replacement, root->world_epoch));
	for ([[maybe_unused]] auto *window : Window::Iterate()) FAIL("structure query opened a Classic window");
}
