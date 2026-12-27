/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_snapshot_timing.cpp Publication-only clocks and pause/speed policy. */
#include "../world3d/snapshot/snapshot_timing.h"
#include "../world3d/snapshot/snapshot_builder.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../clear_map.h"
#include "../void_map.h"
#include "../road.h"
#include "../openttd.h"
#include "../gfx_func.h"
#include "../timer/timer_game_tick.h"
#include "../world3d/world3d.h"

using namespace World3D::Snapshot;

namespace {
class TimingSource final : public WorldSource {
public:
	uint32_t Width() const override { return 16; }
	uint32_t Height() const override { return 16; }
	uint64_t Revision() const override { return 1; }
	ChunkSnapshot ReadChunk(ChunkAddress) const override { return {}; }
	EntitySnapshot ReadEntities() const override { return {}; }
};
}

TEST_CASE("W07-012 timing fraction never extrapolates and pause or speed snaps current")
{
	SnapshotTiming previous{1, 100, false, 100}, current{2, 200, false, 100};
	CHECK(InterpolationFraction(previous, current, 199) == 0);
	CHECK(InterpolationFraction(previous, current, 200) == 0);
	CHECK(InterpolationFraction(previous, current, 250) == 0.5);
	CHECK(InterpolationFraction(previous, current, 300) == 1);
	CHECK(InterpolationFraction(previous, current, UINT64_MAX) == 1);
	current.paused = true; CHECK(InterpolationFraction(previous, current, 250) == 1);
	current.paused = false; current.speed_percent = 0;
	CHECK(InterpolationFraction(previous, current, 250) == 1);
	previous.speed_percent = 0; CHECK(InterpolationFraction(previous, current, 250) == 0.5);
	current.published_ns = previous.published_ns;
	CHECK(InterpolationFraction(previous, current, 250) == 1);
}

TEST_CASE("W07-012 only timing policy changes publish while tick advancement is static")
{
	SnapshotBuilder builder; TimingSource source;
	const auto first = builder.BuildAfterTick(source, {}, {}, {}, 1, {17, false, 100});
	REQUIRE(first); CHECK(first->timing.tick == 17); CHECK(first->timing.published_ns > 0);
	CHECK_FALSE(first->timing.paused); CHECK(first->timing.speed_percent == 100);
	CHECK_FALSE(builder.BuildAfterTick(source, {}, {}, {}, 1, {18, false, 100}));
	const auto paused = builder.BuildAfterTick(source, {}, {}, {}, 1, {18, true, 100});
	REQUIRE(paused); CHECK(paused->timing.paused); CHECK(paused->timing.tick == 18);
	CHECK(paused->timing.published_ns >= first->timing.published_ns);
	CHECK(paused->chunks == first->chunks); CHECK(paused->vehicles == first->vehicles);
	CHECK(paused->effects == first->effects); CHECK(paused->presentation == first->presentation);
	CHECK_FALSE(builder.BuildAfterTick(source, {}, {}, {}, 1, {18, true, 100}));
	const auto resumed = builder.BuildAfterTick(source, {}, {}, {}, 1, {19, false, 800});
	REQUIRE(resumed); CHECK_FALSE(resumed->timing.paused); CHECK(resumed->timing.speed_percent == 800);
	CHECK(resumed->revision == 3); CHECK(first->timing.tick == 17);
}

TEST_CASE("W07-012 native settled tick metadata reads actual pause speed and counter")
{
	const auto old_mode = _game_mode; const auto old_pause = _pause_mode; const auto old_speed = _game_speed;
	struct Cleanup {
		GameMode mode; PauseModes pause; uint16_t speed;
		~Cleanup() { StopTickSnapshotSource(); World3D::Invalidate(); _game_mode = mode; _pause_mode = pause; _game_speed = speed; }
	} cleanup{old_mode, old_pause, old_speed};
	Map::Allocate(64, 64); ResetRoadTypes();
	for (auto tile : Map::Iterate()) { if (IsInnerTile(tile)) MakeClear(tile, ClearGround::Grass, 3); else MakeVoid(tile); SetTileHeight(tile, 0); }
	_game_mode = GameMode::Editor; _pause_mode = {}; _game_speed = 100; World3D::Invalidate();
	const auto first = PublishAfterGameTick(); REQUIRE(first);
	CHECK(first->timing.tick == TimerGameTick::counter); CHECK_FALSE(first->timing.paused);
	_pause_mode.Set(PauseMode::Normal);
	const auto paused = PublishAfterGameTick(); REQUIRE(paused); CHECK(paused->timing.paused);
	CHECK(paused->chunks == first->chunks); _game_speed = 0;
	const auto unlimited = PublishAfterGameTick(); REQUIRE(unlimited);
	CHECK(unlimited->timing.speed_percent == 0); CHECK(unlimited->timing.paused);
	CHECK_FALSE(PublishAfterGameTick());
}
