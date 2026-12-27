/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_snapshot_hash.cpp Field-based deterministic hashes,not object bytes. */
#include "../world3d/snapshot/content_hash.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include <iostream>

using namespace World3D::Snapshot;

namespace {
template <typename Record> size_t CheckFields()
{
	Record record; const auto baseline = HashRecords(std::vector<Record>{record}); size_t fields = 0;
	const auto flip = [&](auto &field) {
		using T = std::remove_reference_t<decltype(field)>;
		const auto old = field;
		if constexpr (std::is_same_v<T, bool>) field = !field;
		else field = static_cast<T>(static_cast<uint64_t>(field) ^ 1);
		CHECK(HashRecords(std::vector<Record>{record}) != baseline); field = old; ++fields;
	};
	std::apply([&](auto &...field) { ([&] {
		if constexpr (std::is_same_v<std::remove_reference_t<decltype(field)>, World3D::RenderObjectKey>) {
			flip(field.category); flip(field.authoritative_id); flip(field.generation);
		} else flip(field);
	}(), ...); }, ContentFields(record));
	CHECK(HashRecords(std::vector<Record>{record}) == baseline); return fields;
}
class HashSource final : public WorldSource {
public:
	uint32_t Width() const override { return 16; } uint32_t Height() const override { return 16; }
	uint64_t Revision() const override { return 3; }
	ChunkSnapshot ReadChunk(ChunkAddress) const override { ChunkSnapshot c; c.terrain.push_back({{World3D::RenderObjectCategory::Tile, 0, 1}, 2, 3}); return c; }
	EntitySnapshot ReadEntities() const override { return {}; }
};
}

TEST_CASE("W07-014 every record scalar contributes without addresses or padding")
{
	const size_t count = CheckFields<TerrainRecord>() + CheckFields<InfrastructureRecord>() + CheckFields<StructureRecord>() +
		CheckFields<VegetationRecord>() + CheckFields<DeviceRecord>() + CheckFields<VehicleRecord>() + CheckFields<EffectRecord>();
	CHECK(count == 133);
	TerrainRecord literal{{World3D::RenderObjectCategory::Tile, 0, 1}, 2, 3};
	CHECK(HashRecords(std::vector<TerrainRecord>{literal}) == 0xc60007e5f82b57e5ULL);
}

TEST_CASE("W07-014 equal roots in distinct allocations and publication times hash equally")
{
	SnapshotBuilder a, b; HashSource source;
	const auto first = a.BuildAfterTick(source, {}, {}, {}, 1), second = b.BuildAfterTick(source, {}, {}, {}, 1);
	REQUIRE(first); REQUIRE(second); CHECK(first->chunks != second->chunks);
	CHECK(HashContent(*first) == HashContent(*second));
	WorldSnapshot metadata = *second; metadata.revision = 200; metadata.source_revision = 900;
	metadata.timing.published_ns = UINT64_MAX; metadata.dirty_events.push_back({DirtyCategory::Terrain, TileDirtyRectangle{2, 3, 1, 1}});
	CHECK(HashContent(metadata) == HashContent(*first));
	metadata.width = 32; CHECK(HashContent(metadata) != HashContent(*first));
	std::cout << "W07-014 fixture hash:" << std::hex << HashContent(*first) << std::dec << '\n';
}

TEST_CASE("W07-014 Debug tick sampler runs exactly once at multiples of256")
{
	SnapshotBuilder builder; HashSource source; const auto root = builder.BuildAfterTick(source, {}, {}, {}, 1);
	REQUIRE(root); DebugHashSampler sampler;
	const auto initial = sampler.Observe(0, *root); REQUIRE(initial); CHECK(initial->tick == 0); CHECK(initial->hash == HashContent(*root));
	CHECK_FALSE(sampler.Observe(0, *root)); CHECK_FALSE(sampler.Observe(1, *root)); CHECK_FALSE(sampler.Observe(255, *root));
	const auto sample = sampler.Observe(256, *root); REQUIRE(sample); CHECK(sample->tick == 256);
	CHECK(sample->hash == initial->hash); CHECK_FALSE(sampler.Observe(256, *root));
}
