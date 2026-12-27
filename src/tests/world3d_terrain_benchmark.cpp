/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/landscape/terrain_build.h"
#include "../world3d/landscape/terrain_build_priority.h"
#include "../world3d/landscape/terrain_chunk_presentation.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/scene/upload_scheduler.h"
#include <filesystem>
#include <fstream>
#include <set>
#include <chrono>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
using nlohmann::json;
namespace {
using Clock=std::chrono::steady_clock;
uint64_t Elapsed(Clock::time_point start) { return std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now()-start).count(); }
json Distribution(std::vector<uint64_t> data)
{
	REQUIRE_FALSE(data.empty()); std::sort(data.begin(),data.end()); return {{"count",data.size()},{"median",data[(data.size()-1)/2]},{"p95",data[size_t(std::ceil(data.size()*.95))-1]},{"max",data.back()}};
}
Snapshot::WorldSnapshot BenchmarkRoot(uint32_t side)
{
	Snapshot::WorldSnapshot root; root.width=root.height=side; root.world_epoch=1; root.revision=1; auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>();
	constexpr std::array<uint8_t,19> slopes{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30};
	for (uint32_t cy=0;cy<side/16;++cy) for (uint32_t cx=0;cx<side/16;++cx) {
		const auto bounds=BuildChunkBounds({cx,cy},side,side); std::vector<Snapshot::TerrainRecord> tiles;
		for (int64_t y=std::max<int64_t>(0,bounds->apron.y0);y<std::min<int64_t>(side,bounds->apron.y1);++y) for (int64_t x=std::max<int64_t>(0,bounds->apron.x0);x<std::min<int64_t>(side,bounds->apron.x1);++x) { Snapshot::TerrainRecord tile; tile.x=x; tile.y=y; tile.key={RenderObjectCategory::Tile,uint32_t(y*side+x),1}; tile.base_height=4; tile.slope=slopes[(x+7*y)%19]; tile.tile_class=Snapshot::TileClass::Clear; tiles.push_back(tile); }
		chunks->emplace(ChunkKey{cx,cy},Snapshot::ChunkDomains{std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::move(tiles)),std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(),std::make_shared<const std::vector<Snapshot::StructureRecord>>(),std::make_shared<const std::vector<Snapshot::VegetationRecord>>(),std::make_shared<const std::vector<Snapshot::DeviceRecord>>()});
	}
	root.chunks=chunks; return root;
}
struct TimedBuild { TerrainBuildResult result; uint64_t nanoseconds=0; };
TimedBuild Build(const TerrainBuildTicket &ticket,const Scene::WorkCancellation &cancel) { const auto start=Clock::now(); auto result=RunTerrainBuild(ticket,cancel); return {std::move(result),Elapsed(start)}; }
uint64_t PreparedBytes(const TerrainBuildResult &result)
{
	const auto &cpu=*result.geometry; const auto &mesh=*result.descriptor; return cpu.vertices.size()*sizeof(TerrainVertex)+cpu.indices.size()*4+cpu.faces.size()*sizeof(TerrainFace)+mesh.positions.size()*56+mesh.indices.size()*4;
}
json Benchmark(uint32_t side)
{
	const auto root=BenchmarkRoot(side); std::atomic<uint64_t> epoch{1}; const Scene::WorkCancellation cancel{{},epoch,1}; std::vector<uint64_t> cold,dirty,vertices,prepared_bytes,upload_bytes;
	for (unsigned run=0;run<5;++run) {
		CpuChunkCache cache(side,side,64);
		for (uint32_t y=2;y<5;++y) for (uint32_t x=2;x<5;++x) { const auto ticket=StartTerrainBuild(cache,root,{x,y}); REQUIRE(ticket); auto done=Build(*ticket,cancel); REQUIRE(ApplyTerrainBuild(cache,1,done.result)); cold.push_back(done.nanoseconds); vertices.push_back(done.result.descriptor->positions.size()); prepared_bytes.push_back(PreparedBytes(done.result)); upload_bytes.push_back(done.result.descriptor->positions.size()*56+done.result.descriptor->indices.size()*4); }
		auto changed=root; auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*root.chunks); auto &domain=chunks->at({3,3}); auto terrain=std::make_shared<std::vector<Snapshot::TerrainRecord>>(*domain.terrain); const auto tile=std::find_if(terrain->begin(),terrain->end(),[](const auto &t) { return t.x==56 && t.y==56; }); REQUIRE(tile!=terrain->end()); ++tile->base_height; domain.terrain=terrain; changed.revision=2; changed.chunks=chunks; const auto count=cache.BuildCount(); const auto ticket=StartTerrainBuild(cache,changed,{3,3}); REQUIRE(ticket); auto done=Build(*ticket,cancel); REQUIRE(ApplyTerrainBuild(cache,1,done.result)); CHECK(cache.BuildCount()==count+1); dirty.push_back(done.nanoseconds);
	}
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({512,512,512,512})); Scene::ResourceRetirement retirement(*backend.Fence()); CpuChunkCache cache(side,side,64); TerrainBuildPriority priority(64); Scene::World3DWorkQueue<TimedBuild> workers(4); REQUIRE(workers.SetRevision(1)); Scene::UploadScheduler uploads; std::map<ChunkKey,std::unique_ptr<TerrainChunkPresentation>> live; std::map<ChunkKey,TerrainBuildTicket> pending; std::map<ChunkKey,uint64_t> retained_bytes; std::vector<uint64_t> main_cpu,worker_cpu,submit_cpu,periods; size_t max_backlog=0,max_resident=0,max_objects=0; uint64_t maximum_cpu_prepared=0,maximum_cache_prepared=0; Scene::MaterialDescriptor material;
	const auto pump=[&] {
		while (auto ready=workers.TryPop()) { REQUIRE_FALSE(ready->error); REQUIRE(ready->value); auto done=std::move(*ready->value); const auto &result=done.result; worker_cpu.push_back(done.nanoseconds); const auto found=pending.find(result.key); if (found==pending.end() || found->second.build_id!=result.build_id) continue; pending.erase(found); if (!ApplyTerrainBuild(cache,1,result) || !live.contains(result.key)) continue; const auto key=result.key; const auto revision=result.revision; const auto mesh=result.descriptor; const uint64_t bytes=mesh?mesh->positions.size()*56+mesh->indices.size()*4:0;
			REQUIRE(uploads.Enqueue({bytes,false,[&,key,revision,mesh] { if (!live.contains(key)) return Backend::Status::Ok(); const auto start=Clock::now(); const auto status=live.at(key)->Commit(root,revision,mesh,material); submit_cpu.push_back(Elapsed(start)); return status; }})); }
		const auto uploaded=uploads.Pump(); REQUIRE(uploaded); REQUIRE(retirement.Collect());
	};
	const auto started=Clock::now(); auto previous=started;
	for (uint32_t frame=0;frame<600;++frame) {
		const auto begin=Clock::now(); if (frame) periods.push_back(Elapsed(previous)); previous=begin; const uint32_t step=frame*8/60,width=side/16-2,row=step/width,offset=step%width,cx=1+(row%2?width-1-offset:offset),cy=1+row; std::set<ChunkKey> wanted; for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) wanted.insert({uint32_t(int(cx)+dx),uint32_t(int(cy)+dy)});
		for (auto it=live.begin();it!=live.end();) { if (wanted.contains(it->first)) { ++it; continue; } REQUIRE(it->second->SetPresence(false,false,false)); const auto job=pending.find(it->first); if (job!=pending.end()) { REQUIRE(CancelTerrainBuild(cache,job->second)); pending.erase(job); } priority.Remove(it->first); REQUIRE(it->second->Evict()); it=live.erase(it); }
		for (auto key:wanted) { REQUIRE(cache.Observe(key,root.chunks->at(key))); if (!live.contains(key)) live.emplace(key,std::make_unique<TerrainChunkPresentation>(cache,key,backend,retirement,1,RenderObjectKey{RenderObjectCategory::Tile,key.y*16*side+key.x*16,1})); REQUIRE(live.at(key)->SetPresence(key.x==cx && key.y==cy,true,false)); REQUIRE(live.at(key)->EnsureCoverage(root,material)); const auto *record=cache.Find(key); if (record->NeedsTerrainBuild() && !record->building) REQUIRE(priority.Upsert({key,record->terrain_input_revision,key.x==cx && key.y==cy?TerrainJobBand::UnderCamera:TerrainJobBand::Margin,double((int(key.x)-int(cx))*(int(key.x)-int(cx))+(int(key.y)-int(cy))*(int(key.y)-int(cy))),bool(record->terrain_mesh)})); }
		pump(); auto stats=workers.Statistics(); size_t slots=4-std::min<size_t>(4,stats.active+stats.pending+stats.ready);
		while (slots--) { const auto next=priority.Take(); if (!next) break; const auto ticket=StartTerrainBuild(cache,root,next->key); REQUIRE(ticket); pending.insert_or_assign(next->key,*ticket); REQUIRE(workers.Submit(1,[ticket=*ticket](const auto &cancel) { return Build(ticket,cancel); })); }
		stats=workers.Statistics(); max_backlog=std::max(max_backlog,priority.Size()+stats.pending+stats.active+stats.ready+uploads.Backlog()); max_resident=std::max(max_resident,cache.Size()); max_objects=std::max(max_objects,backend.Objects()->LiveCount()); uint64_t bytes=0; for (auto key:wanted) { const auto *record=cache.Find(key); if (record->terrain_cpu && record->terrain_mesh) { TerrainBuildResult prepared; prepared.geometry=record->terrain_cpu; prepared.descriptor=record->terrain_mesh; const auto size=PreparedBytes(prepared); bytes+=size; retained_bytes[key]=size; } REQUIRE(live.at(key)->View().gpu); } maximum_cpu_prepared=std::max(maximum_cpu_prepared,bytes); uint64_t cached=0; for (auto it=retained_bytes.begin();it!=retained_bytes.end();) { if (!cache.Find(it->first)) it=retained_bytes.erase(it); else { cached+=it->second; ++it; } } maximum_cache_prepared=std::max(maximum_cache_prepared,cached); REQUIRE(backend.BeginFrame()); REQUIRE(backend.EndFrame()); main_cpu.push_back(Elapsed(begin)); std::this_thread::sleep_until(started+std::chrono::nanoseconds(uint64_t(frame+1)*1000000000/60));
	}
	const uint64_t elapsed=Elapsed(started); const auto deadline=Clock::now()+std::chrono::seconds(2); while (!pending.empty() && Clock::now()<deadline) { pump(); std::this_thread::sleep_for(std::chrono::milliseconds(1)); } pump(); workers.Shutdown(); CHECK(pending.empty()); CHECK(uploads.Backlog()==0); CHECK(priority.Size()==0); CHECK(max_backlog<=64); CHECK(max_resident<=64); CHECK(max_objects<=9);
	for (auto &[key,presentation]:live) REQUIRE(presentation->Clear()); live.clear(); REQUIRE(retirement.DrainIdle()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); REQUIRE(backend.Shutdown());
	std::sort(periods.begin(),periods.end()); const size_t low_count=size_t(std::ceil(periods.size()*.01)); double slow=0; for (size_t i=0;i<low_count;++i) slow+=periods[periods.size()-1-i];
	return {{"map_side",side},{"cold_build_ns",Distribution(cold)},{"dirty_one_tile_build_ns",Distribution(dirty)},{"chunk_vertices",Distribution(vertices)},{"prepared_cpu_bytes",Distribution(prepared_bytes)},{"packed_backend_upload_bytes_upper_bound",Distribution(upload_bytes)},{"stream_main_cpu_ns",Distribution(main_cpu)},{"stream_worker_cpu_ns",Distribution(worker_cpu)},{"null_submit_cpu_ns",Distribution(submit_cpu)},{"frame_period_ns",Distribution(periods)},{"null_one_percent_low_fps",1e9/(slow/low_count)},{"stream_elapsed_ns",elapsed},{"stream_frames",600},{"camera_chunks_per_second",8},{"worker_count",4},{"resident_limit",64},{"resident_max",max_resident},{"gpu_chunks_max",max_objects},{"queue_max",max_backlog},{"queue_end",0},{"active_visible_prepared_bytes_max",maximum_cpu_prepared},{"cache_prepared_bytes_max",maximum_cache_prepared},{"builds",cache.BuildCount()},{"evictions",cache.Evictions()}};
}
}
TEST_CASE("W09-020 measure cold dirty and real ten second bounded streaming terrain workloads","[.world3d-native]")
{
	const char *destination=std::getenv("WORLD3D_TERRAIN_BENCHMARK_OUTPUT"); REQUIRE(destination); const std::filesystem::path path(destination); REQUIRE(path.is_absolute()); REQUIRE(std::filesystem::is_directory(path));
	json output{{"schema",1},{"units","nanoseconds and bytes"},{"source","neutral repeating19slopes,not native VS1map"},{"backend","Null for CPU streaming; physical Metal submit timings separate"},{"maps",json::array()}};
	for (uint32_t side:{512,1024}) output["maps"].push_back(Benchmark(side)); std::ofstream file(path/"cpu-benchmark.json"); REQUIRE(file); file<<output.dump(2)<<'\n'; file.close(); REQUIRE(file);
}
