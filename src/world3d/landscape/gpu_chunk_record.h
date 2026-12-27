/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_GPU_CHUNK_RECORD_H
#define WORLD3D_LANDSCAPE_GPU_CHUNK_RECORD_H
#include "../scene/scene_registry.h"
#include "../scene/resource_retirement.h"
#include "../scene/compact_owned_mesh.h"
#include <stdexcept>
namespace World3D::Landscape {
enum class ChunkSurface : uint8_t { Terrain,Infrastructure,Water,TerrainGrass };
struct GpuSurfaceInfo { uint64_t revision; Backend::MeshHandle mesh; Backend::MaterialHandle material; Backend::ObjectHandle object; };
class GpuChunkRecord {
	static constexpr size_t MAX_INSTANCES=196; ///< Four positions of each tree model.
public:
	GpuChunkRecord(Backend::IRenderBackend &backend,Scene::ResourceRetirement &retirement,RenderObjectKey owner,size_t instance_capacity=4) : backend(backend),retirement(retirement),owner(owner),instance_capacity(instance_capacity),terrain(backend),infrastructure(backend),water(backend),terrain_grass(backend),instances(backend)
	{
		if (owner.category!=RenderObjectCategory::Tile || !owner.IsValid()) throw std::invalid_argument("chunk owner must be authoritative tile key");
		if (!instance_capacity || instance_capacity>MAX_INSTANCES) throw std::invalid_argument("invalid GPU instance capacity");
		this->thread.Claim();
	}
	GpuChunkRecord(const GpuChunkRecord &) = delete;
	GpuChunkRecord &operator=(const GpuChunkRecord &) = delete;
	~GpuChunkRecord() { this->Clear(); }
	Backend::Status SetSurface(ChunkSurface part,const Snapshot::WorldSnapshot &snapshot,uint64_t revision,std::shared_ptr<const Scene::MeshDescriptor> mesh,const Scene::MaterialDescriptor &material)
	{
		using namespace Backend;
		const auto admitted=this->Admit(); if (!admitted) return admitted;
		auto *slot=this->Slot(part);
		if (!slot || !revision || !snapshot.revision || snapshot.schema_version!=Snapshot::SchemaVersion || revision<slot->revision) return Failure(ErrorCategory::InvalidData,"invalid GPU surface revision/component");
		if (mesh && (!Scene::ValidateMeshDescriptor(*mesh) || !Scene::ValidateMaterialDescriptor(material))) return Failure(ErrorCategory::InvalidData,"invalid GPU surface data");
		if (snapshot.revision<slot->registry.Revision()) return Failure(ErrorCategory::InvalidData,"stale GPU surface snapshot");
		if (revision==slot->revision) return Status::Ok();
		if (slot->assets.mesh && this->retirement.Pending()>=256) return Failure(ErrorCategory::Unsupported,"GPU retirement backpressure");
		const auto progress=this->backend.Fence()->Progress(); if (!progress) return progress.GetError();
		if (progress.Value().completed>progress.Value().submitted) return Failure(ErrorCategory::Internal,"invalid GPU frame progress");
		this->valid=false; std::vector<ObjectDescriptor> objects;
		if (mesh) {
			const auto compact=Scene::CompactOwnedMesh(*mesh);
			const auto created=this->backend.Meshes()->Create(compact,false); if (!created) return created.GetError(); this->staging.mesh=created.Value();
			const auto mat=this->backend.Materials()->Create(material); if (!mat) return mat.GetError(); this->staging.material=mat.Value();
			ObjectDescriptor object{this->staging.mesh,this->staging.material,this->owner,{}};
			object.layer=(part==ChunkSurface::Terrain || part==ChunkSurface::TerrainGrass)?Scene::RenderLayer::Terrain:Scene::RenderLayer::Infrastructure;
			if (material.mode==Scene::MaterialMode::Transparent) object.layer=Scene::RenderLayer::Transparent;
			if (material.mode==Scene::MaterialMode::Cutout) object.layer=Scene::RenderLayer::CutoutVegetation;
			objects.push_back(object);
		}
		const auto applied=slot->registry.Apply(snapshot,objects,{},revision); if (!applied) return applied;
		if (slot->assets.mesh) {
			const auto retired=this->retirement.Retire(progress.Value().submitted,[backend=&this->backend,assets=slot->assets]() mutable { return GpuChunkRecord::DestroyAssets(*backend,assets); });
			if (!retired) return retired;
		}
		slot->assets=this->staging; this->staging={}; slot->revision=revision; this->valid=true; return Status::Ok();
	}
	Backend::Status SetSurfaceMaterial(ChunkSurface part,const Snapshot::WorldSnapshot &snapshot,uint64_t revision,const Scene::MaterialDescriptor &material)
	{
		using namespace Backend;
		const auto admitted=this->Admit(); if (!admitted) return admitted; auto *slot=this->Slot(part);
		if (!slot || !slot->assets.mesh || !revision || !snapshot.revision || snapshot.schema_version!=Snapshot::SchemaVersion || revision<slot->revision || !Scene::ValidateMaterialDescriptor(material)) return Failure(ErrorCategory::InvalidData,"invalid material-only surface update");
		if (snapshot.revision<slot->registry.Revision()) return Failure(ErrorCategory::InvalidData,"stale material-only surface snapshot");
		if (revision==slot->revision) return Status::Ok();
		if (this->retirement.Pending()>=256) return Failure(ErrorCategory::Unsupported,"GPU retirement backpressure");
		const auto progress=this->backend.Fence()->Progress(); if (!progress) return progress.GetError(); if (progress.Value().completed>progress.Value().submitted) return Failure(ErrorCategory::Internal,"invalid GPU frame progress");
		this->valid=false; const auto created=this->backend.Materials()->Create(material); if (!created) return created.GetError(); this->staging.material=created.Value();
		ObjectDescriptor object{slot->assets.mesh,this->staging.material,this->owner,{}}; object.layer=(part==ChunkSurface::Terrain || part==ChunkSurface::TerrainGrass)?Scene::RenderLayer::Terrain:Scene::RenderLayer::Infrastructure;
		if (material.mode==Scene::MaterialMode::Transparent) object.layer=Scene::RenderLayer::Transparent; if (material.mode==Scene::MaterialMode::Cutout) object.layer=Scene::RenderLayer::CutoutVegetation;
		const auto applied=slot->registry.Apply(snapshot,{&object,1},{},revision); if (!applied) return applied;
		const auto retired=this->retirement.Retire(progress.Value().submitted,[backend=&this->backend,assets=Assets{{},slot->assets.material}]() mutable { return GpuChunkRecord::DestroyAssets(*backend,assets); }); if (!retired) return retired;
		slot->assets.material=this->staging.material; this->staging={}; slot->revision=revision; this->valid=true; return Status::Ok();
	}
	Backend::Status SetInstances(const Snapshot::WorldSnapshot &snapshot,uint64_t revision,const Scene::InstanceBatchKey &key,std::span<const Scene::InstanceDescriptor> data,size_t ordinal=0)
	{
		using namespace Backend;
		const auto admitted=this->Admit(); if (!admitted) return admitted;
		if (ordinal>=this->instance_capacity || !revision || !snapshot.revision || snapshot.schema_version!=Snapshot::SchemaVersion || revision<this->instance_revision[ordinal]) return Failure(ErrorCategory::InvalidData,"invalid GPU instance revision/scope");
		if(ordinal && !this->extra_instances[ordinal-1])this->extra_instances[ordinal-1]=std::make_unique<Scene::SceneRegistry>(this->backend);
		auto &registry=ordinal?*this->extra_instances[ordinal-1]:this->instances;
		if (snapshot.revision<registry.Revision()) return Failure(ErrorCategory::InvalidData,"stale GPU instance snapshot");
		if (revision==this->instance_revision[ordinal]) return Status::Ok();
		std::vector<Scene::RegistryInstance> prepared;
		if (!data.empty()) {
			const auto mesh=this->backend.Meshes()->Info(key.mesh); const auto material=this->backend.Materials()->Info(key.material);
			if (!mesh || !material || !Scene::BuildInstanceBatch(key,data) || key.cast_shadows!=material.Value().descriptor.cast_shadows || key.receive_shadows!=material.Value().descriptor.receive_shadows) return Failure(ErrorCategory::InvalidData,"invalid borrowed GPU instance assets/data");
			for (const auto &instance:data) prepared.push_back({key,instance});
		}
		this->valid=false;
		// The native batches keep one buffer per frame in flight and wait for the last use before they are destroyed.
		const auto applied=registry.Apply(snapshot,{},prepared,revision); if (!applied) return applied;
		this->instance_revision[ordinal]=revision; this->has_instances[ordinal]=!data.empty(); this->valid=true; return Status::Ok();
	}
	std::optional<GpuSurfaceInfo> Surface(ChunkSurface part) const
	{
		if (!this->Admit()) return {};
		const auto *slot=this->Slot(part); if (!slot || !slot->assets.mesh) return {};
		const auto binding=slot->registry.Find(this->owner); if (!binding) return {};
		return GpuSurfaceInfo{slot->revision,slot->assets.mesh,slot->assets.material,binding->object};
	}
	Backend::InstanceHandle InstanceFor(RenderObjectKey key,size_t ordinal=0) const
	{
		if (!this->Admit() || ordinal>=this->instance_capacity || (ordinal && !this->extra_instances[ordinal-1])) return {};
		const auto &registry=ordinal?*this->extra_instances[ordinal-1]:this->instances;
		const auto binding=registry.Find(key); return binding?binding->batch:Backend::InstanceHandle{};
	}
	Backend::Status Clear()
	{
		const auto admitted=this->thread.Admit("clear GPU chunk"); if (!admitted) return admitted;
		if (this->backend.State()!=Backend::LifecycleState::Ready) return Backend::Failure(Backend::ErrorCategory::Internal,"GPU chunk clear requires Ready");
		this->valid=false; const auto drained=this->retirement.DrainIdle(); if (!drained) return drained.GetError();
		for (auto *registry:{&this->terrain.registry,&this->infrastructure.registry,&this->water.registry,&this->terrain_grass.registry,&this->instances}) { const auto status=registry->Clear(); if (!status) return status; }
		for(auto &registry:this->extra_instances)if(registry) {const auto status=registry->Clear(); if(!status)return status; registry.reset();}
		for (auto *assets:{&this->staging,&this->terrain.assets,&this->infrastructure.assets,&this->water.assets,&this->terrain_grass.assets}) { const auto status=DestroyAssets(this->backend,*assets); if (!status) return status; }
		this->terrain.revision=this->infrastructure.revision=this->water.revision=this->terrain_grass.revision=0; this->instance_revision={}; this->has_instances={}; this->valid=true; return Backend::Status::Ok();
	}
private:
	Backend::IRenderBackend &backend;
	Scene::ResourceRetirement &retirement;
	RenderObjectKey owner;
	size_t instance_capacity;
	Backend::RenderThreadGuard thread;
	struct Assets { Backend::MeshHandle mesh; Backend::MaterialHandle material; };
	struct SurfaceSlot {
		explicit SurfaceSlot(Backend::IRenderBackend &backend) : registry(backend) {}
		Scene::SceneRegistry registry;
		Assets assets;
		uint64_t revision=0;
	};
	SurfaceSlot terrain,infrastructure,water,terrain_grass;
	Scene::SceneRegistry instances;
	std::array<std::unique_ptr<Scene::SceneRegistry>,MAX_INSTANCES-1> extra_instances;
	Assets staging;
	std::array<uint64_t,MAX_INSTANCES> instance_revision{};
	std::array<bool,MAX_INSTANCES> has_instances{};
	bool valid=true;
	SurfaceSlot *Slot(ChunkSurface part) { return part==ChunkSurface::Terrain?&this->terrain:part==ChunkSurface::Infrastructure?&this->infrastructure:part==ChunkSurface::Water?&this->water:part==ChunkSurface::TerrainGrass?&this->terrain_grass:nullptr; }
	const SurfaceSlot *Slot(ChunkSurface part) const { return part==ChunkSurface::Terrain?&this->terrain:part==ChunkSurface::Infrastructure?&this->infrastructure:part==ChunkSurface::Water?&this->water:part==ChunkSurface::TerrainGrass?&this->terrain_grass:nullptr; }
	Backend::Status Admit() const
	{
		const auto admitted=this->thread.Admit("GPU chunk record"); if (!admitted) return admitted;
		if (!this->valid || this->backend.State()!=Backend::LifecycleState::Ready) return Backend::Failure(Backend::ErrorCategory::Internal,"GPU chunk requires Ready and valid state");
		if (!this->backend.Meshes() || !this->backend.Materials() || !this->backend.Objects() || !this->backend.Instances() || !this->backend.Fence()) return Backend::Failure(Backend::ErrorCategory::Unsupported,"GPU chunk primitives/fence unavailable");
		return Backend::Status::Ok();
	}
	static Backend::Status DestroyAssets(Backend::IRenderBackend &backend,Assets &assets)
	{
		if (assets.material) { const auto status=backend.Materials()->Destroy(assets.material); if (!status) return status; assets.material={}; }
		if (assets.mesh) { const auto status=backend.Meshes()->Destroy(assets.mesh); if (!status) return status; assets.mesh={}; }
		return Backend::Status::Ok();
	}
};
}
#endif
