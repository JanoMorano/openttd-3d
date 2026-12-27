/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_missing_dirty_verifier.cpp Suppressed-event detection and repair. */
#include "../world3d/snapshot/missing_dirty_verifier.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../clear_map.h"
#include "../void_map.h"
#include "../road.h"
#include "../openttd.h"
#include "../world3d/world3d.h"

using namespace World3D::Snapshot;

namespace {
class ScanSource final : public WorldSource {
public:
	uint32_t Width() const override { return width; } uint32_t Height() const override { return height; }
	uint64_t Revision() const override { return 1; }
	ChunkSnapshot ReadChunk(ChunkAddress address) const override { ++reads; return chunks.at(address); }
	EntitySnapshot ReadEntities() const override { return {}; }
	mutable size_t reads = 0; std::map<ChunkAddress, ChunkSnapshot> chunks;
	uint32_t width = 32, height = 16;
};
ScanSource Fixture()
{
	ScanSource source;
	for (uint32_t x : {0, 1}) {
		auto &c = source.chunks[{x, 0}]; const World3D::RenderObjectKey key{World3D::RenderObjectCategory::Tile, x * 16, 1};
		c.terrain.push_back({key, x * 16, 0}); c.infrastructure.push_back({key, x * 16, 0});
		c.structures.push_back({{World3D::RenderObjectCategory::House, x * 16, 1}, x * 16, 0});
		c.vegetation.push_back({key, x * 16, 0}); c.devices.push_back({key, x * 16, 0});
	}
	return source;
}
}

TEST_CASE("W07-015 suppressed changes repaired within full scan and no duplicate tick reads")
{
	SnapshotBuilder builder; auto source = Fixture(); MissingDirtyVerifier verifier;
	const auto original = builder.BuildAfterTick(source, {}, {}, {}, 1); REQUIRE(original);
	source.chunks[{1, 0}].terrain[0].density = 3; source.chunks[{1, 0}].devices[0].crossing = true;
	CHECK_FALSE(builder.BuildAfterTick(source, {}, {}, {}, 1)); source.reads = 0;
	CHECK(verifier.Scan(source, *original, 1).empty()); CHECK(source.reads == 1);
	const auto repairs = verifier.Scan(source, *original, 2); REQUIRE(repairs.size() == 2);
	CHECK(source.reads == 2); CHECK(repairs[0].category == DirtyCategory::Terrain); CHECK(repairs[1].category == DirtyCategory::Device);
	const auto rectangle = std::get<TileDirtyRectangle>(repairs[0].target);
	CHECK(rectangle.x == 16); CHECK(rectangle.y == 0); CHECK(rectangle.width == 16); CHECK(rectangle.height == 16);
	CHECK(verifier.Scan(source, *original, 2).empty()); CHECK(source.reads == 2);
	const auto repaired = builder.BuildAfterTick(source, repairs, {}, {}, 1); REQUIRE(repaired);
	CHECK(repaired->chunks->at({1, 0}).terrain->at(0).density == 3);
	CHECK(repaired->chunks->at({1, 0}).devices->at(0).crossing);
	CHECK(repaired->chunks->at({0, 0}) == original->chunks->at({0, 0}));
	CHECK(original->chunks->at({1, 0}).terrain->at(0).density == 0);
	CHECK_FALSE(original->chunks->at({1, 0}).devices->at(0).crossing);
	CHECK(verifier.Scan(source, *repaired, 3).empty()); CHECK(verifier.Scan(source, *repaired, 4).empty());
}

