/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/terrain_build.h"
#include "../world3d/backend/null_backend.h"
#include <future>
#include <chrono>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
Snapshot::WorldSnapshot BuildSnapshot(uint8_t height,uint64_t revision=1)
{
	Snapshot::WorldSnapshot root; root.width=root.height=1; root.revision=revision; root.world_epoch=1; Snapshot::TerrainRecord tile; tile.key={RenderObjectCategory::Tile,0,1}; tile.base_height=height; tile.tile_class=Snapshot::TileClass::Clear; tile.ground=Snapshot::GroundClass::Grass; tile.density=3;
	Snapshot::ChunkDomains input{std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::vector{tile}),std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(),std::make_shared<const std::vector<Snapshot::StructureRecord>>(),std::make_shared<const std::vector<Snapshot::VegetationRecord>>(),std::make_shared<const std::vector<Snapshot::DeviceRecord>>()}; root.chunks=std::make_shared<const Snapshot::ChunkDomainsMap>(Snapshot::ChunkDomainsMap{{{0,0},input}}); return root;
}
}
TEST_CASE("W09-014 actual CPU queue cancels one hundred rapid edits and admits only newest geometry to GPU upload")
{
	using namespace std::chrono_literals;
	CpuChunkCache cache(1,1); std::atomic_bool release{false}; std::promise<void> entered; auto entered_future=entered.get_future(); Scene::World3DWorkQueue<TerrainBuildResult> queue(1); REQUIRE(queue.SetRevision(1));
	REQUIRE(queue.Submit(1,[&](const Scene::WorkCancellation &cancel) { entered.set_value(); while (!release.load() && !cancel.Cancelled()) std::this_thread::yield(); return TerrainBuildResult{}; })); REQUIRE(entered_future.wait_for(1s)==std::future_status::ready);
	std::optional<TerrainBuildTicket> previous;
	for (uint64_t edit=1;edit<=100;++edit) { if (previous) REQUIRE(CancelTerrainBuild(cache,*previous)); auto root=BuildSnapshot(uint8_t(edit),edit); const auto ticket=StartTerrainBuild(cache,root,{0,0}); REQUIRE(ticket); REQUIRE(queue.Submit(1,[ticket=*ticket](const Scene::WorkCancellation &cancel) { return RunTerrainBuild(ticket,cancel); })); previous=ticket; const auto stats=queue.Statistics(); CHECK(stats.pending+stats.active+stats.ready<=256); }
	CHECK(cache.Size()==1); CHECK(cache.BuildCount()==0); release.store(true);
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); std::vector<Backend::MeshHandle> uploads; size_t received=0,applied=0; const auto deadline=std::chrono::steady_clock::now()+5s;
	while (received<101 && std::chrono::steady_clock::now()<deadline) { const auto result=queue.TryPop(); if (!result) { std::this_thread::sleep_for(1ms); continue; } ++received; CHECK_FALSE(result->error); REQUIRE(result->value); if (!ApplyTerrainBuild(cache,1,*result->value)) continue; ++applied; REQUIRE(result->value->descriptor); const auto uploaded=backend.Meshes()->Create(*result->value->descriptor,false); REQUIRE(uploaded); uploads.push_back(uploaded.Value()); const auto info=backend.Meshes()->Info(uploaded.Value()); REQUIRE(info); CHECK(info.Value().bounds.max.y==25); }
	CHECK(received==101); CHECK(applied==1); CHECK(cache.BuildCount()==1); CHECK(uploads.size()==1); CHECK(backend.Meshes()->LiveCount()==1); REQUIRE(cache.Find({0,0})->terrain_mesh); CHECK(cache.Find({0,0})->terrain_mesh->bounds.max.y==25); CHECK_FALSE(cache.Find({0,0})->NeedsTerrainBuild());
	REQUIRE(cache.Find({0,0})->terrain_cpu); const auto retained=TerrainDescriptor(*cache.Find({0,0})->terrain_cpu); REQUIRE(retained); CHECK(retained->indices==cache.Find({0,0})->terrain_mesh->indices); CHECK(retained->bounds.max.y==25); CHECK(retained->positions.size()==cache.Find({0,0})->terrain_mesh->positions.size());
	for (auto handle:uploads) REQUIRE(backend.Meshes()->Destroy(handle)); REQUIRE(backend.Shutdown()); queue.Shutdown();
}
TEST_CASE("W09-014 completed cancelled attempt cannot overwrite or cancel a same input replacement and world guards precede cache mutation")
{
	CpuChunkCache cache(1,1); const auto root=BuildSnapshot(8); std::atomic<uint64_t> epoch{1}; const Scene::WorkCancellation cancel{{},epoch,1}; const auto first=StartTerrainBuild(cache,root,{0,0}); REQUIRE(first); const auto old=RunTerrainBuild(*first,cancel); CHECK(old.state==TerrainBuildState::Ready); REQUIRE(CancelTerrainBuild(cache,*first)); const auto second=StartTerrainBuild(cache,root,{0,0}); REQUIRE(second); CHECK(second->revision==first->revision); CHECK(second->build_id!=first->build_id); CHECK_FALSE(ApplyTerrainBuild(cache,1,old)); CHECK_FALSE(CancelTerrainBuild(cache,*first)); CHECK(cache.Find({0,0})->building);
	const auto current=RunTerrainBuild(*second,cancel); CHECK_FALSE(ApplyTerrainBuild(cache,2,current)); CHECK(cache.Find({0,0})->building); REQUIRE(ApplyTerrainBuild(cache,1,current)); CHECK(cache.BuildCount()==1); CHECK(cache.Find({0,0})->terrain_mesh->bounds.max.y==2);
}
TEST_CASE("W09-014 invalid cancelled and empty builds preserve ownership and do not publish fabricated terrain")
{
	CpuChunkCache cache(1,1); auto root=BuildSnapshot(4); std::atomic<uint64_t> epoch{1}; const Scene::WorkCancellation cancel{{},epoch,1}; const auto first=StartTerrainBuild(cache,root,{0,0}); REQUIRE(first); const auto ready=RunTerrainBuild(*first,cancel); REQUIRE(ApplyTerrainBuild(cache,1,ready)); const auto held=cache.Find({0,0})->terrain_mesh;
	auto domains=root.chunks->at({0,0}); auto tiles=*domains.terrain; tiles[0].slope=31; domains.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(tiles); root.chunks=std::make_shared<const Snapshot::ChunkDomainsMap>(Snapshot::ChunkDomainsMap{{{0,0},domains}}); ++root.revision; const auto invalid=StartTerrainBuild(cache,root,{0,0}); REQUIRE(invalid); const auto rejected=RunTerrainBuild(*invalid,cancel); CHECK(rejected.state==TerrainBuildState::InvalidInput); CHECK_FALSE(ApplyTerrainBuild(cache,1,rejected)); CHECK(cache.Find({0,0})->terrain_mesh==held); CHECK_FALSE(cache.Find({0,0})->building);
	root=BuildSnapshot(12,3); const auto cancelled=StartTerrainBuild(cache,root,{0,0}); REQUIRE(cancelled); REQUIRE(CancelTerrainBuild(cache,*cancelled)); CHECK(RunTerrainBuild(*cancelled,cancel).state==TerrainBuildState::Cancelled); CHECK(cache.Find({0,0})->terrain_mesh==held);
	domains=root.chunks->at({0,0}); tiles=*domains.terrain; tiles[0].tile_class=Snapshot::TileClass::Water; domains.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(tiles); root.chunks=std::make_shared<const Snapshot::ChunkDomainsMap>(Snapshot::ChunkDomainsMap{{{0,0},domains}}); const auto empty=StartTerrainBuild(cache,root,{0,0}); REQUIRE(empty); const auto absence=RunTerrainBuild(*empty,cancel); CHECK(absence.state==TerrainBuildState::Ready); CHECK_FALSE(absence.descriptor); REQUIRE(ApplyTerrainBuild(cache,1,absence)); CHECK_FALSE(cache.Find({0,0})->terrain_mesh); CHECK_FALSE(cache.Find({0,0})->NeedsTerrainBuild()); CHECK(cache.BuildCount()==2);
}
