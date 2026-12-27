/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d.cpp Tests for renderer-neutral World3D components. */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/camera.h"
#include "../world3d/chunk_cache.h"
#include "../world3d/coordinate.h"
#include "../world3d/drawable_lifecycle.h"
#include "../world3d/input_capture.h"
#include "../world3d/render_data.h"
#include "../world3d/terrain_mesh.h"
#include "../world3d/world3d.h"

#include "../gfx_type.h"
#include "../landscape.h"
#include "../clear_map.h"
#include "../map_func.h"
#include "../rail_map.h"
#include "../road.h"
#include "../road_map.h"
#include "../tree_map.h"
#include "../tunnel_map.h"
#include "../water_map.h"
#include "../settings_internal.h"
#include "../timer/timer_game_tick.h"

#include "../safeguards.h"

namespace World3D {

TEST_CASE("World3D drawable lifecycle never renders zero-sized drawables")
{
	DrawableLifecycleGate gate;
	CHECK_FALSE(gate.Observe({0, 603}).render_allowed);
	CHECK_FALSE(gate.Observe({801, 0}).render_allowed);
	CHECK_FALSE(gate.Observe({0, 0}).render_allowed);
	CHECK(gate.SkippedZeroDrawables() == 3);

	const DrawableLifecycleFrame first = gate.Observe({801, 603});
	REQUIRE(first.render_allowed);
	CHECK(first.generation == 1);
	CHECK(first.drawable.width == 801);
	CHECK(first.drawable.height == 603);

	CHECK(gate.Observe({801, 603}).generation == first.generation);
	CHECK(gate.Observe({1602, 1206}).generation == first.generation + 1);
	CHECK_FALSE(gate.Observe({0, 1206}).render_allowed);
	CHECK(gate.Observe({1602, 1206}).generation == first.generation + 2);
}

class SyntheticTileSource final : public TileSource {
public:
	SyntheticTileSource(uint32_t width, uint32_t height) : width(width), height(height) {}

