/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it under the GNU General
 * Public License, version 2. See https://www.gnu.org/licenses/old-licenses/gpl-2.0.
 */

/** @file world3d_world_source.cpp Synthetic owned source without simulation globals. */

#include "../world3d/snapshot/world_source.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"

#include <map>
#include <type_traits>

using namespace World3D;
using namespace World3D::Snapshot;

static_assert(std::is_same_v<decltype(std::declval<const WorldSource &>().ReadChunk({})), ChunkSnapshot>);
static_assert(std::is_same_v<decltype(std::declval<const WorldSource &>().ReadEntities()), EntitySnapshot>);

namespace {

class SyntheticWorldSource final : public WorldSource {
public:
	uint32_t Width() const override { return 64; }
	uint32_t Height() const override { return 32; }
	uint64_t Revision() const override { return this->revision; }
	ChunkSnapshot ReadChunk(ChunkAddress address) const override
	{
		const auto found = this->chunks.find(address);
		return found == this->chunks.end() ? ChunkSnapshot{} : found->second;
	}
	EntitySnapshot ReadEntities() const override { return this->entities; }

	std::map<ChunkAddress, ChunkSnapshot> chunks;
	EntitySnapshot entities;
	uint64_t revision = 9;
};

SyntheticWorldSource MakeSource()
{
	SyntheticWorldSource source;
	auto &chunk = source.chunks[{1, 0}];
	TerrainRecord terrain;
	terrain.key = {RenderObjectCategory::Tile, 16, 1};
	terrain.x = 16; terrain.y = 0; terrain.base_height = 255;
	terrain.tile_class = TileClass::Clear;
	chunk.terrain.push_back(terrain);
	InfrastructureRecord infrastructure;
	infrastructure.key = terrain.key;
	infrastructure.x = 16; infrastructure.has_bridge = true; infrastructure.bridge_height = 256;
	chunk.infrastructure.push_back(infrastructure);
	StructureRecord structure;
	structure.key = {RenderObjectCategory::House, 16, 1};
	structure.x = 16; structure.kind = StructureClass::House; structure.type_id = 42;
	chunk.structures.push_back(structure);
	VegetationRecord vegetation;
	vegetation.key = {RenderObjectCategory::Tile, 17, 1};
	vegetation.x = 17; vegetation.tree_count = 4;
	chunk.vegetation.push_back(vegetation);
	DeviceRecord device;
	device.key = {RenderObjectCategory::Tile, 18, 1};
	device.x = 18; device.signal_bits = 12;
	chunk.devices.push_back(device);
	VehicleRecord vehicle;
	vehicle.key = {RenderObjectCategory::Vehicle, 0, 2};
	vehicle.kind = VehicleClass::Train; vehicle.position = {16777217, -16, 2040};
	source.entities.vehicles.push_back(vehicle);
	EffectRecord effect;
	effect.key = {RenderObjectCategory::Effect, 1, 3};
	effect.kind = EffectClass::Bubble; effect.animation_state = 65535;
	source.entities.effects.push_back(effect);
	return source;
}

void CheckPayload(const ChunkSnapshot &chunk, const EntitySnapshot &entities)
{
	REQUIRE(chunk.terrain.size() == 1);
	CHECK(chunk.terrain.front().key == RenderObjectKey{RenderObjectCategory::Tile, 16, 1});
	CHECK(chunk.terrain.front().x == 16); CHECK(chunk.terrain.front().base_height == 255);
	CHECK(chunk.terrain.front().tile_class == TileClass::Clear);
	REQUIRE(chunk.infrastructure.size() == 1);
	CHECK(chunk.infrastructure.front().bridge_height == 256); CHECK(chunk.infrastructure.front().has_bridge);
	REQUIRE(chunk.structures.size() == 1);
	CHECK(chunk.structures.front().key == RenderObjectKey{RenderObjectCategory::House, 16, 1});
	CHECK(chunk.structures.front().type_id == 42); CHECK(chunk.structures.front().kind == StructureClass::House);
	REQUIRE(chunk.vegetation.size() == 1); CHECK(chunk.vegetation.front().tree_count == 4);
	REQUIRE(chunk.devices.size() == 1); CHECK(chunk.devices.front().signal_bits == 12);
	REQUIRE(entities.vehicles.size() == 1);
	CHECK(entities.vehicles.front().key == RenderObjectKey{RenderObjectCategory::Vehicle, 0, 2});
	CHECK(entities.vehicles.front().position.x == 16777217); CHECK(entities.vehicles.front().position.y == -16);
	CHECK(entities.vehicles.front().position.z == 2040); CHECK(entities.vehicles.front().kind == VehicleClass::Train);
	REQUIRE(entities.effects.size() == 1);
	CHECK(entities.effects.front().key == RenderObjectKey{RenderObjectCategory::Effect, 1, 3});
	CHECK(entities.effects.front().kind == EffectClass::Bubble); CHECK(entities.effects.front().animation_state == 65535);
}

} // namespace

TEST_CASE("W07-004 const world source exposes dimensions revision and all seven owned domains")
{
	const auto source = MakeSource();
	const WorldSource &world = source;
	CHECK(world.Width() == 64); CHECK(world.Height() == 32); CHECK(world.Revision() == 9);
	CheckPayload(world.ReadChunk({1, 0}), world.ReadEntities());
}

TEST_CASE("W07-004 copied domain containers remain valid after source mutation")
{
	auto source = MakeSource();
	const WorldSource &world = source;
	const auto chunk = world.ReadChunk({1, 0});
	const auto entities = world.ReadEntities();
	source.chunks.clear(); source.entities = {}; ++source.revision;
	CHECK(world.Revision() == 10);
	CHECK(world.ReadChunk({1, 0}).terrain.empty()); CHECK(world.ReadEntities().vehicles.empty());
	CheckPayload(chunk, entities);
}

TEST_CASE("W07-004 synthetic source distinguishes chunk addresses and consumer copies")
{
	auto source = MakeSource();
	source.chunks[{0, 1}].terrain.push_back({});
	source.chunks[{0, 1}].terrain.front().base_height = 7;
	const WorldSource &world = source;
	const auto other_chunk = world.ReadChunk({0, 1});
	const auto original_chunk = world.ReadChunk({1, 0});
	REQUIRE(other_chunk.terrain.size() == 1); REQUIRE(original_chunk.terrain.size() == 1);
	CHECK(other_chunk.terrain.front().base_height == 7);
	CHECK(original_chunk.terrain.front().base_height == 255);
	auto chunk = world.ReadChunk({1, 0});
	auto entities = world.ReadEntities();
	chunk.terrain.front().base_height = 0; entities.vehicles.clear();
	CheckPayload(world.ReadChunk({1, 0}), world.ReadEntities());
}
