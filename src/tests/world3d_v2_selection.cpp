/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/selection.h"
using namespace World3D;
using namespace World3D::Frontend;
namespace {
constexpr RenderObjectKey STATION{RenderObjectCategory::Station, 4, 7};
Snapshot::WorldSnapshot SelectionRoot(uint64_t epoch = 9, uint64_t revision = 1, uint64_t generation = 7, bool station = true)
{
	Snapshot::WorldSnapshot root; root.world_epoch = epoch; root.revision = revision; root.width = root.height = 64;
	auto chunks = std::make_shared<Snapshot::ChunkDomainsMap>(); auto &chunk = (*chunks)[{0, 0}];
	chunk.terrain = std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::vector<Snapshot::TerrainRecord>{
		{{RenderObjectCategory::Tile, 65, epoch}, 1, 1}, {{RenderObjectCategory::Tile, 66, epoch}, 2, 1}});
	std::vector<Snapshot::StructureRecord> parts;
	if (station) parts = {{{RenderObjectCategory::Station, 4, generation}, 2, 2, Snapshot::StructureClass::Station},
		{{RenderObjectCategory::Station, 4, generation}, 3, 2, Snapshot::StructureClass::Station}};
	chunk.structures = std::make_shared<const std::vector<Snapshot::StructureRecord>>(parts); root.chunks = chunks; return root;
}
Picking::PickResult StationHit(Picking::PickTile tile = {2, 2}) { return {STATION, Picking::PickLayer::Structure, 1, {2, 1, 2}, {0, 1, 0}, tile}; }
}
TEST_CASE("W39-002 multipart selection resolves one stable root not the clicked part")
{
	SelectionState state; const auto root = SelectionRoot();
	REQUIRE(state.Select(StationHit({3, 2}), root)); REQUIRE(state.Current());
	CHECK(state.Current()->key == STATION); CHECK(state.Current()->tile == Picking::PickTile{2, 2});
	REQUIRE(state.Select(StationHit({2, 2}), root)); CHECK(state.Current()->tile == Picking::PickTile{2, 2});
	CHECK_FALSE(state.Select(StationHit({8, 8}), root)); CHECK_FALSE(state.Current());
}
TEST_CASE("W39-002 deletion reuse and map replacement clear selected generations")
{
	SelectionState state; REQUIRE(state.Select(StationHit(), SelectionRoot()));
	state.Refresh(SelectionRoot(9, 2)); REQUIRE(state.Current()); CHECK(state.Current()->key == STATION);
	state.Refresh(SelectionRoot(9, 3, 7, false)); CHECK_FALSE(state.Current());
	CHECK_FALSE(state.Select(StationHit(), SelectionRoot(9, 1))); CHECK_FALSE(state.Current());
	REQUIRE(state.Select(StationHit(), SelectionRoot(9, 4)));
	state.Refresh(SelectionRoot(9, 5, 8)); CHECK_FALSE(state.Current());
	CHECK_FALSE(state.Select(StationHit(), SelectionRoot(9, 5, 8)));
	REQUIRE(state.Select(StationHit(), SelectionRoot(9, 6)));
	state.Refresh(SelectionRoot(10, 1)); CHECK_FALSE(state.Current());
	REQUIRE(state.Select(StationHit(), SelectionRoot(10, 1)));
	auto invalid = SelectionRoot(10, 2); invalid.chunks.reset(); state.Refresh(invalid); CHECK_FALSE(state.Current());
}
TEST_CASE("W39-002 next and previous order deduplicate roots and wrap deterministically")
{
	SelectionState state; const auto root = SelectionRoot();
	const std::array<RenderObjectKey, 4> expected{{{RenderObjectCategory::Tile, 65, 9}, {RenderObjectCategory::Tile, 66, 9}, STATION, {RenderObjectCategory::Tile, 65, 9}}};
	for (auto key : expected) { REQUIRE(state.Cycle(root)); REQUIRE(state.Current()); CHECK(state.Current()->key == key); }
	REQUIRE(state.Cycle(root, false)); CHECK(state.Current()->key == STATION);
	state.Clear(); CHECK_FALSE(state.Current()); REQUIRE(state.Cycle(root, false)); CHECK(state.Current()->key == STATION);
	auto empty = root; empty.revision = 2; empty.chunks = std::make_shared<const Snapshot::ChunkDomainsMap>();
	CHECK_FALSE(state.Cycle(empty)); CHECK_FALSE(state.Current());
}

TEST_CASE("W39-002 UI consumed left clicks must not clear an existing world selection")
{
	const auto root = SelectionRoot(); SelectionState state; REQUIRE(state.Select(StationHit(), root));
	UI::UiInputResult input; input.world = UI::UiInputEvent{UI::UiEventKind::Down, {100, 100}, UI::UiButton::Left};
	// Deliberately inconsistent input still fails closed: consumed wins over a forwarded payload.
	state.Route(input, {}, root); REQUIRE(state.Current()); CHECK(state.Current()->key == STATION);
	input.consumed = false; input.cancel_world = true; state.Route(input, {}, root); REQUIRE(state.Current());
	input.cancel_world = false; input.action = UI::UiAction{UI::UiActionKind::Activate, 8000};
	state.Route(input, {}, root); REQUIRE(state.Current()); input.action.reset();
	input.world->button = UI::UiButton::Right; state.Route(input, {}, root); REQUIRE(state.Current());
	input.world->button = UI::UiButton::Left; state.Route(input, {}, root); CHECK_FALSE(state.Current());
	state.Route(input, StationHit({3, 2}), root); REQUIRE(state.Current()); CHECK(state.Current()->tile == Picking::PickTile{2, 2});
}