	uint32_t Width() const override { return this->width; }
	uint32_t Height() const override { return this->height; }
	TileSample Read(uint32_t x, uint32_t y) const override
	{
		auto overridden = std::ranges::find_if(this->override_tiles, [&](const TileSample &tile) { return tile.x == x && tile.y == y; });
		if (overridden != this->override_tiles.end()) return *overridden;
		TileSample tile{x, y, static_cast<uint8_t>((x + y) % 8), static_cast<uint8_t>((x + y) % 15)};
		tile.kind = static_cast<TileKind>((x + y) % 5);
		tile.road_bits = 0x0F;
		tile.rail_bits = 0x3F;
		return tile;
	}
	void Set(TileSample tile)
	{
		auto existing = std::ranges::find_if(this->override_tiles, [&](const TileSample &candidate) { return candidate.x == tile.x && candidate.y == tile.y; });
		if (existing == this->override_tiles.end()) {
			this->override_tiles.push_back(tile);
		} else {
			*existing = tile;
		}
	}

private:
	uint32_t width;
	uint32_t height;
	std::vector<TileSample> override_tiles;
};

TEST_CASE("World3D coordinate conversion has one orientation and scale")
{
	const Vec3 west = Coordinate::TileCorner(7, 11, 3, 0x01, 0);
	const Vec3 south = Coordinate::TileCorner(7, 11, 3, 0x01, 1);
	const Vec3 north = Coordinate::TileCorner(7, 11, 3, 0x01, 3);
	CHECK(west.x == 8.0f);
	CHECK(west.z == 11.0f);
	CHECK(west.y == 1.0f);
	CHECK(south.x == 8.0f);
	CHECK(south.z == 12.0f);
	CHECK(north.x == 7.0f);
	CHECK(north.z == 11.0f);

	const Vec3 maximum = Coordinate::TileCorner(UINT16_MAX, UINT16_MAX, UINT8_MAX, 0, 2);
	CHECK(std::isfinite(maximum.x));
	CHECK(std::isfinite(maximum.y));
	CHECK(std::isfinite(maximum.z));
}

TEST_CASE("W06-018 every terrain corner matches authoritative slope heights")
{
	static constexpr std::array<Slope, 19> slopes = {
		SLOPE_FLAT, SLOPE_W, SLOPE_S, SLOPE_SW, SLOPE_E, SLOPE_EW,
		SLOPE_SE, SLOPE_WSE, SLOPE_N, SLOPE_NW, SLOPE_NS, SLOPE_NWS,
		SLOPE_NE, SLOPE_ENW, SLOPE_SEN,
		SLOPE_STEEP_W, SLOPE_STEEP_S, SLOPE_STEEP_E, SLOPE_STEEP_N,
	};
	for (uint8_t base : {0, 3, 255}) {
		for (Slope slope : slopes) {
			for (uint8_t corner = 0; corner < 4; ++corner) {
				CAPTURE(base, slope, corner);
				const float expected = (base + GetSlopeZInCorner(slope, static_cast<Corner>(corner))) * Coordinate::HEIGHT_SCALE;
				CHECK(Coordinate::TileCorner(7, 11, base, slope, corner).y == expected);
			}
		}
	}
	CHECK(Coordinate::TileCorner(7, 11, 3, SLOPE_STEEP_W, 0).y == 1.25f);
	CHECK(Coordinate::TileCorner(7, 11, 3, SLOPE_STEEP_W, 2).y == 0.75f);
}

TEST_CASE("World presentation setting round-trips and defaults old data to Classic")
{
	const SettingDesc *setting = GetSettingFromName("game_creation.world_presentation");
	REQUIRE(setting != nullptr);
	const IntSettingDesc *integer = setting->AsIntSetting();
	REQUIRE(integer != nullptr);
	CHECK(setting->save.version_from == SaveLoadVersion::WorldPresentation);

	GameSettings source{};
	integer->MakeValueValidAndWrite(&source, to_underlying(WorldPresentation::Voxel));
	const std::string encoded = integer->FormatValue(&source);
	CHECK(encoded == "voxel");

	GameSettings restored{};
	integer->MakeValueValidAndWrite(&restored, integer->ParseValue(encoded));
	CHECK(restored.game_creation.world_presentation == WorldPresentation::Voxel);
	integer->ResetToDefault(&restored);
	CHECK(restored.game_creation.world_presentation == WorldPresentation::Classic);
	integer->MakeValueValidAndWrite(&restored, 255);
	CHECK(restored.game_creation.world_presentation == WorldPresentation::Classic);
	restored.game_creation.world_presentation = WorldPresentation::Voxel;
	restored.game_creation.landscape = LandscapeType::Toyland;
	NormalizeWorldPresentation(restored.game_creation);
	CHECK(restored.game_creation.landscape == LandscapeType::Temperate);
}

TEST_CASE("World3D mesh covers flat, normal, steep, and half-tile slopes")
{
	static constexpr std::array<uint8_t, 19> slopes = {
		0x00, 0x01, 0x02, 0x04, 0x08, 0x03, 0x05, 0x06, 0x09, 0x0A,
		0x0C, 0x07, 0x0B, 0x0D, 0x0E, 0x17, 0x1B, 0x1D, 0x1E,
	};
	for (uint8_t slope : slopes) {
		Mesh mesh = BuildTileMesh({2, 3, 4, slope, TileKind::Clear});
		CAPTURE(static_cast<int>(slope));
		REQUIRE(mesh.vertices.size() == 12);
		for (const Vertex &vertex : mesh.vertices) {
			CHECK(std::isfinite(vertex.position.x));
			CHECK(std::isfinite(vertex.position.y));
			CHECK(std::isfinite(vertex.position.z));
		}
		for (size_t vertex = 0; vertex < mesh.vertices.size(); vertex += 3) {
			const Vec3 &a = mesh.vertices[vertex].position;
			const Vec3 &b = mesh.vertices[vertex + 1].position;
			const Vec3 &c = mesh.vertices[vertex + 2].position;
			const Vec3 ab{b.x - a.x, b.y - a.y, b.z - a.z};
			const Vec3 ac{c.x - a.x, c.y - a.y, c.z - a.z};
			CHECK(ab.z * ac.x - ab.x * ac.z > 0.0f);
		}
	}

	for (uint8_t corner = 0; corner < 4; ++corner) {
		const uint8_t half_tile = 0x17 | 0x20 | (corner << 6);
		CHECK(BuildTileMesh({2, 3, 4, half_tile, TileKind::Clear}).vertices.size() == 12);
	}
}

TEST_CASE("World3D adjacent tiles share exact edge vertices")
{
	const Vec3 east_north = Coordinate::TileCorner(10, 10, 5, 0, 0);
	const Vec3 neighbour_north = Coordinate::TileCorner(11, 10, 5, 0, 3);
	const Vec3 east_south = Coordinate::TileCorner(10, 10, 5, 0, 1);
	const Vec3 neighbour_west = Coordinate::TileCorner(11, 10, 5, 0, 2);
	CHECK(east_north.x == neighbour_north.x);
	CHECK(east_north.y == neighbour_north.y);
	CHECK(east_north.z == neighbour_north.z);
	CHECK(east_south.x == neighbour_west.x);
	CHECK(east_south.y == neighbour_west.y);
	CHECK(east_south.z == neighbour_west.z);

	const Vec3 raised_north = Coordinate::TileCorner(10, 10, 5, 0x03, 0);
	const Vec3 raised_neighbour_north = Coordinate::TileCorner(11, 10, 5, 0x0C, 3);
	const Vec3 raised_south = Coordinate::TileCorner(10, 10, 5, 0x03, 1);
	const Vec3 raised_neighbour_south = Coordinate::TileCorner(11, 10, 5, 0x0C, 2);
	CHECK(raised_north.x == raised_neighbour_north.x);
	CHECK(raised_north.y == raised_neighbour_north.y);
	CHECK(raised_north.z == raised_neighbour_north.z);
	CHECK(raised_south.x == raised_neighbour_south.x);
	CHECK(raised_south.y == raised_neighbour_south.y);
	CHECK(raised_south.z == raised_neighbour_south.z);
}

TEST_CASE("World3D road and railway overlays follow terrain elevation")
{
	const Mesh road = BuildTileMesh({4, 4, 3, 0x01, TileKind::Road, 0x01});
	REQUIRE(road.vertices.size() > 12);
	const auto [road_low, road_high] = std::minmax_element(road.vertices.begin() + 12, road.vertices.end(), [](const Vertex &a, const Vertex &b) {
		return a.position.y < b.position.y;
	});
	CHECK(road_low->position.y < road_high->position.y);

	const Mesh railway = BuildTileMesh({4, 4, 3, 0x02, TileKind::Railway, 0, 0x01});
	REQUIRE(railway.vertices.size() > 12);
	const auto [rail_low, rail_high] = std::minmax_element(railway.vertices.begin() + 12, railway.vertices.end(), [](const Vertex &a, const Vertex &b) {
		return a.position.y < b.position.y;
	});
	CHECK(rail_low->position.y < rail_high->position.y);
}

TEST_CASE("World3D foundations, bridges, structures, and devices produce block geometry")
{
	TileSample foundation{4, 4, 2, 0x01, TileKind::Road, 0x01};
	foundation.has_foundation = true;
	foundation.surface_base_height = 3;
	foundation.surface_slope = 0;
	CHECK(BuildTileMesh(foundation).vertices.size() > 18);

	TileSample bridge{5, 4, 2, 0, TileKind::Railway, 0, 0x01};
	bridge.has_bridge = true;
	bridge.bridge_axis = 0;
	bridge.bridge_height = 6;
	bridge.bridge_transport = 1;
	CHECK(BuildTileMesh(bridge).vertices.size() >= 12 + 72);

	TileSample station{6, 4, 2, 0, TileKind::Railway};
	station.structure = StructureKind::Station;
	station.logical_id = 12;
	station.footprint_x = 2;
	station.signal_bits = 1;
	station.signal_states = 1;
	CHECK(BuildTileMesh(station).vertices.size() >= 12 + 72);

	TileSample crossing{7, 4, 2, 0, TileKind::Road};
	crossing.crossing = true;
	crossing.crossing_barred = true;
	CHECK(BuildTileMesh(crossing).vertices.size() == 48);
}

TEST_CASE("World3D vegetation and landscape details are emitted as instances")
{
	TileSample tile{3, 3, 1, 0, TileKind::Clear};
	tile.tree_count = 4;
	tile.field_type = 2;
	tile.fence_edges = 0x0F;
	tile.coast = true;
	const std::vector<Instance> instances = BuildTileInstances(tile);
	CHECK(instances.size() == 13);
}

TEST_CASE("World3D moving snapshots interpolate without changing their source")
{
	const std::vector<MovingObjectSample> previous = {{7, {0.0f, 1.0f, 2.0f}, 0}};
	const std::vector<MovingObjectSample> current = {{7, {2.0f, 3.0f, 6.0f}, 2}, {8, {8.0f, 1.0f, 4.0f}, 1}};
	const std::vector<MovingObjectSample> halfway = InterpolateMovingObjects(previous, current, 0.5f);
	REQUIRE(halfway.size() == 2);
	CHECK(halfway[0].position.x == 1.0f);
	CHECK(halfway[0].position.y == 2.0f);
	CHECK(halfway[0].position.z == 4.0f);
	CHECK(halfway[1].position.x == 8.0f);
	CHECK(current[0].position.x == 2.0f);
}

TEST_CASE("World3D chunk cache is bounded to five by five 16x16 chunks")
{
	SyntheticTileSource source(128, 128);
	ChunkCache cache;
	CHECK(cache.Update(source, {3, 3}));
	CHECK(cache.Chunks().size() == 25);
	for (const ChunkMesh &chunk : cache.Chunks()) CHECK(chunk.mesh.vertices.size() >= 16 * 16 * 12);
	CHECK_FALSE(cache.Update(source, {3, 3}));
	CHECK(cache.Update(source, {4, 3}));
	CHECK(cache.Chunks().size() == ChunkCache::MAX_CHUNKS);
	cache.Clear();
	CHECK(cache.Chunks().empty());
}

TEST_CASE("World3D dirty events rebuild only chunks whose content changed")
{
	SyntheticTileSource source(64, 64);
	ChunkCache cache;
	REQUIRE(cache.Update(source, {1, 1}));
	const size_t initial_rebuilds = cache.RebuildCount();

	cache.MarkTileDirty(15, 15);
	CHECK_FALSE(cache.Update(source, {1, 1}));
	CHECK(cache.RebuildCount() == initial_rebuilds);

	TileSample changed = source.Read(15, 15);
	changed.kind = TileKind::Water;
	source.Set(changed);
	cache.MarkTileDirty(15, 15);
	CHECK(cache.Update(source, {1, 1}));
	CHECK(cache.RebuildCount() == initial_rebuilds + 1);
	CHECK_FALSE(cache.Verify(source));

	TileSample neighbour = source.Read(16, 15);
	neighbour.kind = TileKind::Railway;
	source.Set(neighbour);
	cache.MarkTileDirty(15, 15);
	CHECK(cache.Update(source, {1, 1}));
	CHECK(cache.RebuildCount() == initial_rebuilds + 2);
}

TEST_CASE("World3D synthetic source preserves supported tile classes and infrastructure")
{
	SyntheticTileSource source(16, 16);
	std::array<bool, 5> found{};
	for (uint32_t x = 0; x < 5; ++x) {
		const TileSample tile = source.Read(x, 0);
		found[static_cast<size_t>(tile.kind)] = true;
		CHECK(tile.road_bits == 0x0F);
		CHECK(tile.rail_bits == 0x3F);
	}
	CHECK(std::ranges::all_of(found, [](bool value) { return value; }));
}

TEST_CASE("World3D OpenTTD adapter converts a synthetic map to neutral data")
{
	Map::Allocate(64, 64);
	ResetRoadTypes();
	const TileIndex clear = TileXY(5, 5);
	const TileIndex water = TileXY(6, 5);
	const TileIndex road = TileXY(7, 5);
	const TileIndex rail = TileXY(8, 5);
	const TileIndex other = TileXY(9, 5);
	MakeClear(clear, ClearGround::Grass, 0);
	MakeSea(water);
	MakeRoadNormal(road, ROAD_X, ROADTYPE_ROAD, INVALID_ROADTYPE, TownID::Invalid(), OWNER_NONE, OWNER_NONE);
	MakeRailNormal(rail, OWNER_NONE, TRACK_BIT_CROSS, RAILTYPE_RAIL);
	SetTileType(other, TileType::House);

	OpenTTDMapAdapter adapter;
	CHECK(adapter.Width() == 64);
	CHECK(adapter.Height() == 64);
	CHECK(adapter.Read(5, 5).kind == TileKind::Clear);
	CHECK(adapter.Read(6, 5).kind == TileKind::Water);
	const TileSample road_sample = adapter.Read(7, 5);
	CHECK(road_sample.kind == TileKind::Road);
	CHECK(road_sample.road_bits == ROAD_X.base());
	const TileSample rail_sample = adapter.Read(8, 5);
	CHECK(rail_sample.kind == TileKind::Railway);
	CHECK(rail_sample.rail_bits == TRACK_BIT_CROSS.base());
	CHECK(adapter.Read(9, 5).kind == TileKind::Other);
	CHECK(adapter.Read(64, 64).kind == TileKind::Other);
}

TEST_CASE("World3D OpenTTD adapter preserves live vegetation and transport-device state")
{
	Map::Allocate(64, 64);
	ResetRoadTypes();
	const TileIndex tree = TileXY(5, 6);
	const TileIndex field = TileXY(6, 6);
	const TileIndex signal = TileXY(7, 6);
	const TileIndex crossing = TileXY(8, 6);
	const TileIndex rail_depot = TileXY(9, 6);
	const TileIndex road_depot = TileXY(10, 6);
	const TileIndex tunnel = TileXY(11, 6);
	MakeTree(tree, TREE_TEMPERATE, 3, TreeGrowthStage::Grown, TreeGround::Shore, 3);
	MakeField(field, 2, IndustryID::Invalid());
	SetFence(field, DiagDirection::NE, 1);
	MakeRailNormal(signal, OWNER_NONE, TrackBits{Track::X}, RAILTYPE_RAIL);
	SetHasSignals(signal, true);
	SetPresentSignals(signal, 0x03);
	SetSignalStates(signal, 0x01);
	MakeRoadCrossing(crossing, OWNER_NONE, OWNER_NONE, OWNER_NONE, Axis::X, RAILTYPE_RAIL, ROADTYPE_ROAD, INVALID_ROADTYPE, TownID::Invalid());
	SetCrossingBarred(crossing, true);
	MakeRailDepot(rail_depot, OWNER_NONE, DepotID{1}, DiagDirection::NE, RAILTYPE_RAIL);
	MakeRoadDepot(road_depot, OWNER_NONE, DepotID{2}, DiagDirection::SW, ROADTYPE_ROAD);
	MakeRailTunnel(tunnel, OWNER_NONE, DiagDirection::NW, RAILTYPE_RAIL);

	OpenTTDMapAdapter adapter;
	CHECK(adapter.Read(5, 6).tree_count == 4);
	CHECK(adapter.Read(5, 6).coast);
	CHECK(adapter.Read(6, 6).field_type == 3);
	CHECK(adapter.Read(6, 6).fence_edges != 0);
	CHECK(adapter.Read(7, 6).signal_bits == 0x03);
	CHECK(adapter.Read(7, 6).signal_states == 0x01);
	CHECK(adapter.Read(8, 6).crossing);
	CHECK(adapter.Read(8, 6).crossing_barred);
	CHECK(adapter.Read(9, 6).structure == StructureKind::RailDepot);
	CHECK(adapter.Read(10, 6).structure == StructureKind::RoadDepot);
	CHECK(adapter.Read(11, 6).structure == StructureKind::TunnelPortal);
}

TEST_CASE("World3D free camera moves, looks, and produces a perspective matrix")
{
	Camera camera;
	camera.Reset(128, 128);
	const Vec3 start = camera.Position();
	CHECK(camera.Move('W'));
	CHECK((camera.Position().x != start.x || camera.Position().z != start.z));
	const float normal_distance = std::hypot(camera.Position().x - start.x, camera.Position().z - start.z);
	const Vec3 before_fast = camera.Position();
	CHECK(camera.Move(WKC_SHIFT | 'W'));
	CHECK(std::hypot(camera.Position().x - before_fast.x, camera.Position().z - before_fast.z) > normal_distance);
	CHECK(camera.Move('E'));
	CHECK(camera.Position().y > before_fast.y);
	camera.Look(30, -10);
	for (float value : camera.ViewProjection(16.0f / 9.0f)) CHECK(std::isfinite(value));
}

TEST_CASE("World3D mode repeatedly switches without stale active state")
{
	Map::Allocate(64, 64);
	SetRendererAvailable(true);
	for (int iteration = 0; iteration < 20; ++iteration) {
		CHECK(HandleKeypress(WKC_CTRL | WKC_F3));
		CHECK(IsActive());
		CHECK(HandleKeypress(WKC_CTRL | WKC_F3));
		CHECK_FALSE(IsActive());
	}
	CHECK(HandleKeypress(WKC_CTRL | WKC_F3));
	CHECK(HandleKeypress(WKC_ESC));
	CHECK_FALSE(IsActive());
	SetRendererAvailable(false);
	CHECK_FALSE(HandleKeypress(WKC_CTRL | WKC_F3));
	Invalidate();
}

TEST_CASE("World3D restores only a requested active state after renderer recreation")
{
	Map::Allocate(64, 64);
	SetRendererAvailable(false);
	CHECK_FALSE(RestoreActiveAfterRendererRecreation(true));
	CHECK_FALSE(IsActive());
	SetRendererAvailable(true);
	CHECK(RestoreActiveAfterRendererRecreation(false));
	CHECK_FALSE(IsActive());
	CHECK(RestoreActiveAfterRendererRecreation(true));
	CHECK(IsActive());
	SetRendererAvailable(false);
	Invalidate();
}

TEST_CASE("World3D input capture requires an unconsumed viewport drag and always releases")
{
	InputCaptureState capture;
	CHECK_FALSE(capture.ArmViewportDrag(false, false));
	CHECK_FALSE(capture.ArmViewportDrag(true, true));
	CHECK_FALSE(capture.IsCaptured());

	CHECK(capture.ArmViewportDrag(true, false));
	CHECK_FALSE(capture.IsCaptured()); // Click without a drag never captures.
	CHECK_FALSE(capture.BeginViewportDrag(true, false)); // A held click alone is not a drag.
	CHECK(capture.BeginViewportDrag(true, true));
	CHECK(capture.IsCaptured());
	CHECK_FALSE(capture.BeginViewportDrag(true, true));
	CHECK(capture.Release(InputCaptureEvent::DragEnd));
	CHECK_FALSE(capture.IsCaptured());

	for (int iteration = 0; iteration < 100; ++iteration) {
		CHECK(capture.ArmViewportDrag(true, false));
		CHECK(capture.BeginViewportDrag(true, true));
		CHECK(capture.Release(InputCaptureEvent::FocusLost));
		CHECK_FALSE(capture.Release(InputCaptureEvent::FocusLost));
		CHECK_FALSE(capture.IsCaptured());
	}

	for (InputCaptureEvent event : {InputCaptureEvent::Escape, InputCaptureEvent::ModeExit, InputCaptureEvent::RendererFailure, InputCaptureEvent::Shutdown}) {
		CHECK(capture.ArmViewportDrag(true, false));
		CHECK(capture.BeginViewportDrag(true, true));
		CHECK(capture.Release(event));
		CHECK_FALSE(capture.Release(event));
		CHECK_FALSE(capture.IsCaptured());
	}
}

TEST_CASE("World3D renderer failure records the resource and atomically returns to Classic")
{
	Map::Allocate(64, 64);
	_settings_game.game_creation.world_presentation = WorldPresentation::Voxel;
	_settings_newgame.game_creation.world_presentation = WorldPresentation::Voxel;
	SetRendererAvailable(true);
	REQUIRE(HandleKeypress(WKC_CTRL | WKC_F3));
	REQUIRE(ArmViewportDrag(false));
	REQUIRE(BeginViewportDrag(true));
	REQUIRE(IsMouseCaptured());
	const TimerGameTick::TickCounter sentinel = TimerGameTick::counter;
	ReportRendererFailure("Resources/World3D/ogre-metal-shader-cache-v1.bin: sha256 mismatch");
	CHECK_FALSE(IsActive());
	CHECK_FALSE(IsMouseCaptured());
	CHECK(_settings_game.game_creation.world_presentation == WorldPresentation::Classic);
	CHECK(_settings_newgame.game_creation.world_presentation == WorldPresentation::Classic);
	CHECK(TimerGameTick::counter == sentinel);
	CHECK(GetLastRendererFailure() == "Resources/World3D/ogre-metal-shader-cache-v1.bin: sha256 mismatch");
	SetRendererAvailable(true);
	CHECK(HandleKeypress(WKC_CTRL | WKC_F3));
	SetRendererAvailable(false);
	Invalidate();
}

} // namespace World3D
