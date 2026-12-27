/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/pick_result.h"
#include "../world3d/ui/views/land_info.h"
#include "../world3d/world3d.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../openttd.h"
#include "../core/backup_type.hpp"
#include "../window_gui.h"
#include "../world3d/ui/hover_presenter.h"
#include "../world3d/ui/input.h"
#include "world3d_v2_info_fixture.h"
#include "../town.h"
#include "../station_base.h"
#include "../strings_func.h"
#include "../window_func.h"
#include "../table/strings.h"
#include <fstream>
#include <thread>
using namespace World3D;
namespace {
std::vector<uint64_t> MapBytes()
{
	std::vector<uint64_t> out;
	for (auto t : Map::Iterate()) {
		out.push_back(uint64_t(t.type()) | uint64_t(t.height()) << 8 | uint64_t(t.m1()) << 16 | uint64_t(t.m2()) << 24 | uint64_t(t.m3()) << 40 | uint64_t(t.m4()) << 48 | uint64_t(t.m5()) << 56);
		out.push_back(uint64_t(t.m6()) | uint64_t(t.m7()) << 8 | uint64_t(t.m8()) << 16);
	}
	return out;
}
}
TEST_CASE("W39-004 original tile information is exact owned readonly and rejects stale or foreign calls")
{
	AutoRestoreBackup mode(_game_mode, GameMode::Editor); Snapshot::StopTickSnapshotSource();
	struct Cleanup { ~Cleanup() { Snapshot::StopTickSnapshotSource(); World3D::Invalidate(); } } cleanup;
	Map::Allocate(64, 64);
	for (auto tile : Map::Iterate()) { if (IsInnerTile(tile)) MakeClear(tile, ClearGround::Grass, 3); else MakeVoid(tile); SetTileHeight(tile, 4); }
	World3D::Invalidate(); const auto root = Snapshot::PublishAfterGameTick(); REQUIRE(root);
	const auto key = Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 65);
	UI::NativeInfoQueries queries; const auto before = MapBytes();
	const auto info = queries.ReadLandInfo(key, root->world_epoch); REQUIRE(info);
	CHECK(info->key == key); CHECK(info->epoch == root->world_epoch);
	CHECK(info->tile == Picking::PickTile{1, 1}); CHECK(info->height == 4); CHECK(info->elevation == GetTileZ(TileIndex{65}));
	TileDesc original{}; GetTileDesc(TileIndex{65}, original);
	CHECK(info->description.str == original.str); CHECK(info->description.owner == original.owner);
	CHECK(MapBytes() == before);
	for ([[maybe_unused]] auto *window : Window::Iterate()) FAIL("native query created an old information window");
	auto stale = key; ++stale.generation;
	CHECK_FALSE(queries.ReadLandInfo(stale, root->world_epoch));
	CHECK_FALSE(queries.ReadLandInfo(key, root->world_epoch + 1));
	CHECK_FALSE(queries.ReadLandInfo({RenderObjectCategory::Object, 65, key.generation}, root->world_epoch));
	CHECK_FALSE(queries.ReadLandInfo(Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 4095), root->world_epoch));
	std::optional<UI::LandInfo> foreign; std::thread other([&] { foreign = queries.ReadLandInfo(key, root->world_epoch); }); other.join(); CHECK_FALSE(foreign);
	SetTileHeight(TileIndex{65}, 7); const auto changed = queries.ReadLandInfo(key, root->world_epoch); REQUIRE(changed); CHECK(changed->height == 7); CHECK(info->height == 4);
	Map::Allocate(64, 64); CHECK_FALSE(queries.ReadLandInfo(key, root->world_epoch));
}

