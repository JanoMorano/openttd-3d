/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/construction_presenter.h"
#include "world3d_v2_info_fixture.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../terraform_cmd.h"
#include "../tilearea_type.h"
#include "../table/strings.h"
#include "../core/random_func.hpp"
#include <fstream>
using namespace World3D;
using namespace World3D::Frontend;
using namespace World3D::UI;

TEST_CASE("W40-003 preview keeps exact intent and owns solid sloped footprint without mutation", "[.world3d-native]")
{
	InfoFixture fixture; auto *company = *Company::Iterate().begin();
	AutoRestoreBackup current(_current_company, company->index), local(_local_company, company->index);
	AutoRestoreBackup pause(_pause_mode, PauseModes{});
	const auto epoch = Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 0).generation;
	const SceneStamp stamp{7, 11, epoch}; NativeConstructionPresenter presenter;
	TileIndex target = INVALID_TILE; Money expected_cost{};
	for (TileIndex tile : Map::Iterate()) if (IsValidTile(tile) && IsTileType(tile, TileType::Clear)) {
		const auto native = Command<Commands::TerraformLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, tile, {tile, SLOPE_N, true});
		if (std::get<0>(native).Succeeded()) { target = tile; expected_cost = std::get<0>(native).GetCost(); break; }
	}
	REQUIRE(target != INVALID_TILE); const Picking::PickTile p{TileX(target), TileY(target)};
	const ConstructionIntent intent{epoch, company->index.base(), TerraformIntent{p, SLOPE_N, true}};
	const RenderObjectKey key{RenderObjectCategory::Tile, target.base(), epoch};
	std::vector<PresentedPickTriangle> facets{{{{{float(p.x), 1, float(p.y)}, {float(p.x), 1, float(p.y+1)}, {float(p.x+1), 1.25f, float(p.y)}}}, key, Picking::PickLayer::Terrain, p}};
	const auto before = InfoMapBytes(); const auto money = company->money; const auto random = _random;
	const auto result = presenter.Query(intent, stamp, facets); REQUIRE(result); const auto &preview = result.Value();
	CHECK(preview.intent == intent); CHECK(preview.query.disposition == ConstructionDisposition::Estimated);
	CHECK(preview.query.cost.GetCost() == expected_cost);
	CHECK(preview.lines == std::vector<std::string>{GetString(expected_cost < 0 ? STR_MESSAGE_ESTIMATED_INCOME : STR_MESSAGE_ESTIMATED_COST, expected_cost < 0 ? -expected_cost : expected_cost)});
	CHECK(preview.affected == std::vector<Picking::PickTile>{p}); REQUIRE(preview.geometry);
	const auto &mesh = *preview.geometry; CHECK(Scene::ValidateMeshDescriptor(mesh));
	CHECK(mesh.indices.size() == 24); // Closed triangular prism: two caps and six side triangles.
	CHECK(mesh.bounds.min.y == Approx(1.02f)); CHECK(mesh.bounds.max.y == Approx(1.32f));
	for (const auto &colour : mesh.colours) CHECK(colour[1] > colour[0]);
	using Point = std::array<float,3>;
	std::map<std::pair<Point,Point>,std::pair<unsigned,int>> edges;
	for (size_t i=0; i<mesh.indices.size(); i+=3) for (size_t j=0; j<3; ++j) {
		const auto a = mesh.positions[mesh.indices[i+j]], b = mesh.positions[mesh.indices[i+(j+1)%3]];
		Point x{a.x,a.y,a.z}, y{b.x,b.y,b.z}; const int direction = x < y ? 1 : -1;
		if (y < x) std::swap(x,y); auto &edge = edges[{x,y}]; ++edge.first; edge.second += direction;
	}
	for (auto [key, edge] : edges) { CHECK(edge.first == 2); CHECK(edge.second == 0); }
	CHECK(InfoMapBytes() == before); CHECK(company->money == money);
	CHECK(_random.state[0] == random.state[0]); CHECK(_random.state[1] == random.state[1]);
	CHECK_FALSE(presenter.Query(intent, {7, 11, epoch+1}, facets));
	bool foreign = false; std::thread worker([&] { foreign = !presenter.Query(intent, stamp, facets); }); worker.join(); CHECK(foreign);
	auto speck = facets.front(); speck.positions = {Vec3{0, 1, 0}, Vec3{0, 1, 1e-12f}, Vec3{1e-12f, 1, 0}};
	const std::array with_speck{facets.front(), speck}; // Cut ground leaves pieces without area; they carry no preview and must not stop the view.
	const auto specked = presenter.Query(intent, stamp, with_speck); REQUIRE(specked); REQUIRE(specked.Value().geometry); CHECK(specked.Value().geometry->indices == mesh.indices);
	for (auto &f : facets) f.key.generation++;
	const auto stale = presenter.Query(intent, stamp, facets); REQUIRE(stale); CHECK_FALSE(stale.Value().geometry);
	facets.front().key = key; facets.front().visible = false;
	const auto hidden = presenter.Query(intent, stamp, facets); REQUIRE(hidden); CHECK_FALSE(hidden.Value().geometry);
	facets.front().visible = true; facets.front().positions[0].x = NAN;
	CHECK_FALSE(presenter.Query(intent, stamp, facets));
}

