/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_tile_dirty_events.cpp Exact spatial invalidation and native notification fixtures. */

#include "../world3d/snapshot/tile_dirty_events.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/world3d.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../viewport_func.h"

using namespace World3D::Snapshot;

static void CheckBatch(const std::vector<WorldDirtyEvent> &events, std::initializer_list<TileDirtyRectangle> expected)
{
	const DirtyCategory categories[] = {DirtyCategory::Terrain, DirtyCategory::Surface,
		DirtyCategory::Infrastructure, DirtyCategory::Structure, DirtyCategory::Vegetation, DirtyCategory::Device};
	REQUIRE(events.size() == expected.size() * 6);
	size_t index = 0;
	for (const auto &rectangle : expected) {
		for (const auto category : categories) {
			const auto &event = events[index++];
			CHECK(event.category == category);
			REQUIRE(std::holds_alternative<TileDirtyRectangle>(event.target));
			const auto &actual = std::get<TileDirtyRectangle>(event.target);
			CHECK(actual.x == rectangle.x); CHECK(actual.y == rectangle.y);
			CHECK(actual.width == rectangle.width); CHECK(actual.height == rectangle.height);
		}
	}
}

TEST_CASE("W07-007 one tile expansion dirties literal corner edge and boundary chunk sets")
{
	struct Fixture { TileDirtyRectangle edit; std::vector<TileDirtyRectangle> expected; };
	const Fixture fixtures[] = {
		{{0, 0, 1, 1}, {{0, 0, 16, 16}}},
		{{63, 63, 1, 1}, {{48, 48, 16, 16}}},
		{{63, 15, 1, 1}, {{48, 0, 16, 16}, {48, 16, 16, 16}}},
		{{15, 15, 1, 1}, {{0, 0, 16, 16}, {0, 16, 16, 16}, {16, 0, 16, 16}, {16, 16, 16, 16}}},
		{{16, 16, 1, 1}, {{0, 0, 16, 16}, {0, 16, 16, 16}, {16, 0, 16, 16}, {16, 16, 16, 16}}},
	};
	for (const auto &fixture : fixtures) {
		TileDirtyEvents collector;
		collector.Mark(fixture.edit, 64, 64);
		const auto batch = collector.Drain();
		REQUIRE(batch.size() == fixture.expected.size() * 6);
		for (size_t i = 0; i < fixture.expected.size(); ++i) {
			const auto &actual = std::get<TileDirtyRectangle>(batch[i * 6].target);
			CHECK(actual.x == fixture.expected[i].x); CHECK(actual.y == fixture.expected[i].y);
			CHECK(actual.width == 16); CHECK(actual.height == 16);
			CHECK(actual.x + actual.width <= 64); CHECK(actual.y + actual.height <= 64);
		}
	}
}

TEST_CASE("W07-007 batches deduplicate exact chunk union without filling distant gaps")
{
	TileDirtyEvents collector;
	collector.Mark({0, 0, 1, 1}, 64, 64);
	collector.Mark({1, 1, 4, 4}, 64, 64);
	collector.Mark({63, 63, 1, 1}, 64, 64);
	collector.Mark({63, 63, 1, 1}, 64, 64);
	const auto first = collector.Drain();
	CheckBatch(first, {{0, 0, 16, 16}, {48, 48, 16, 16}});
	CHECK(collector.Drain().empty());
	collector.Mark({20, 20, 1, 1}, 64, 64);
	CheckBatch(collector.Drain(), {{16, 16, 16, 16}});
	collector.Clear();
	CheckBatch(first, {{0, 0, 16, 16}, {48, 48, 16, 16}});
}

TEST_CASE("W07-007 clips partial chunks and large rectangles without unsigned overflow")
{
	TileDirtyEvents collector;
	collector.Mark({19, 17, UINT32_MAX, UINT32_MAX}, 20, 18);
	CheckBatch(collector.Drain(), {{16, 16, 4, 2}});
	for (const auto rectangle : {TileDirtyRectangle{0, 0, 0, 1}, {0, 0, 1, 0},
		{20, 0, 1, 1}, {0, 18, 1, 1}, {UINT32_MAX, UINT32_MAX, UINT32_MAX, UINT32_MAX}}) {
		collector.Mark(rectangle, 20, 18);
	}
	CHECK(collector.Drain().empty());
	collector.Mark({15, 0, UINT32_MAX, 1}, 20, 18);
	CheckBatch(collector.Drain(), {{0, 0, 16, 16}, {16, 0, 4, 16}});
	collector.Mark({0, 0, 1, 1}, 0, 0);
	CHECK(collector.Drain().empty());
}

TEST_CASE("W07-007 dimension changes and explicit clear discard stale pending map work")
{
	TileDirtyEvents collector;
	collector.Mark({63, 63, 1, 1}, 64, 64);
	collector.Mark({0, 0, 1, 1}, 20, 18);
	CheckBatch(collector.Drain(), {{0, 0, 16, 16}});
	collector.Mark({0, 0, 1, 1}, 20, 18);
	collector.Clear();
	CHECK(collector.Drain().empty());
}

TEST_CASE("W07-007 real tile dirty hook feeds static categories while renderer inactive")
{
	World3D::Invalidate();
	World3D::SetRendererAvailable(false);
	Map::Allocate(64, 64);
	for (auto tile : Map::Iterate()) {
		if (IsInnerTile(tile)) { MakeClear(tile, ClearGround::Grass, 3); } else { MakeVoid(tile); }
		SetTileHeight(tile, 0);
	}
	CHECK_FALSE(World3D::IsActive());
	MarkTileDirtyByTile(TileXY(15, 15));
	MarkTileDirtyByTile(TileXY(15, 15));
	CheckBatch(World3D::DrainTileDirtyEvents(), {{0, 0, 16, 16}, {0, 16, 16, 16}, {16, 0, 16, 16}, {16, 16, 16, 16}});
	CHECK(World3D::DrainTileDirtyEvents().empty());
	MarkTileDirtyByTile(TileXY(63, 63));
	CheckBatch(World3D::DrainTileDirtyEvents(), {{48, 48, 16, 16}});
	World3D::MarkTileDirty(UINT32_MAX, UINT32_MAX);
	CHECK(World3D::DrainTileDirtyEvents().empty());
	MarkTileDirtyByTile(TileXY(1, 1));
	World3D::Invalidate();
	CHECK(World3D::DrainTileDirtyEvents().empty());
	Map::Allocate(128, 64);
	World3D::MarkTileDirty(127, 63);
	Map::Allocate(64, 64);
	CHECK(World3D::DrainTileDirtyEvents().empty());
	World3D::Invalidate();
}