TEST_CASE("W39-004 one volumetric information panel captures clicks and exposes one close action")
{
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream file(root / "build/v2/W36-004/menu.pack.json"); REQUIRE(file.good());
	const std::string bytes{std::istreambuf_iterator<char>(file), {}}; const auto pack = UI::ReadUiVoxelPack(bytes); REQUIRE(pack);
	UI::TextRun text{"I", 4, 4, {}}; UI::GlyphCoverage glyph; glyph.glyph_id = 73; glyph.advance = 4; glyph.width = glyph.height = 1; glyph.alpha = {255}; text.glyphs.push_back(glyph);
	for (unsigned scale : {1, 2}) {
		const Frontend::SceneStamp stamp{7, 11, 9};
		auto scene = UI::BuildWorldHud(pack.Value(), {800, 600, 800 * scale, 600 * scale}, stamp, text); REQUIRE(scene);
		REQUIRE(UI::AppendInfoPanel(scene.Value(), pack.Value(), {text, text, {text, text}}, 1));
		CHECK(std::count_if(scene.Value().elements.begin(), scene.Value().elements.end(), [](auto &e) { return e.id == UI::InfoPanelControl; }) == 1);
		for (const auto &mesh : scene.Value().meshes) CHECK(mesh.descriptor.bounds.max.z > mesh.descriptor.bounds.min.z);
		UI::UiInputRouter router; router.Present(std::make_shared<const UI::UiScene>(scene.Value()));
		CHECK(router.Route({UI::UiEventKind::Down, {600, 110}, UI::UiButton::Left}, stamp).consumed);
		const auto close = std::find_if(scene.Value().elements.begin(), scene.Value().elements.end(), [](auto &e) { return e.id == UI::InfoCloseControl; }); REQUIRE(close != scene.Value().elements.end());
		const auto &b = close->logical_bounds; const Backend::LogicalPoint point{b.x + b.width / 2, b.y + b.height / 2};
		router.Route({UI::UiEventKind::Down, point, UI::UiButton::Left}, stamp);
		const auto up = router.Route({UI::UiEventKind::Up, point, UI::UiButton::Left}, stamp); REQUIRE(up.action); CHECK(up.action->target == UI::InfoCloseControl);
		CHECK(router.Route({UI::UiEventKind::Move, {250, 400}}, stamp).world);
	}
}

TEST_CASE("W39-004 shared inspection presentation rejects invalid and foreign reads")
{
	UI::NativeInfoQueries queries;
	CHECK_FALSE(UI::ReadInspectionPresentation(queries,{},0));
	bool rejected=false; std::thread other([&]{rejected=!UI::ReadInspectionPresentation(queries,{RenderObjectCategory::Tile,65,1},1);}); other.join(); CHECK(rejected);
}
TEST_CASE("W39-004 shipping inspection presentation copies original town and station text", "[.world3d-native]")
{
	InfoFixture fixture; UnInitWindowSystem(); UI::NativeInfoQueries queries;
	const auto root=Snapshot::LatestTickSnapshot(); REQUIRE(root); const auto before=InfoMapBytes();
	bool house=false,station_found=false;
	for(TileIndex tile:Map::Iterate()) if(IsTileType(tile,TileType::House)) {
		const auto *town=Town::GetByTile(tile); REQUIRE(town);
		const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::House,tile.base());
		const auto view=UI::ReadInspectionPresentation(queries,key,root->world_epoch); REQUIRE(view); REQUIRE(view->identity);
		CHECK(view->identity->first==Snapshot::CurrentSourceKey(RenderObjectCategory::Town,town->index.base()));
		CHECK(view->title==GetString(STR_TOWN_NAME,town->index.base()));
		const auto population=GetString(STR_TOWN_VIEW_POPULATION_HOUSES,town->cache.population,town->cache.num_houses);
		CHECK(std::find(view->rows.begin(),view->rows.end(),population)!=view->rows.end()); house=true; break;
	}
	for(const auto *station:Station::Iterate()) if(station->facilities.Any()) {
		const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Station,station->index.base());
		const auto view=UI::ReadInspectionPresentation(queries,key,root->world_epoch); REQUIRE(view); REQUIRE(view->identity);
		CHECK(view->identity->first==key); CHECK(view->title==GetString(STR_STATION_NAME,station->index.base()));
		CHECK_FALSE(view->rows.empty()); station_found=true; break;
	}
	CHECK(house); CHECK(station_found); CHECK(InfoMapBytes()==before);
	for([[maybe_unused]]auto *window:Window::Iterate()) FAIL("inspection presentation opened Classic window");
}
