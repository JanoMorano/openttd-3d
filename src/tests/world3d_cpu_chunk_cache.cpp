/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/cpu_chunk_cache.h"
#include "../world3d/scene/work_queue.h"
#include <chrono>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
Snapshot::ChunkDomains Domains(uint32_t value=0)
{
	Snapshot::TerrainRecord record; record.x=value;
	return {std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::vector{record}),std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(),std::make_shared<const std::vector<Snapshot::StructureRecord>>(),std::make_shared<const std::vector<Snapshot::VegetationRecord>>(),std::make_shared<const std::vector<Snapshot::DeviceRecord>>()};
}
Scene::MeshDescriptor Triangle(float x=0)
{
	Scene::MeshDescriptor m; m.positions={{x,0,0},{x,0,1},{x+1,0,0}}; m.normals.assign(3,{0,1,0}); m.uv0.resize(3); m.colours.assign(3,{1,1,1,1}); m.company_mask.resize(3); m.indices={0,1,2}; m.bounds={{x,0,0},{x+1,0,1}}; return m;
}
}
TEST_CASE("W09-004 ten thousand chunk traversal stays bounded and cached revisits do not rebuild")
{
	CpuChunkCache cache(4096,4096); const auto input=Domains(); const auto geometry=std::make_shared<const Scene::MeshDescriptor>(Triangle());
	uint64_t first_revision=0;
	for (uint32_t i=0;i<10000;++i) {
		const ChunkKey key{i%100,i/100}; const auto *chunk=cache.Observe(key,input); REQUIRE(chunk); if (i==0) first_revision=chunk->revisions.terrain; CHECK(cache.Size()<=256); REQUIRE(cache.BeginTerrainBuild(key)); REQUIRE(cache.CompleteTerrain(key,chunk->revisions.terrain,geometry));
	}
	CHECK(cache.Size()==256); CHECK(cache.BuildCount()==10000); CHECK(cache.Evictions()==9744); CHECK_FALSE(cache.Find({0,0}));
	const auto builds=cache.BuildCount(); const auto *recent=cache.Observe({98,99},input); REQUIRE(recent); CHECK_FALSE(recent->NeedsTerrainBuild()); CHECK(recent->terrain_mesh==geometry); CHECK_FALSE(cache.BeginTerrainBuild({98,99})); CHECK(cache.BuildCount()==builds);
	CHECK(geometry.use_count()==257); CHECK(input.terrain.use_count()==257);
	const auto *reloaded=cache.Observe({0,0},input); REQUIRE(reloaded); CHECK(reloaded->revisions.terrain>first_revision); REQUIRE(cache.BeginTerrainBuild({0,0})); CHECK_FALSE(cache.CompleteTerrain({0,0},first_revision,geometry)); REQUIRE(cache.CancelBuild({0,0}));
}
TEST_CASE("W09-004 least recently visible eviction respects all protections and backpressure")
{
	CpuChunkCache cache(4096,4096,64); const auto input=Domains();
	for (uint32_t x=0;x<64;++x) REQUIRE(cache.Observe({x,0},input));
	REQUIRE(cache.SetProtection({0,0},true,false)); REQUIRE(cache.SetProtection({1,0},false,true)); REQUIRE(cache.BeginTerrainBuild({2,0}));
	REQUIRE(cache.Observe({64,0},input)); CHECK_FALSE(cache.Find({3,0})); CHECK(cache.Find({0,0})); CHECK(cache.Find({1,0})); CHECK(cache.Find({2,0}));
	for (uint32_t x=0;x<=64;++x) if (cache.Find({x,0})) REQUIRE(cache.SetProtection({x,0},true,false));
	CHECK_FALSE(cache.Observe({65,0},input)); CHECK(cache.Size()==64);
	REQUIRE(cache.SetProtection({0,0},false,false)); REQUIRE(cache.SetProtection({4,0},false,false));
	// Chunk0 was more recently visible than4; protect neither,evict4 even though0 was used first.
	REQUIRE(cache.SetProtection({0,0},true,false)); REQUIRE(cache.SetProtection({0,0},false,false));
	REQUIRE(cache.Observe({65,0},input)); CHECK(cache.Find({0,0})); CHECK_FALSE(cache.Find({4,0}));
	CHECK_FALSE(cache.SetProtection({255,255},true,false)); CHECK_FALSE(cache.CancelBuild({255,255}));
	CHECK_THROWS_AS(cache.Observe({256,0},input),std::invalid_argument); CHECK_THROWS_AS(cache.Observe({0,0},{}),std::invalid_argument);
	CHECK_THROWS_AS(CpuChunkCache(0,64),std::invalid_argument); CHECK_THROWS_AS(CpuChunkCache(64,64,63),std::invalid_argument);
}
TEST_CASE("W09-004 domain revisions owned worker inputs and prepared result admission stay isolated")
{
	using namespace std::chrono_literals;
	CpuChunkCache cache(64,64,64); auto input=Domains(1); const auto *chunk=cache.Observe({0,0},input); REQUIRE(chunk); const auto first=chunk->revisions;
	REQUIRE(cache.Observe({0,0},input)); CHECK(cache.Find({0,0})->revisions==first);
	input.vegetation=std::make_shared<const std::vector<Snapshot::VegetationRecord>>(std::vector<Snapshot::VegetationRecord>(1)); REQUIRE(cache.Observe({0,0},input)); const auto vegetation=cache.Find({0,0})->revisions;
	CHECK(vegetation.terrain==first.terrain); CHECK(vegetation.vegetation!=first.vegetation); CHECK(vegetation.infrastructure==first.infrastructure); CHECK(vegetation.structures==first.structures); CHECK(vegetation.devices==first.devices);
	REQUIRE(cache.BeginTerrainBuild({0,0})); Scene::World3DWorkQueue<Scene::MeshDescriptor> queue(1); REQUIRE(queue.SetRevision(1)); const auto held=cache.Find({0,0})->input.terrain;
	REQUIRE(queue.Submit(1,[held](const Scene::WorkCancellation &) { return Triangle(float(held->at(0).x)); }));
	input.terrain=Domains(2).terrain; REQUIRE(cache.Observe({0,0},input)); CHECK(held->at(0).x==1); CHECK(cache.Find({0,0})->revisions.terrain!=first.terrain);
	std::optional<Scene::WorkResult<Scene::MeshDescriptor>> result; const auto deadline=std::chrono::steady_clock::now()+2s;
	while (!result && std::chrono::steady_clock::now()<deadline) { result=queue.TryPop(); if (!result) std::this_thread::sleep_for(1ms); }
	REQUIRE(result); REQUIRE(result->value); CHECK(result->value->positions[0].x==1); CHECK_FALSE(cache.CompleteTerrain({0,0},first.terrain,std::make_shared<const Scene::MeshDescriptor>(*result->value))); CHECK(cache.Find({0,0})->building);
	REQUIRE(cache.CancelBuild({0,0})); REQUIRE(cache.BeginTerrainBuild({0,0})); const auto current=cache.Find({0,0})->revisions.terrain;
	const auto geometry=std::make_shared<const Scene::MeshDescriptor>(Triangle(2)); REQUIRE(cache.CompleteTerrain({0,0},current,geometry)); CHECK_FALSE(cache.Find({0,0})->NeedsTerrainBuild());
	input.terrain=Domains(3).terrain; REQUIRE(cache.Observe({0,0},input)); CHECK(cache.Find({0,0})->NeedsTerrainBuild()); CHECK(cache.Find({0,0})->terrain_mesh==geometry); CHECK(cache.BuildCount()==1);
	queue.Shutdown();
}
TEST_CASE("W09-009 foundation geometry invalidates terrain while unrelated road bits retain prepared coverage")
{
	CpuChunkCache cache(64,64); auto input=Domains(); Snapshot::InfrastructureRecord f; f.has_foundation=true; f.surface_base_height=1; f.surface_slope=0; input.infrastructure=std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(std::vector{f}); const auto *record=cache.Observe({0,0},input); REQUIRE(record); const auto raw=record->revisions.terrain,first=record->terrain_input_revision; REQUIRE(cache.BeginTerrainBuild({0,0})); const auto geometry=std::make_shared<const Scene::MeshDescriptor>(Triangle()); REQUIRE(cache.CompleteTerrain({0,0},first,geometry));
	f.surface_base_height=2; input.infrastructure=std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(std::vector{f}); REQUIRE(cache.Observe({0,0},input)); CHECK(cache.Find({0,0})->NeedsTerrainBuild()); CHECK(cache.Find({0,0})->terrain_mesh==geometry); CHECK(cache.Find({0,0})->revisions.terrain==raw); const auto second=cache.Find({0,0})->terrain_input_revision; CHECK(second!=first); REQUIRE(cache.BeginTerrainBuild({0,0})); CHECK_FALSE(cache.CompleteTerrain({0,0},first,geometry)); REQUIRE(cache.CompleteTerrain({0,0},second,geometry));
	f.road_bits=15; input.infrastructure=std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(std::vector{f}); REQUIRE(cache.Observe({0,0},input)); CHECK_FALSE(cache.Find({0,0})->NeedsTerrainBuild()); CHECK(cache.Find({0,0})->terrain_input_revision==second); CHECK(cache.BuildCount()==2);
	f.has_foundation=false; input.infrastructure=std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(std::vector{f}); REQUIRE(cache.Observe({0,0},input)); CHECK(cache.Find({0,0})->NeedsTerrainBuild()); CHECK(cache.Find({0,0})->terrain_input_revision!=second);
}
TEST_CASE("W09-012 ground appearance changes retain cached topology while geometry and visibility edits rebuild")
{
	CpuChunkCache cache(64,64); auto input=Domains(); auto tile=input.terrain->at(0); tile.tile_class=Snapshot::TileClass::Clear; tile.ground=Snapshot::GroundClass::Grass; tile.density=3; input.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::vector{tile}); const auto *record=cache.Observe({0,0},input); REQUIRE(record); const auto original=record->terrain_input_revision,domain=record->revisions.terrain; REQUIRE(cache.BeginTerrainBuild({0,0})); const auto geometry=std::make_shared<const Scene::MeshDescriptor>(Triangle()); REQUIRE(cache.CompleteTerrain({0,0},original,geometry));
	for (int change=0;change<4;++change) { if (change==0) tile.snow=true; if (change==1) tile.density=1; if (change==2) { tile.ground=Snapshot::GroundClass::Fields; tile.field_type=9; } if (change==3) { tile.tile_class=Snapshot::TileClass::Trees; tile.tree_ground=Snapshot::TreeGroundClass::Rough; } input.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::vector{tile}); REQUIRE(cache.Observe({0,0},input)); CHECK_FALSE(cache.Find({0,0})->NeedsTerrainBuild()); CHECK(cache.Find({0,0})->terrain_input_revision==original); CHECK(cache.Find({0,0})->revisions.terrain!=domain); CHECK(cache.Find({0,0})->terrain_mesh==geometry); CHECK_FALSE(cache.BeginTerrainBuild({0,0})); }
	CHECK(cache.BuildCount()==1); tile.slope=1; input.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::vector{tile}); REQUIRE(cache.Observe({0,0},input)); CHECK(cache.Find({0,0})->NeedsTerrainBuild()); CHECK(cache.Find({0,0})->terrain_input_revision!=original);
	REQUIRE(cache.BeginTerrainBuild({0,0})); const auto sloped=cache.Find({0,0})->terrain_input_revision; REQUIRE(cache.CompleteTerrain({0,0},sloped,geometry)); tile.tile_class=Snapshot::TileClass::Void; input.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::vector{tile}); REQUIRE(cache.Observe({0,0},input)); CHECK(cache.Find({0,0})->NeedsTerrainBuild()); CHECK(cache.Find({0,0})->terrain_input_revision!=sloped);
}
