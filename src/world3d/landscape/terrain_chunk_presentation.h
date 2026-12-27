/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_TERRAIN_CHUNK_PRESENTATION_H
#define WORLD3D_LANDSCAPE_TERRAIN_CHUNK_PRESENTATION_H
#include "cpu_chunk_cache.h"
#include "gpu_chunk_record.h"
#include "terrain_semantics.h"
namespace World3D::Landscape {
enum class TerrainPresentationKind : uint8_t { None,Proxy,Previous,Current,Empty };
struct TerrainPresentationView {
	TerrainPresentationKind kind=TerrainPresentationKind::None;
	uint64_t revision=0;
	std::shared_ptr<const Scene::MeshDescriptor> mesh;
	std::optional<GpuSurfaceInfo> gpu;
	std::shared_ptr<const TerrainMesh> geometry;
	std::shared_ptr<const Scene::MeshDescriptor> grass_mesh;
	std::optional<GpuSurfaceInfo> grass_gpu;
};
class TerrainChunkPresentation {
public:
	TerrainChunkPresentation(CpuChunkCache &cache,ChunkKey key,Backend::IRenderBackend &backend,Scene::ResourceRetirement &retirement,uint64_t epoch,RenderObjectKey owner) : cache(cache),key(key),backend(backend),epoch(epoch),owner(owner),resources(backend,retirement,owner)
	{
		if (!epoch || !cache.Find(key)) throw std::invalid_argument("presentation needs a resident chunk and world epoch"); this->thread.Claim();
	}
	~TerrainChunkPresentation() { this->Clear(); }
	Backend::Status SetPresence(bool visible,bool within_margin,bool pinned)
	{
		const auto admitted=this->Admit(); if (!admitted) return admitted;
		if (visible && !within_margin) return Backend::Failure(Backend::ErrorCategory::InvalidData,"visible chunk must be inside margin");
		if (!this->cache.SetProtection(this->key,visible||within_margin,pinned) && (visible||within_margin||pinned)) return Backend::Failure(Backend::ErrorCategory::InvalidData,"missing protected CPU chunk");
		this->visible=visible; this->within_margin=within_margin; this->pinned=pinned; return Backend::Status::Ok();
	}
	Backend::Status Observe(const Snapshot::WorldSnapshot &snapshot)
	{
		const auto admitted=this->Admit(); if (!admitted) return admitted; const auto *record=this->Input(snapshot); if (!record) return Backend::Failure(Backend::ErrorCategory::InvalidData,"presentation source/world mismatch");
		this->source_revision=snapshot.revision; this->desired_revision=record->terrain_input_revision;
		if (this->desired_revision!=this->rendered_revision) { if (this->kind==TerrainPresentationKind::Current) this->kind=TerrainPresentationKind::Previous; if (this->kind==TerrainPresentationKind::Empty) this->kind=TerrainPresentationKind::None; }
		return Backend::Status::Ok();
	}
	/** Temporary core-covering plane only; caller commits ready data before requesting fallback. */
	Backend::Status EnsureCoverage(const Snapshot::WorldSnapshot &snapshot,const Scene::MaterialDescriptor &material)
	{
		const auto observed=this->Observe(snapshot); if (!observed) return observed;
		if (this->resources.Surface(ChunkSurface::Terrain) || this->resources.Surface(ChunkSurface::TerrainGrass) || this->kind==TerrainPresentationKind::Empty) return Backend::Status::Ok();
		auto proxy=BuildTerrainProxy(*this->cache.Find(this->key)->input.terrain,this->key,snapshot.width,snapshot.height); if (!proxy) return Backend::Failure(Backend::ErrorCategory::InvalidData,"invalid proxy source");
		auto descriptor=TerrainDescriptor(*proxy); if (!descriptor) return Backend::Failure(Backend::ErrorCategory::InvalidData,"invalid proxy geometry");
		auto mesh=std::make_shared<const Scene::MeshDescriptor>(std::move(*descriptor)); if (!this->ValidatePart(mesh,material)) return Backend::Failure(Backend::ErrorCategory::InvalidData,"invalid proxy material");
		const auto submitted=this->SubmitParts(snapshot,mesh,material,nullptr,{}); if (!submitted) return submitted;
		this->displayed=std::move(mesh); this->displayed_geometry=std::make_shared<const TerrainMesh>(std::move(*proxy)); this->displayed_material=material; this->kind=TerrainPresentationKind::Proxy; this->rendered_revision=0; return Backend::Status::Ok();
	}
	Backend::Status Commit(const Snapshot::WorldSnapshot &snapshot,uint64_t revision,std::shared_ptr<const Scene::MeshDescriptor> mesh,const Scene::MaterialDescriptor &material,std::shared_ptr<const Scene::MeshDescriptor> grass_mesh=nullptr,const Scene::MaterialDescriptor &grass_material={})
	{
		const auto admitted=this->Admit(); if (!admitted) return admitted; const auto *record=this->Input(snapshot);
		if (!record || !revision || revision!=record->terrain_input_revision || record->NeedsTerrainBuild() || record->terrain_mesh_revision!=revision || bool(mesh || grass_mesh)!=bool(record->terrain_mesh)) return Backend::Failure(Backend::ErrorCategory::InvalidData,"presentation result is not current and ready");
		if (!this->ValidatePart(mesh,material) || !this->ValidatePart(grass_mesh,grass_material)) return Backend::Failure(Backend::ErrorCategory::InvalidData,"invalid terrain presentation parts");
		const auto submitted=this->SubmitParts(snapshot,mesh,material,grass_mesh,grass_material); if (!submitted) return submitted;
		this->effect_mesh.reset(); this->effect_grass_mesh.reset(); this->displayed=std::move(mesh); this->displayed_grass=std::move(grass_mesh); this->displayed_geometry=record->terrain_cpu; this->displayed_material=material; this->displayed_grass_material=grass_material;
		this->source_revision=snapshot.revision; this->desired_revision=this->rendered_revision=revision; this->kind=(this->displayed || this->displayed_grass)?TerrainPresentationKind::Current:TerrainPresentationKind::Empty; return Backend::Status::Ok();
	}
	/** Replace only presentation vertices; source/cache geometry and revisions stay authoritative. */
	Backend::Status SetPresentationMesh(const Snapshot::WorldSnapshot &snapshot,std::shared_ptr<const Scene::MeshDescriptor> mesh) {
		const auto admitted=this->Admit(); if (!admitted) return admitted;
		if (this->displayed_grass) return Backend::Failure(Backend::ErrorCategory::InvalidData,"grass presentation requires both parts");
		return this->SetPresentationMeshes(snapshot,std::move(mesh),nullptr);
	}
	Backend::Status SetPresentationMeshes(const Snapshot::WorldSnapshot &snapshot,std::shared_ptr<const Scene::MeshDescriptor> mesh,std::shared_ptr<const Scene::MeshDescriptor> grass_mesh) {
		const auto admitted=this->Admit(); if (!admitted) return admitted;
		if (!this->Input(snapshot) || bool(mesh)!=bool(this->displayed) || bool(grass_mesh)!=bool(this->displayed_grass) || !this->ValidatePart(mesh,this->displayed_material) || !this->ValidatePart(grass_mesh,this->displayed_grass_material)) return Backend::Failure(Backend::ErrorCategory::InvalidData,"invalid terrain presentation replacement");
		const auto submitted=this->SubmitParts(snapshot,mesh,this->displayed_material,grass_mesh,this->displayed_grass_material); if (!submitted) return submitted;
		const auto observed=this->Observe(snapshot); if (!observed) return observed;
		this->effect_mesh=mesh==this->displayed?nullptr:std::move(mesh); this->effect_grass_mesh=grass_mesh==this->displayed_grass?nullptr:std::move(grass_mesh); return Backend::Status::Ok();
	}
	TerrainPresentationView View() const
	{
		if (!this->Admit()) return {};
		auto gpu=this->resources.Surface(ChunkSurface::Terrain),grass_gpu=this->resources.Surface(ChunkSurface::TerrainGrass);
		const auto mesh=this->effect_mesh?this->effect_mesh:this->displayed,grass_mesh=this->effect_grass_mesh?this->effect_grass_mesh:this->displayed_grass;
		if (bool(gpu)!=bool(mesh) || bool(grass_gpu)!=bool(grass_mesh) || (gpu && gpu->revision!=this->plain_submission) || (grass_gpu && grass_gpu->revision!=this->grass_submission) || (!gpu && !grass_gpu && this->kind!=TerrainPresentationKind::Empty)) return {};
		return {this->kind,this->rendered_revision,mesh,gpu,this->displayed_geometry,grass_mesh,grass_gpu};
	}
	bool CanEvict() const
	{
		if (!this->thread.Admit("terrain presentation eviction")) return false; if (this->closed) return true;
		if (this->poisoned || this->backend.State()!=Backend::LifecycleState::Ready || this->visible || this->within_margin || this->pinned) return false;
		const auto *record=this->cache.Find(this->key); return !record || !record->building;
	}
	Backend::Status Evict() { return this->CanEvict()?this->Clear():Backend::Failure(Backend::ErrorCategory::InvalidData,"terrain presentation still protected"); }
	/** Parent cancels/joins worker jobs first; cache and backend outlive this owner. */
	Backend::Status Clear()
	{
		const auto admitted=this->thread.Admit("clear terrain presentation"); if (!admitted) return admitted; if (this->closed) return Backend::Status::Ok();
		this->poisoned=true; const auto cleared=this->resources.Clear(); if (!cleared) return cleared; this->cache.SetProtection(this->key,false,false);
		this->effect_mesh.reset(); this->effect_grass_mesh.reset(); this->displayed.reset(); this->displayed_grass.reset(); this->displayed_geometry.reset(); this->kind=TerrainPresentationKind::None; this->visible=this->within_margin=this->pinned=false; this->closed=true; return Backend::Status::Ok();
	}
private:
	CpuChunkCache &cache;
	ChunkKey key;
	Backend::IRenderBackend &backend;
	uint64_t epoch;
	RenderObjectKey owner;
	GpuChunkRecord resources;
	Backend::RenderThreadGuard thread;
	TerrainPresentationKind kind=TerrainPresentationKind::None;
	std::shared_ptr<const Scene::MeshDescriptor> displayed;
	std::shared_ptr<const Scene::MeshDescriptor> effect_mesh;
	std::shared_ptr<const Scene::MeshDescriptor> displayed_grass,effect_grass_mesh;
	std::shared_ptr<const TerrainMesh> displayed_geometry;
	Scene::MaterialDescriptor displayed_material,displayed_grass_material;
	uint64_t source_revision=0,desired_revision=0,rendered_revision=0,submission_revision=0,plain_submission=0,grass_submission=0;
	bool visible=false,within_margin=false,pinned=false,closed=false,poisoned=false;
	Backend::Status Admit() const
	{
		const auto admitted=this->thread.Admit("terrain presentation"); if (!admitted) return admitted;
		return !this->closed && !this->poisoned && this->backend.State()==Backend::LifecycleState::Ready?Backend::Status::Ok():Backend::Failure(Backend::ErrorCategory::Internal,"terrain presentation requires live Ready scope");
	}
	bool ValidatePart(const std::shared_ptr<const Scene::MeshDescriptor> &mesh,const Scene::MaterialDescriptor &material) const
	{
		return (!mesh || Scene::ValidateMeshDescriptor(*mesh)) && this->backend.Materials() && this->backend.Materials()->Validate(material);
	}
	/** Submission failure may leave one new GPU part bound: abort the frame and Clear before presenting; View is not rollback. */
	Backend::Status SubmitParts(const Snapshot::WorldSnapshot &snapshot,const std::shared_ptr<const Scene::MeshDescriptor> &mesh,const Scene::MaterialDescriptor &material,const std::shared_ptr<const Scene::MeshDescriptor> &grass_mesh,const Scene::MaterialDescriptor &grass_material)
	{
		const bool plain_replace=mesh!=(this->effect_mesh?this->effect_mesh:this->displayed),grass_replace=grass_mesh!=(this->effect_grass_mesh?this->effect_grass_mesh:this->displayed_grass);
		const bool plain_material=mesh && !SameMaterial(this->displayed_material,material),grass_material_changed=grass_mesh && !SameMaterial(this->displayed_grass_material,grass_material);
		if (!plain_replace && !grass_replace && !plain_material && !grass_material_changed) return Backend::Status::Ok();
		const auto revision=++this->submission_revision; this->poisoned=true;
		if (plain_replace || plain_material) {
			const auto submitted=plain_replace?this->resources.SetSurface(ChunkSurface::Terrain,snapshot,revision,mesh,material):this->resources.SetSurfaceMaterial(ChunkSurface::Terrain,snapshot,revision,material); if (!submitted) return submitted;
		}
		if (grass_replace || grass_material_changed) {
			const auto submitted=grass_replace?this->resources.SetSurface(ChunkSurface::TerrainGrass,snapshot,revision,grass_mesh,grass_material):this->resources.SetSurfaceMaterial(ChunkSurface::TerrainGrass,snapshot,revision,grass_material); if (!submitted) return submitted;
		}
		if (plain_replace || plain_material) this->plain_submission=revision;
		if (grass_replace || grass_material_changed) this->grass_submission=revision;
		this->poisoned=false; return Backend::Status::Ok();
	}
	const CachedCpuChunk *Input(const Snapshot::WorldSnapshot &snapshot) const
	{
		if (snapshot.schema_version!=Snapshot::SchemaVersion || snapshot.world_epoch!=this->epoch || !snapshot.revision || snapshot.revision<this->source_revision || !snapshot.chunks || !this->cache.MatchesMap(snapshot.width,snapshot.height)) return nullptr;
		const auto *record=this->cache.Find(this->key); const auto found=snapshot.chunks->find(this->key); if (!record || !record->terrain_input_revision || found==snapshot.chunks->end() || record->input.terrain!=found->second.terrain || record->input.infrastructure!=found->second.infrastructure) return nullptr;
		for (const auto &tile:*record->input.terrain) if (tile.x==this->key.x*16 && tile.y==this->key.y*16) return tile.key==this->owner?record:nullptr; return nullptr;
	}
	static bool SameMaterial(const Scene::MaterialDescriptor &a,const Scene::MaterialDescriptor &b)
	{
		return std::tie(a.mode,a.base_colour,a.texture,a.roughness,a.metalness,a.alpha_cutoff,a.double_sided,a.cast_shadows,a.receive_shadows,a.palette_texture,a.cloud_shadow,a.water_shine)==std::tie(b.mode,b.base_colour,b.texture,b.roughness,b.metalness,b.alpha_cutoff,b.double_sided,b.cast_shadows,b.receive_shadows,b.palette_texture,b.cloud_shadow,b.water_shine);
	}
};
}
#endif