TEST_CASE("W40-003 invalid preview localizes original error and marks off-origin blocker red", "[.world3d-native]")
{
	InfoFixture fixture; auto *company = *Company::Iterate().begin();
	AutoRestoreBackup current(_current_company, company->index), local(_local_company, company->index);
	AutoRestoreBackup pause(_pause_mode, PauseModes{});
	const auto epoch = Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 0).generation;
	NativeConstructionPresenter presenter; bool found = false; const auto before = InfoMapBytes();
	for (TileIndex tile : Map::Iterate()) if (IsValidTile(tile)) {
		auto native = Command<Commands::TerraformLand>::Unsafe<CommandCallback>(StringID{0}, nullptr, true, true, tile, {tile, SLOPE_N, true});
		const auto blocker = std::get<2>(native);
		if (std::get<0>(native).Succeeded() || blocker == INVALID_TILE || blocker == tile) continue;
		const Picking::PickTile p{TileX(blocker), TileY(blocker)};
		const PresentedPickTriangle facet{{{{float(p.x), 0, float(p.y)}, {float(p.x), 0, float(p.y+1)}, {float(p.x+1), 0, float(p.y)}}}, {RenderObjectCategory::Tile, blocker.base(), epoch}, Picking::PickLayer::Terrain, p};
		const auto result = presenter.Query({epoch, company->index.base(), TerraformIntent{{TileX(tile), TileY(tile)}, SLOPE_N, true}}, {1, 1, epoch}, {&facet, 1});
		REQUIRE(result); const auto &preview = result.Value(); REQUIRE(preview.geometry);
		CHECK(std::find(preview.affected.begin(), preview.affected.end(), p) != preview.affected.end());
		CHECK(preview.lines.front() == GetString(std::get<0>(native).GetErrorMessage()));
		for (auto colour : preview.geometry->colours) CHECK(colour[0] > colour[1]);
		found = true; break;
	}
	REQUIRE(found); CHECK(InfoMapBytes() == before);
}

TEST_CASE("W40-003 diagonal footprint follows original native iterator", "[.world3d-native]")
{
	InfoFixture fixture; auto *company = *Company::Iterate().begin();
	AutoRestoreBackup current(_current_company, company->index), local(_local_company, company->index);
	const auto epoch = Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 0).generation;
	NativeConstructionPresenter presenter;
	for (bool diagonal : {false, true}) {
		const auto result = presenter.Query({epoch, company->index.base(), ClearIntent{{10,12}, {13,14}, diagonal}}, {1,1,epoch}, {}); REQUIRE(result);
		std::set<Picking::PickTile> expected;
		for (const TileIndex tile : CreateOrthoDiagonalArea(TileXY(13,14), TileXY(10,12), diagonal)) { expected.insert({TileX(tile), TileY(tile)}); }
		CHECK(std::set<Picking::PickTile>(result.Value().affected.begin(), result.Value().affected.end()) == expected);
	}
}

TEST_CASE("W40-003 owned glyph preview panel has volume and passes world input")
{
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream file(root / "build/v2/W36-004/menu.pack.json"); REQUIRE(file.good());
	const std::string bytes{std::istreambuf_iterator<char>(file), {}}; const auto pack = ReadUiVoxelPack(bytes); REQUIRE(pack);
	TextRun run{"L", 5, 6, {}}; GlyphCoverage glyph; glyph.advance = 5; glyph.width = glyph.height = 1; glyph.alpha = {255}; run.glyphs.push_back(glyph);
	for (uint8_t scale : {1, 2}) {
		auto hud = BuildWorldHud(pack.Value(), {800,600,1600,1200}, {7,11,9}, run, {}, scale); REQUIRE(hud);
		ConstructionPreview preview; preview.stamp = hud.Value().stamp; preview.lines = {"L"};
		REQUIRE(AppendConstructionPanel(hud.Value(), pack.Value(), preview, {&run,1}, scale));
		for (const auto &mesh : hud.Value().meshes) CHECK(mesh.descriptor.bounds.max.z > mesh.descriptor.bounds.min.z);
		UiInputRouter router; router.Present(std::make_shared<const UiScene>(hud.Value()));
		CHECK(router.Route({UiEventKind::Down, {100,530}}, preview.stamp).world);
		CHECK_FALSE(AppendConstructionPanel(hud.Value(), pack.Value(), preview, {&run,1}, scale));
		auto wrong = preview; wrong.stamp.world_epoch++;
		CHECK_FALSE(AppendConstructionPanel(hud.Value(), pack.Value(), wrong, {&run,1}, scale));
	}
}
