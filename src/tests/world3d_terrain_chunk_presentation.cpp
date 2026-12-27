/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/terrain_chunk_presentation.h"
#include "../world3d/landscape/terrain_build.h"
#include "../world3d/landscape/terrain_build_priority.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/backend/ogre_backend.h"
#include "../world3d/frontend/grass_terrain_parts.h"
#include <set>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
Snapshot::WorldSnapshot PresentationRoot(uint32_t chunks=128,uint8_t height=4,bool water=false)
{
	Snapshot::WorldSnapshot root; root.width=chunks*16; root.height=1; root.world_epoch=1; root.revision=1; Snapshot::ChunkDomainsMap data;
	for (uint32_t c=0;c<chunks;++c) {
		std::vector<Snapshot::TerrainRecord> tiles; std::vector<Snapshot::InfrastructureRecord> infrastructure;
		for (uint32_t x=c?c*16-1:0;x<std::min(root.width,c*16+17);++x) { Snapshot::TerrainRecord t; t.x=x; t.base_height=height; t.key={RenderObjectCategory::Tile,x,1}; t.tile_class=water?Snapshot::TileClass::Water:Snapshot::TileClass::Clear; t.ground=Snapshot::GroundClass::Grass; t.density=3; tiles.push_back(t); Snapshot::InfrastructureRecord f; f.key=t.key; f.x=x; infrastructure.push_back(f); }
		data.emplace(ChunkKey{c,0},Snapshot::ChunkDomains{std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::move(tiles)),std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(std::move(infrastructure)),std::make_shared<const std::vector<Snapshot::StructureRecord>>(),std::make_shared<const std::vector<Snapshot::VegetationRecord>>(),std::make_shared<const std::vector<Snapshot::DeviceRecord>>()});
	}
	root.chunks=std::make_shared<const Snapshot::ChunkDomainsMap>(std::move(data)); return root;
}
bool Covers(const Scene::MeshDescriptor &mesh,double x,double z)
{
	for (size_t i=0;i<mesh.indices.size();i+=3) { const auto a=mesh.positions[mesh.indices[i]],b=mesh.positions[mesh.indices[i+1]],c=mesh.positions[mesh.indices[i+2]]; const double area=(b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z); if (area<=0) continue; const double u=((z-a.z)*(c.x-a.x)-(x-a.x)*(c.z-a.z))/area,v=((b.z-a.z)*(x-a.x)-(b.x-a.x)*(z-a.z))/area; if (u>=-1e-8 && v>=-1e-8 && u+v<=1+1e-8) return true; } return false;
}
TerrainBuildResult PresentationBuild(CpuChunkCache &cache,const Snapshot::WorldSnapshot &root)
{
	std::atomic<uint64_t> epoch{1}; const Scene::WorkCancellation cancel{{},epoch,1}; const auto ticket=StartTerrainBuild(cache,root,{0,0}); REQUIRE(ticket);
	const auto ready=RunTerrainBuild(*ticket,cancel); REQUIRE(ready.state==TerrainBuildState::Ready); REQUIRE(ApplyTerrainBuild(cache,1,ready)); return ready;
}
std::pair<std::shared_ptr<const Scene::MeshDescriptor>,std::shared_ptr<const Scene::MeshDescriptor>> PresentationParts(const Snapshot::WorldSnapshot &root,const TerrainBuildResult &ready)
{
	const auto input=AssembleLandscapeChunk(std::make_shared<const Snapshot::WorldSnapshot>(root),{0,0}); REQUIRE(input); REQUIRE(ready.geometry);
	std::vector<RenderObjectKey> admitted; for (const auto &tile:input->Terrain()) admitted.push_back(tile.key);
	const auto split=Frontend::BuildGrassTerrainParts(*input,*ready.geometry,admitted,{.125f,.25f,.375f,.75f}); REQUIRE(split);
	const auto plain=TerrainDescriptor(split->plain),grass=TerrainDescriptor(split->indexed); REQUIRE(plain); REQUIRE(grass);
	return {std::make_shared<const Scene::MeshDescriptor>(*plain),std::make_shared<const Scene::MeshDescriptor>(*grass)};
}
class PresentationFailureSession final : public Backend::IEngineSession,public Backend::IMeshStorage,public Backend::IMaterialStorage,public Backend::IObjectStorage,public Backend::IFrameFence {
public:
	unsigned mesh_calls=0,fail_mesh_call=0;
	std::map<uint64_t,Backend::MeshInfo> meshes;
	std::set<uint64_t> materials;
	std::map<uint64_t,std::array<uint64_t,2>> objects;
	uint64_t serial=100;
	Backend::IMeshStorage *MeshStorage() override { return this; }
	Backend::IMaterialStorage *MaterialStorage() override { return this; }
	Backend::IObjectStorage *ObjectStorage() override { return this; }
	Backend::IFrameFence *Fence() override { return this; }
	Backend::Status Create(Backend::EngineStage,const Backend::RendererConfig &,const Backend::SurfaceExtent &) override { return Backend::Status::Ok(); }
	void Destroy(Backend::EngineStage) noexcept override {}
	Backend::Status Resize(const Backend::SurfaceExtent &) override { return Backend::Status::Ok(); }
	Backend::Status RenderFrame() override { return Backend::Status::Ok(); }
	Backend::Status SetPresenting(bool) override { return Backend::Status::Ok(); }
	uint32_t LiveObjectCount() const override { return uint32_t(this->meshes.size()+this->materials.size()+this->objects.size()); }
	Backend::Result<Backend::FrameProgress> Progress() override { return Backend::FrameProgress{}; }
	Backend::Status WaitIdle() override { return Backend::Status::Ok(); }
	Backend::Result<uint64_t> CreateNativeMesh(const Scene::MeshDescriptor &mesh,bool dynamic) override { if (++this->mesh_calls==this->fail_mesh_call) return Backend::Error(Backend::ErrorCategory::Internal,"injected second part upload failure"); const auto token=++this->serial; this->meshes.emplace(token,Backend::DescribeMesh(mesh,dynamic)); return token; }
	Backend::Status UpdateNativeMesh(uint64_t,const Scene::MeshDescriptor &) override { return Backend::Status::Ok(); }
	Backend::Status DestroyNativeMesh(uint64_t token) override { for (const auto &[id,assets]:this->objects) if (assets[0]==token) return Backend::Failure(Backend::ErrorCategory::InvalidData,"mesh still bound"); return this->meshes.erase(token)?Backend::Status::Ok():Backend::Failure(Backend::ErrorCategory::InvalidData,"stale mesh"); }
	Backend::Result<Backend::MeshInfo> NativeMeshInfo(uint64_t token) override { const auto it=this->meshes.find(token); return it==this->meshes.end()?Backend::Result<Backend::MeshInfo>(Backend::Error(Backend::ErrorCategory::InvalidData,"stale mesh")):Backend::Result<Backend::MeshInfo>(it->second); }
	Backend::Result<uint64_t> CreateNativeMaterial(const Scene::MaterialDescriptor &) override { const auto token=++this->serial; this->materials.insert(token); return token; }
	Backend::Status DestroyNativeMaterial(uint64_t token) override { for (const auto &[id,assets]:this->objects) if (assets[1]==token) return Backend::Failure(Backend::ErrorCategory::InvalidData,"material still bound"); return this->materials.erase(token)?Backend::Status::Ok():Backend::Failure(Backend::ErrorCategory::InvalidData,"stale material"); }
	Backend::Result<uint64_t> CreateNativeObject(uint64_t mesh,uint64_t material,const Backend::ObjectDescriptor &) override { const auto token=++this->serial; this->objects.emplace(token,std::array{mesh,material}); return token; }
	Backend::Status UpdateNativeObject(uint64_t,const Backend::ObjectDescriptor &) override { return Backend::Status::Ok(); }
	Backend::Status DestroyNativeObject(uint64_t token) override { return this->objects.erase(token)?Backend::Status::Ok():Backend::Failure(Backend::ErrorCategory::InvalidData,"stale object"); }
};
}
TEST_CASE("W09-016 six hundred fast pan frames retain complete proxy or current coverage with bounded residency")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); Scene::ResourceRetirement retirement(*backend.Fence()); CpuChunkCache cache(2048,1,64); const auto root=PresentationRoot(); Scene::MaterialDescriptor material; material.base_colour={.28f,.55f,.16f,1}; TerrainBuildPriority priority(64); std::atomic<uint64_t> epoch{1}; const Scene::WorkCancellation cancel{{},epoch,1};
	std::map<ChunkKey,std::unique_ptr<TerrainChunkPresentation>> live; struct Pending { TerrainBuildTicket ticket; TerrainBuildResult result; int due; }; std::map<ChunkKey,Pending> pending; size_t probes=0,max_meshes=0;
	for (int frame=0;frame<600;++frame) {
		const uint32_t center=10+uint32_t(frame*8/60); const std::set<ChunkKey> wanted{{center-1,0},{center,0},{center+1,0}};
		for (auto it=live.begin();it!=live.end();) { const bool keep=wanted.contains(it->first); REQUIRE(it->second->SetPresence(keep && it->first.x==center,keep,false)); if (keep) { ++it; continue; } if (const auto job=pending.find(it->first);job!=pending.end()) { REQUIRE(CancelTerrainBuild(cache,job->second.ticket)); pending.erase(job); } priority.Remove(it->first); REQUIRE(it->second->CanEvict()); REQUIRE(it->second->Evict()); it=live.erase(it); }
		for (const auto key:wanted) { REQUIRE(cache.Observe(key,root.chunks->at(key))); if (!live.contains(key)) live.emplace(key,std::make_unique<TerrainChunkPresentation>(cache,key,backend,retirement,1,RenderObjectKey{RenderObjectCategory::Tile,key.x*16,1})); REQUIRE(live.at(key)->SetPresence(key.x==center,true,false)); REQUIRE(live.at(key)->Observe(root)); REQUIRE(live.at(key)->EnsureCoverage(root,material)); const auto *record=cache.Find(key); if (record->NeedsTerrainBuild() && !record->building) REQUIRE(priority.Upsert({key,record->terrain_input_revision,key.x==center?TerrainJobBand::UnderCamera:TerrainJobBand::Margin,double(key.x==center?0:1),bool(record->terrain_mesh)})); }
		if (const auto next=priority.Take()) { const auto ticket=StartTerrainBuild(cache,root,next->key); REQUIRE(ticket); const auto result=RunTerrainBuild(*ticket,cancel); REQUIRE(result.state==TerrainBuildState::Ready); pending.emplace(next->key,Pending{*ticket,result,frame+3}); }
		for (auto it=pending.begin();it!=pending.end();) { if (it->second.due>frame) { ++it; continue; } REQUIRE(ApplyTerrainBuild(cache,1,it->second.result)); REQUIRE(live.at(it->first)->Commit(root,it->second.ticket.revision,it->second.result.descriptor,material)); it=pending.erase(it); }
		for (auto key:wanted) { const auto view=live.at(key)->View(); REQUIRE(view.mesh); REQUIRE(view.gpu); CHECK((view.kind==TerrainPresentationKind::Proxy || view.kind==TerrainPresentationKind::Current)); const auto info=backend.Meshes()->Info(view.gpu->mesh); REQUIRE(info); CHECK(info.Value().vertices==view.mesh->positions.size()); for (uint32_t x=key.x*16;x<(key.x+1)*16;++x) { ++probes; CHECK(Covers(*view.mesh,x+.5,.5)); } }
		max_meshes=std::max(max_meshes,backend.Meshes()->LiveCount()); CHECK(cache.Size()<=64); CHECK(backend.Objects()->LiveCount()<=3); CHECK(backend.Meshes()->LiveCount()<=6); REQUIRE(backend.BeginFrame()); REQUIRE(backend.EndFrame()); REQUIRE(retirement.Collect());
	}
	CHECK(probes==28800); CHECK(cache.BuildCount()==82); CHECK(cache.Size()==64); CHECK(cache.Evictions()==18); CHECK(root.revision==1); CHECK(pending.empty()); CHECK(max_meshes<=6);
	for (auto &[key,presentation]:live) { REQUIRE(presentation->SetPresence(false,false,false)); REQUIRE(presentation->Evict()); } live.clear();
	const ChunkKey revisit{85,0}; const auto *record=cache.Find(revisit); REQUIRE(record); CHECK_FALSE(record->NeedsTerrainBuild()); const auto builds=cache.BuildCount(); TerrainChunkPresentation cached(cache,revisit,backend,retirement,1,{RenderObjectCategory::Tile,85*16,1}); REQUIRE(cached.Observe(root)); REQUIRE(cached.Commit(root,record->terrain_input_revision,record->terrain_mesh,material)); CHECK(cached.View().kind==TerrainPresentationKind::Current); CHECK(cache.BuildCount()==builds);
	const auto unchanged=cached.View(); REQUIRE(cached.Commit(root,record->terrain_input_revision,record->terrain_mesh,material)); CHECK(cached.View().gpu->mesh==unchanged.gpu->mesh); CHECK(cached.View().gpu->material==unchanged.gpu->material); CHECK(cached.View().gpu->object==unchanged.gpu->object); material.base_colour[0]=.7f; REQUIRE(cached.Commit(root,record->terrain_input_revision,record->terrain_mesh,material)); CHECK(cached.View().gpu->mesh==unchanged.gpu->mesh); CHECK(cached.View().gpu->material!=unchanged.gpu->material);
	auto colours=*record->terrain_mesh; colours.colours[0][0]=.25f; const auto rematerialized=std::make_shared<const Scene::MeshDescriptor>(std::move(colours)); REQUIRE(cached.Commit(root,record->terrain_input_revision,rematerialized,material)); const auto coloured=cached.View().gpu->mesh; CHECK(coloured!=unchanged.gpu->mesh); REQUIRE(cached.EnsureCoverage(root,material)); CHECK(cached.View().gpu->mesh==coloured); CHECK(cache.BuildCount()==builds);
	REQUIRE(cached.Evict()); CHECK(backend.Objects()->LiveCount()==0); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); REQUIRE(backend.Shutdown());
}
TEST_CASE("W09-016 dirty current representation stays previous until ready and protection prevents premature eviction")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); Scene::ResourceRetirement retirement(*backend.Fence()); CpuChunkCache cache(16,1); auto root=PresentationRoot(1); REQUIRE(cache.Observe({0,0},root.chunks->at({0,0}))); TerrainChunkPresentation presentation(cache,{0,0},backend,retirement,1,{RenderObjectCategory::Tile,0,1}); Scene::MaterialDescriptor material; std::atomic<uint64_t> epoch{1}; const Scene::WorkCancellation cancel{{},epoch,1}; REQUIRE(presentation.Observe(root)); REQUIRE(presentation.EnsureCoverage(root,material)); const auto first=StartTerrainBuild(cache,root,{0,0}); REQUIRE(first); const auto result=RunTerrainBuild(*first,cancel); REQUIRE(ApplyTerrainBuild(cache,1,result)); REQUIRE(presentation.Commit(root,first->revision,result.descriptor,material)); const auto old=presentation.View().gpu->mesh;
	auto next=PresentationRoot(1,8); next.revision=2; REQUIRE(cache.Observe({0,0},next.chunks->at({0,0}))); REQUIRE(presentation.Observe(next)); REQUIRE(presentation.EnsureCoverage(next,material)); CHECK(presentation.View().kind==TerrainPresentationKind::Previous); CHECK(presentation.View().gpu->mesh==old); CHECK_FALSE(presentation.Observe(root));
	REQUIRE(presentation.SetPresence(true,true,false)); CHECK_FALSE(presentation.CanEvict()); CHECK_FALSE(presentation.Evict()); REQUIRE(presentation.SetPresence(false,true,false)); CHECK_FALSE(presentation.CanEvict()); REQUIRE(presentation.SetPresence(false,false,true)); CHECK_FALSE(presentation.CanEvict()); REQUIRE(presentation.SetPresence(false,false,false)); const auto ticket=StartTerrainBuild(cache,next,{0,0}); REQUIRE(ticket); CHECK_FALSE(presentation.CanEvict()); CHECK_FALSE(presentation.Evict()); CHECK(presentation.View().gpu->mesh==old);
	const auto ready=RunTerrainBuild(*ticket,cancel); REQUIRE(ApplyTerrainBuild(cache,1,ready)); REQUIRE(presentation.Commit(next,ticket->revision,ready.descriptor,material)); CHECK(presentation.View().kind==TerrainPresentationKind::Current); CHECK(presentation.View().gpu->mesh!=old); CHECK(presentation.CanEvict()); REQUIRE(presentation.Evict()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); REQUIRE(backend.Shutdown());
}
TEST_CASE("W09-017 displayed face ownership remains paired with previous mesh after newer cache completion")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); Scene::ResourceRetirement retirement(*backend.Fence()); CpuChunkCache cache(16,1); auto root=PresentationRoot(1); REQUIRE(cache.Observe({0,0},root.chunks->at({0,0}))); TerrainChunkPresentation presentation(cache,{0,0},backend,retirement,1,{RenderObjectCategory::Tile,0,1}); Scene::MaterialDescriptor material; std::atomic<uint64_t> epoch{1}; const Scene::WorkCancellation cancel{{},epoch,1}; REQUIRE(presentation.Observe(root)); REQUIRE(presentation.EnsureCoverage(root,material)); REQUIRE(presentation.View().geometry); const auto first=StartTerrainBuild(cache,root,{0,0}); REQUIRE(first); const auto ready=RunTerrainBuild(*first,cancel); REQUIRE(ApplyTerrainBuild(cache,1,ready)); REQUIRE(presentation.Commit(root,first->revision,ready.descriptor,material)); const auto previous=presentation.View(); REQUIRE(previous.geometry);
	auto next=PresentationRoot(1,8); next.revision=2; REQUIRE(cache.Observe({0,0},next.chunks->at({0,0}))); REQUIRE(presentation.Observe(next)); const auto ticket=StartTerrainBuild(cache,next,{0,0}); REQUIRE(ticket); const auto newer=RunTerrainBuild(*ticket,cancel); REQUIRE(ApplyTerrainBuild(cache,1,newer)); CHECK(cache.Find({0,0})->terrain_cpu!=previous.geometry); CHECK(presentation.View().geometry==previous.geometry); CHECK(presentation.View().mesh==previous.mesh); REQUIRE(presentation.Commit(next,ticket->revision,newer.descriptor,material)); CHECK(presentation.View().geometry==newer.geometry); REQUIRE(presentation.Clear()); REQUIRE(backend.Shutdown());
}
TEST_CASE("W09-016 explicit empty source completion removes transient proxy and does not recreate it")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); Scene::ResourceRetirement retirement(*backend.Fence()); CpuChunkCache cache(16,1); auto root=PresentationRoot(1,4,true); REQUIRE(cache.Observe({0,0},root.chunks->at({0,0}))); TerrainChunkPresentation presentation(cache,{0,0},backend,retirement,1,{RenderObjectCategory::Tile,0,1}); Scene::MaterialDescriptor material; REQUIRE(presentation.Observe(root)); REQUIRE(presentation.EnsureCoverage(root,material)); CHECK(presentation.View().kind==TerrainPresentationKind::Proxy); std::atomic<uint64_t> epoch{1}; const Scene::WorkCancellation cancel{{},epoch,1}; const auto ticket=StartTerrainBuild(cache,root,{0,0}); REQUIRE(ticket); const auto ready=RunTerrainBuild(*ticket,cancel); REQUIRE(ApplyTerrainBuild(cache,1,ready)); REQUIRE(presentation.Commit(root,ticket->revision,ready.descriptor,material)); CHECK(presentation.View().kind==TerrainPresentationKind::Empty); CHECK_FALSE(presentation.View().mesh); CHECK_FALSE(presentation.View().gpu); REQUIRE(retirement.Collect()); REQUIRE(presentation.EnsureCoverage(root,material)); CHECK(backend.Objects()->LiveCount()==0); CHECK(backend.Meshes()->LiveCount()==0); auto other=root; other.world_epoch=2; CHECK_FALSE(presentation.Observe(other)); REQUIRE(presentation.Clear()); REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-008 paired terrain presentation retains full ownership through dirty plain and empty transitions")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); Scene::ResourceRetirement retirement(*backend.Fence()); CpuChunkCache cache(16,1); auto root=PresentationRoot(1);
	const auto ready=PresentationBuild(cache,root); const auto [plain,grass]=PresentationParts(root,ready); Scene::MaterialDescriptor material,grass_material; grass_material.base_colour={.2f,.6f,.3f,1};
	TerrainChunkPresentation presentation(cache,{0,0},backend,retirement,1,{RenderObjectCategory::Tile,0,1}); REQUIRE(presentation.Commit(root,ready.revision,plain,material,grass,grass_material)); const auto current=presentation.View();
	REQUIRE(current.gpu); REQUIRE(current.grass_gpu); CHECK(current.mesh==plain); CHECK(current.grass_mesh==grass); CHECK(current.geometry==ready.geometry); CHECK(current.kind==TerrainPresentationKind::Current); CHECK(current.revision==ready.revision); CHECK(current.gpu->revision==current.grass_gpu->revision); CHECK(current.gpu->mesh!=current.grass_gpu->mesh); CHECK(backend.Objects()->LiveCount()==2);
	CHECK(backend.Materials()->Info(current.grass_gpu->material).Value().descriptor.base_colour==grass_material.base_colour);
	CHECK_FALSE(presentation.Commit(root,ready.revision+1,plain,material,grass,grass_material)); CHECK(presentation.View().gpu->object==current.gpu->object); CHECK(presentation.View().grass_gpu->object==current.grass_gpu->object);
	REQUIRE(presentation.EnsureCoverage(root,material)); CHECK(presentation.View().gpu->mesh==current.gpu->mesh); CHECK(presentation.View().grass_gpu->mesh==current.grass_gpu->mesh);
	auto next=PresentationRoot(1,8); next.revision=2; REQUIRE(cache.Observe({0,0},next.chunks->at({0,0}))); REQUIRE(presentation.Observe(next)); CHECK(presentation.View().kind==TerrainPresentationKind::Previous);
	const auto newer=PresentationBuild(cache,next); const auto [new_plain,new_grass]=PresentationParts(next,newer); CHECK(presentation.View().geometry==ready.geometry); CHECK(presentation.View().mesh==plain); CHECK(presentation.View().grass_mesh==grass);
	REQUIRE(presentation.Commit(next,newer.revision,new_plain,material,new_grass,grass_material)); const auto replaced=presentation.View(); REQUIRE(replaced.gpu); REQUIRE(replaced.grass_gpu); CHECK(replaced.kind==TerrainPresentationKind::Current); CHECK(replaced.geometry==newer.geometry); CHECK(replaced.revision==newer.revision); CHECK(replaced.gpu->revision==replaced.grass_gpu->revision);
	REQUIRE(presentation.Commit(next,newer.revision,newer.descriptor,material)); const auto plain_only=presentation.View(); REQUIRE(plain_only.gpu); CHECK_FALSE(plain_only.grass_gpu); CHECK_FALSE(plain_only.grass_mesh); CHECK(plain_only.mesh==newer.descriptor); CHECK(plain_only.geometry==newer.geometry); CHECK(backend.Objects()->LiveCount()==1);
	auto water=PresentationRoot(1,8,true); water.revision=3; const auto empty=PresentationBuild(cache,water); REQUIRE_FALSE(empty.descriptor); REQUIRE(presentation.Commit(water,empty.revision,nullptr,material)); const auto absent=presentation.View(); CHECK(absent.kind==TerrainPresentationKind::Empty); CHECK(absent.geometry==empty.geometry); CHECK_FALSE(absent.mesh); CHECK_FALSE(absent.gpu); CHECK_FALSE(absent.grass_mesh); CHECK_FALSE(absent.grass_gpu);
	REQUIRE(presentation.EnsureCoverage(water,material)); REQUIRE(retirement.Collect()); CHECK(backend.Objects()->LiveCount()==0); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); REQUIRE(presentation.Clear()); REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-008 paired terrain grass only current coverage never installs a plain proxy")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); Scene::ResourceRetirement retirement(*backend.Fence()); CpuChunkCache cache(16,1); const auto root=PresentationRoot(1); const auto ready=PresentationBuild(cache,root); Scene::MaterialDescriptor material;
	// Cache geometry is nonempty; both descriptor parts are caller-owned presentation data.
	TerrainChunkPresentation presentation(cache,{0,0},backend,retirement,1,{RenderObjectCategory::Tile,0,1}); REQUIRE(presentation.Commit(root,ready.revision,nullptr,material,ready.descriptor,material)); const auto view=presentation.View();
	CHECK(view.kind==TerrainPresentationKind::Current); CHECK(view.revision==ready.revision); CHECK_FALSE(view.mesh); CHECK_FALSE(view.gpu); REQUIRE(view.grass_mesh); REQUIRE(view.grass_gpu); CHECK(view.geometry==ready.geometry); CHECK(backend.Objects()->LiveCount()==1);
	REQUIRE(presentation.EnsureCoverage(root,material)); CHECK_FALSE(presentation.View().gpu); CHECK(presentation.View().grass_gpu->mesh==view.grass_gpu->mesh); CHECK(backend.Objects()->LiveCount()==1); CHECK(cache.BuildCount()==1);
	CHECK_FALSE(presentation.SetPresentationMesh(root,ready.descriptor)); CHECK_FALSE(presentation.SetPresentationMeshes(root,ready.descriptor,ready.descriptor));
	auto highlighted=*ready.descriptor; highlighted.colours[0][0]=.3f; const auto effect=std::make_shared<const Scene::MeshDescriptor>(std::move(highlighted)); REQUIRE(presentation.SetPresentationMeshes(root,nullptr,effect)); CHECK_FALSE(presentation.View().gpu); CHECK(presentation.View().grass_mesh==effect); CHECK(presentation.View().geometry==ready.geometry);
	REQUIRE(presentation.Commit(root,ready.revision,nullptr,material,ready.descriptor,material)); CHECK(presentation.View().grass_mesh==ready.descriptor); REQUIRE(presentation.Clear()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-008 paired terrain highlights restore both base parts and material changes retain both meshes")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); Scene::ResourceRetirement retirement(*backend.Fence()); CpuChunkCache cache(16,1); const auto root=PresentationRoot(1); const auto ready=PresentationBuild(cache,root); const auto [plain,grass]=PresentationParts(root,ready); Scene::MaterialDescriptor material,grass_material; grass_material.base_colour={.2f,.6f,.3f,1};
	TerrainChunkPresentation presentation(cache,{0,0},backend,retirement,1,{RenderObjectCategory::Tile,0,1}); REQUIRE(presentation.Commit(root,ready.revision,plain,material,grass,grass_material)); const auto base=presentation.View(); REQUIRE(base.gpu); REQUIRE(base.grass_gpu);
	auto a=*plain,b=*grass; a.colours[0][0]=.25f; b.colours[0][1]=.75f; const auto highlight_plain=std::make_shared<const Scene::MeshDescriptor>(std::move(a)),highlight_grass=std::make_shared<const Scene::MeshDescriptor>(std::move(b));
	CHECK_FALSE(presentation.SetPresentationMesh(root,highlight_plain)); CHECK_FALSE(presentation.SetPresentationMeshes(root,highlight_plain,nullptr)); CHECK_FALSE(presentation.SetPresentationMeshes(root,highlight_plain,std::make_shared<const Scene::MeshDescriptor>())); CHECK(presentation.View().gpu->mesh==base.gpu->mesh); CHECK(presentation.View().grass_gpu->mesh==base.grass_gpu->mesh);
	REQUIRE(presentation.SetPresentationMeshes(root,highlight_plain,highlight_grass)); const auto effect=presentation.View(); REQUIRE(effect.gpu); REQUIRE(effect.grass_gpu); CHECK(effect.mesh==highlight_plain); CHECK(effect.grass_mesh==highlight_grass); CHECK(effect.gpu->mesh!=base.gpu->mesh); CHECK(effect.grass_gpu->mesh!=base.grass_gpu->mesh); CHECK(effect.geometry==ready.geometry); CHECK(effect.revision==ready.revision); CHECK(effect.gpu->revision==effect.grass_gpu->revision);
	REQUIRE(presentation.Commit(root,ready.revision,plain,material,grass,grass_material)); const auto restored=presentation.View(); REQUIRE(restored.gpu); REQUIRE(restored.grass_gpu); CHECK(restored.mesh==plain); CHECK(restored.grass_mesh==grass); CHECK(restored.geometry==ready.geometry);
	material.base_colour[0]=.7f; grass_material.base_colour[1]=.8f; REQUIRE(presentation.Commit(root,ready.revision,plain,material,grass,grass_material)); const auto recoloured=presentation.View(); REQUIRE(recoloured.gpu); REQUIRE(recoloured.grass_gpu); CHECK(recoloured.gpu->mesh==restored.gpu->mesh); CHECK(recoloured.grass_gpu->mesh==restored.grass_gpu->mesh); CHECK(recoloured.gpu->material!=restored.gpu->material); CHECK(recoloured.grass_gpu->material!=restored.grass_gpu->material); CHECK(recoloured.geometry==ready.geometry); CHECK(cache.BuildCount()==1);
	REQUIRE(presentation.Clear()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-008 paired terrain prevalidates both descriptors and materials before replacing either receipt")
{
	for (unsigned invalid=0;invalid<12;++invalid) {
		CAPTURE(invalid); Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); Scene::ResourceRetirement retirement(*backend.Fence()); CpuChunkCache cache(16,1); const auto root=PresentationRoot(1); const auto ready=PresentationBuild(cache,root); auto [plain,grass]=PresentationParts(root,ready); Scene::MaterialDescriptor material,grass_material;
		TerrainChunkPresentation presentation(cache,{0,0},backend,retirement,1,{RenderObjectCategory::Tile,0,1}); REQUIRE(presentation.Commit(root,ready.revision,ready.descriptor,material)); const auto before=presentation.View(); REQUIRE(before.gpu);
		if (invalid==0) plain=std::make_shared<const Scene::MeshDescriptor>(); if (invalid==1) grass=std::make_shared<const Scene::MeshDescriptor>(); if (invalid==2) material.base_colour[0]=NAN; if (invalid==3) grass_material.base_colour[0]=NAN;
		if (invalid==4 || invalid==5) { const auto stale=backend.Textures()->Create({1,1,Scene::TextureFormat::RGBA8_sRGB,{255,255,255,255}},false); REQUIRE(stale); REQUIRE(backend.Textures()->Destroy(stale.Value())); (invalid==4?material:grass_material).texture=stale.Value(); }
		std::vector<Backend::TextureHandle> textures;
		if (invalid>=6) {
			const unsigned layout=(invalid-6)/2; Scene::TextureDescriptor index{1,1,Scene::TextureFormat::R8_UNorm,{37}},palette{256,1,Scene::TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(1024,255)};
			if (layout==0) index={1,1,Scene::TextureFormat::RGBA8_sRGB,{255,255,255,255}};
			if (layout==1) palette={128,1,Scene::TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(512,255)};
			if (layout==2) palette={256,1,Scene::TextureFormat::R8_UNorm,std::vector<uint8_t>(256,37)};
			const auto index_handle=backend.Textures()->Create(index,false),palette_handle=backend.Textures()->Create(palette,false); REQUIRE(index_handle); REQUIRE(palette_handle); textures={index_handle.Value(),palette_handle.Value()};
			auto &malformed=invalid%2?grass_material:material; malformed.texture=index_handle.Value(); malformed.palette_texture=palette_handle.Value();
		}
		CHECK_FALSE(presentation.Commit(root,ready.revision,plain,material,grass,grass_material)); const auto after=presentation.View(); CHECK(after.gpu); if (after.gpu) CHECK(after.gpu->object==before.gpu->object); CHECK(after.mesh==before.mesh); CHECK(after.geometry==before.geometry); CHECK(after.kind==before.kind); CHECK(after.revision==before.revision); CHECK_FALSE(after.grass_gpu); CHECK(backend.Meshes()->LiveCount()==1); CHECK(backend.Materials()->LiveCount()==1); CHECK(backend.Objects()->LiveCount()==1); CHECK(retirement.Pending()==0);
		CHECK(presentation.Observe(root)); REQUIRE(presentation.Clear()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0);
		for (auto texture:textures) { CHECK(backend.Textures()->Info(texture).Value().native_pins==0); REQUIRE(backend.Textures()->Destroy(texture)); } CHECK(backend.Textures()->LiveCount()==0); REQUIRE(backend.Shutdown());
	}
}

TEST_CASE("W44-008 paired terrain second upload failure hides partial state until terminal clear and reconstruction")
{
	auto session=std::make_unique<PresentationFailureSession>(); auto *native=session.get(); Backend::OgreRenderBackend backend(std::move(session),{}); REQUIRE(backend.Initialize({100,100,100,100})); Scene::ResourceRetirement retirement(*backend.Fence()); CpuChunkCache cache(16,1); const auto root=PresentationRoot(1); const auto ready=PresentationBuild(cache,root); const auto [plain,grass]=PresentationParts(root,ready); Scene::MaterialDescriptor material;
	TerrainChunkPresentation presentation(cache,{0,0},backend,retirement,1,{RenderObjectCategory::Tile,0,1}); REQUIRE(presentation.Commit(root,ready.revision,ready.descriptor,material)); native->fail_mesh_call=3;
	// Upload 2 replaces plain; upload 3 then fails grass. The owner must clear before presenting.
	CHECK_FALSE(presentation.Commit(root,ready.revision,plain,material,grass,material)); const auto hidden=presentation.View(); CHECK(hidden.kind==TerrainPresentationKind::None); CHECK_FALSE(hidden.mesh); CHECK_FALSE(hidden.gpu); CHECK_FALSE(hidden.grass_mesh); CHECK_FALSE(hidden.grass_gpu); CHECK_FALSE(hidden.geometry);
	CHECK_FALSE(presentation.Observe(root)); CHECK_FALSE(presentation.SetPresence(true,true,false)); CHECK_FALSE(presentation.EnsureCoverage(root,material)); CHECK_FALSE(presentation.Commit(root,ready.revision,ready.descriptor,material)); CHECK_FALSE(presentation.SetPresentationMesh(root,ready.descriptor)); CHECK_FALSE(presentation.SetPresentationMeshes(root,plain,grass)); CHECK_FALSE(presentation.CanEvict());
	REQUIRE(presentation.Clear()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); CHECK_FALSE(presentation.Commit(root,ready.revision,ready.descriptor,material));
	native->fail_mesh_call=0; TerrainChunkPresentation reconstructed(cache,{0,0},backend,retirement,1,{RenderObjectCategory::Tile,0,1}); REQUIRE(reconstructed.Commit(root,ready.revision,plain,material,grass,material)); REQUIRE(reconstructed.View().gpu); REQUIRE(reconstructed.View().grass_gpu); CHECK(cache.BuildCount()==1); REQUIRE(reconstructed.Clear()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); REQUIRE(backend.Shutdown());
}