TEST_CASE("W07-015 every static category is reported exactly and new lifetime restarts cursor")
{
	SnapshotBuilder builder; auto source = Fixture(); MissingDirtyVerifier verifier;
	const auto first = builder.BuildAfterTick(source, {}, {}, {}, 1); REQUIRE(first);
	CHECK(verifier.Scan(source, *first, 1).empty());
	auto &c = source.chunks[{0, 0}]; c.terrain[0].slope = 1; c.infrastructure[0].road_bits = 1;
	c.structures[0].type_id = 1; c.vegetation[0].tree_count = 1; c.devices[0].signal_bits = 1;
	CHECK(verifier.Scan(source, *first, 2).empty()); const auto repair = verifier.Scan(source, *first, 3);
	REQUIRE(repair.size() == 5);
	const std::array categories{DirtyCategory::Terrain, DirtyCategory::Infrastructure, DirtyCategory::Structure, DirtyCategory::Vegetation, DirtyCategory::Device};
	for (size_t i = 0; i < categories.size(); ++i) CHECK(repair[i].category == categories[i]);
	WorldSnapshot lifetime = *first; lifetime.world_epoch = 2;
	const auto reset = verifier.Scan(source, lifetime, 3); CHECK(reset.size() == 5);
}

TEST_CASE("W07-015 known dirty changes are not false positives and dimensions reset cursor")
{
	SnapshotBuilder builder; auto source = Fixture(); MissingDirtyVerifier verifier;
	const auto original = builder.BuildAfterTick(source, {}, {}, {}, 1); REQUIRE(original);
	source.chunks[{0, 0}].terrain[0].density = 3;
	const WorldDirtyEvent dirty[] = {{DirtyCategory::Terrain, TileDirtyRectangle{0, 0, 16, 16}}};
	const auto known = builder.BuildAfterTick(source, dirty, {}, {}, 1); REQUIRE(known);
	source.reads = 0; CHECK(verifier.Scan(source, *known, 1).empty()); CHECK(source.reads == 1);
	source.width = 16;
	const auto resized = builder.BuildAfterTick(source, {}, {}, {}, 1); REQUIRE(resized);
	source.reads = 0; CHECK(verifier.Scan(source, *resized, 1).empty()); CHECK(source.reads == 1);
	WorldSnapshot incompatible = *resized; incompatible.width = 32;
	CHECK(verifier.Scan(source, incompatible, 2).empty()); CHECK(source.reads == 1);
}

#ifndef NDEBUG
TEST_CASE("W07-015 native suppressed height edit repaired within sixteen source completions")
{
	struct Cleanup {
		GameMode mode = _game_mode; PauseModes pause = _pause_mode;
		~Cleanup() { StopTickSnapshotSource(); World3D::Invalidate(); _game_mode = mode; _pause_mode = pause; }
	} cleanup;
	Map::Allocate(64, 64); ResetRoadTypes();
	for (auto tile : Map::Iterate()) { if (IsInnerTile(tile)) MakeClear(tile, ClearGround::Grass, 3); else MakeVoid(tile); SetTileHeight(tile, 0); }
	_game_mode = GameMode::Editor; _pause_mode = {}; World3D::Invalidate();
	const auto before = PublishAfterGameTick(); REQUIRE(before);
	SetTileHeight(TileXY(7, 7), 1); // Intentionally suppress MarkTileDirtyByTile.
	std::shared_ptr<const WorldSnapshot> fixed;
	for (size_t i = 0; i < 16 && !fixed; ++i) fixed = PublishAfterGameTick();
	REQUIRE(fixed); CHECK(fixed->revision == before->revision + 1);
	CHECK(HashContent(fixed->chunks->at({0, 0})) != HashContent(before->chunks->at({0, 0})));
	CHECK(fixed->chunks->at({3, 3}) == before->chunks->at({3, 3}));
	REQUIRE(fixed->dirty_events.size() == 2); CHECK(fixed->dirty_events[0].category == DirtyCategory::Terrain);
	CHECK(fixed->dirty_events[1].category == DirtyCategory::Infrastructure);
	const auto &old_tiles = *before->chunks->at({0, 0}).terrain, &new_tiles = *fixed->chunks->at({0, 0}).terrain;
	const auto at_edit = [](const auto &tiles) { return std::ranges::find_if(tiles, [](const auto &t) { return t.x == 7 && t.y == 7; }); };
	REQUIRE(at_edit(old_tiles) != old_tiles.end()); REQUIRE(at_edit(new_tiles) != new_tiles.end());
	CHECK(at_edit(old_tiles)->slope == 0); CHECK(at_edit(new_tiles)->slope == 8);
}
#endif
