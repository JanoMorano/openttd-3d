/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_snapshot_metrics.cpp Exact independent payload and queue accounting. */
#include "../world3d/snapshot/snapshot_metrics.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"

using namespace World3D::Snapshot;

namespace {
class MetricsSource final : public WorldSource {
public:
	uint32_t Width() const override { return 32; } uint32_t Height() const override { return 16; }
	uint64_t Revision() const override { return 1; }
	ChunkSnapshot ReadChunk(ChunkAddress a) const override {
		ChunkSnapshot c; const World3D::RenderObjectKey key{World3D::RenderObjectCategory::Tile, a.x * 16, 1};
		c.terrain.reserve(8); c.terrain.push_back({key, a.x * 16, 0});
		c.terrain.push_back({{World3D::RenderObjectCategory::Tile, a.x * 16 + 1, 1}, a.x * 16 + 1, 0});
		c.structures.push_back({{World3D::RenderObjectCategory::House, a.x * 16, 1}, a.x * 16, 0, StructureClass::House, 2});
		c.infrastructure.push_back({key, a.x * 16, 0}); c.vegetation.push_back({key, a.x * 16, 0}); c.devices.push_back({key, a.x * 16, 0}); return c;
	}
	EntitySnapshot ReadEntities() const override {
		EntitySnapshot e; VehicleRecord v; v.key = {World3D::RenderObjectCategory::Vehicle, 0, 1}; e.vehicles.push_back(v);
		for (uint32_t id : {1, 2}) { EffectRecord f; f.key = {World3D::RenderObjectCategory::Effect, id, 1}; e.effects.push_back(f); }
		return e;
	}
};
}

TEST_CASE("W07-016 counts and record storage match literal seven-domain totals")
{
	SnapshotBuilder builder; MetricsSource source;
	const WorldDirtyEvent dirty[] = {{DirtyCategory::Terrain, TileDirtyRectangle{0, 0, 1, 1}}, {DirtyCategory::Device, TileDirtyRectangle{16, 0, 1, 1}}};
	const EntityDirtyEvent entities[] = {{EntityEventKind::Created, {World3D::RenderObjectCategory::Vehicle, 0, 1}, {}, SourceBounds{}}};
	const auto root = builder.BuildAfterTick(source, dirty, entities, {}, 1); REQUIRE(root);
	CHECK(root->build_ns > 0);
	const auto measured = MeasureSnapshot(*root, {}, root->timing.published_ns + 500);
	const std::array<uint64_t, 7> counts{4, 2, 2, 2, 2, 1, 2};
	const std::array<uint64_t, 7> sizes{sizeof(TerrainRecord), sizeof(InfrastructureRecord), sizeof(StructureRecord), sizeof(VegetationRecord), sizeof(DeviceRecord), sizeof(VehicleRecord), sizeof(EffectRecord)};
	const auto &a = root->chunks->at({0, 0}), &b = root->chunks->at({1, 0});
	const std::array<uint64_t, 7> capacity{a.terrain->capacity() + b.terrain->capacity(), a.infrastructure->capacity() + b.infrastructure->capacity(),
		a.structures->capacity() + b.structures->capacity(), a.vegetation->capacity() + b.vegetation->capacity(),
		a.devices->capacity() + b.devices->capacity(), root->vehicles->capacity(), root->effects->capacity()};
	uint64_t bytes = 0, allocated = 0;
	for (size_t i = 0; i < counts.size(); ++i) {
		CHECK(measured.domains[i].records == counts[i]); CHECK(measured.domains[i].record_bytes == counts[i] * sizes[i]);
		CHECK(measured.domains[i].capacity_bytes == capacity[i] * sizes[i]); bytes += counts[i] * sizes[i]; allocated += capacity[i] * sizes[i];
	}
	CHECK(measured.record_bytes == bytes); CHECK(measured.capacity_bytes == allocated);
	CHECK(measured.capacity_bytes > measured.record_bytes); CHECK(measured.age_ns == 500);
	CHECK(measured.build_ns == root->build_ns); CHECK(measured.world_dirty_events == 2); CHECK(measured.entity_events == 1);
	CHECK(MeasureSnapshot(*root, {}, root->timing.published_ns - 1).age_ns == 0);
}

TEST_CASE("W07-016 mailbox statistics are one consistent depth publication and drop sample")
{
	SnapshotBuilder builder; MetricsSource source; SnapshotExchange exchange;
	const auto first = builder.BuildAfterTick(source, {}, {}, {}, 1); REQUIRE(first); REQUIRE(exchange.Publish(first));
	const auto second = builder.BuildAfterTick(source, {}, {}, {}, 1, {2, true, 100}); REQUIRE(second); REQUIRE(exchange.Publish(second));
	const auto third = builder.BuildAfterTick(source, {}, {}, {}, 1, {3, false, 100}); REQUIRE(third); REQUIRE(exchange.Publish(third));
	const auto measured = MeasureSnapshot(*third, exchange.Statistics(), third->timing.published_ns);
	CHECK(measured.mailbox_depth == 1); CHECK(measured.published == 3); CHECK(measured.superseded == 2);
	CHECK(measured.age_ns == 0); CHECK(measured.world_dirty_events == 0); CHECK(measured.entity_events == 0);
	exchange.Close(); const auto closed = exchange.Statistics(); CHECK(closed.depth == 0); CHECK(closed.published == 3);
}
