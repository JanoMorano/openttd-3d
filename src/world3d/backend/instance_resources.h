/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_BACKEND_INSTANCE_RESOURCES_H
#define WORLD3D_BACKEND_INSTANCE_RESOURCES_H
#include "mesh_resources.h"
#include "material_resources.h"
#include "../scene/instance_batch.h"

namespace World3D::Backend {
class IInstanceStorage {
public:
	virtual ~IInstanceStorage() = default;
	virtual Result<uint64_t> CreateNativeInstances(uint64_t mesh, uint64_t material, const Scene::InstanceBatch &) = 0;
	virtual Status UpdateNativeInstances(uint64_t token, const Scene::InstanceBatch &) = 0;
	virtual Status DestroyNativeInstances(uint64_t token) = 0;
};
class InstanceResources {
public:
	InstanceResources(LifecycleGuard &lifecycle, RenderThreadGuard &thread, MeshResources &meshes, MaterialResources &materials, IInstanceStorage *storage, bool record_only = false) : lifecycle(lifecycle), thread(thread), meshes(meshes), materials(materials), storage(storage), record_only(record_only) {}
	InstanceResources(const InstanceResources &) = delete;
	InstanceResources &operator=(const InstanceResources &) = delete;
	Result<InstanceHandle> Create(const Scene::InstanceBatchKey &key, std::span<const Scene::InstanceDescriptor> input)
	{
		const auto admitted = this->Admit(); if (!admitted) return admitted.GetError();
		auto batch = Scene::BuildInstanceBatch(key,input);
		if (!batch) return Error(ErrorCategory::InvalidData,"invalid instance batch");
		const auto resources = this->Resources(key); if (!resources) return resources.GetError();
		uint64_t token = 0;
		if (!this->record_only) {
			if (!this->storage) return Error(ErrorCategory::Unsupported,"native instance storage unavailable");
			const auto created = this->storage->CreateNativeInstances(resources.Value()[0],resources.Value()[1],*batch);
			if (!created) return created.GetError();
			token = created.Value();
		}
		const auto handle = this->table.Create(Entry{token,std::move(*batch),false});
		this->live.push_back(handle); return handle;
	}
	Status Update(InstanceHandle handle, std::span<const Scene::InstanceDescriptor> input)
	{
		const auto admitted = this->Admit(); if (!admitted) return admitted;
		auto *entry = this->table.Get(handle);
		if (!entry || entry->named) return Failure(ErrorCategory::InvalidData,"stale or named instance batch");
		auto batch = Scene::BuildInstanceBatch(entry->batch.key,input);
		if (!batch) return Failure(ErrorCategory::InvalidData,"invalid instance batch");
		const auto resources = this->Resources(entry->batch.key); if (!resources) return resources.GetError();
		if (!this->record_only) {
			const auto updated = this->storage->UpdateNativeInstances(entry->token,*batch); if (!updated) return updated;
		}
		entry->batch = std::move(*batch); return Status::Ok();
	}
	Status Destroy(InstanceHandle handle)
	{
		const auto admitted = this->Admit(); return admitted ? this->Remove(handle) : admitted;
	}
	Result<Scene::InstanceBatch> Info(InstanceHandle handle) const
	{
		const auto admitted = this->Admit(); if (!admitted) return admitted.GetError();
		const auto *entry = this->table.Get(handle);
		if (!entry || entry->named) return Error(ErrorCategory::InvalidData,"stale or named instance batch");
		return entry->batch;
	}
	size_t LiveCount() const { return this->table.LiveCount(); }
	void ReleaseAll()
	{
		if (!this->thread.Admit("release instance batches")) return;
		for (auto handle : this->live) {
			const auto *entry = this->table.Get(handle);
			if (entry && !entry->named && !this->record_only) this->storage->DestroyNativeInstances(entry->token);
			this->table.Destroy(handle);
		}
		this->live.clear();
	}
	void InvalidateForResize()
	{
		if (!this->thread.Admit("resize instance batches")) return;
		const auto handles = this->live;
		for (auto handle : handles) if (!this->table.Get(handle)->named) this->Remove(handle);
	}
private:
	friend class NullRenderBackend;
	InstanceHandle CreateNamed()
	{
		const auto handle = this->table.Create(Entry{0,{},true}); this->live.push_back(handle); return handle;
	}
	Status DestroyNamed(InstanceHandle handle) { return this->Remove(handle); }
	struct Entry { uint64_t token; Scene::InstanceBatch batch; bool named; };
	LifecycleGuard &lifecycle;
	RenderThreadGuard &thread;
	MeshResources &meshes;
	MaterialResources &materials;
	IInstanceStorage *storage;
	bool record_only;
	ResourceTable<ResourceKind::Instance, Entry> table;
	std::vector<InstanceHandle> live;
	Status Admit() const
	{
		const auto admitted = this->thread.Admit("instance resource"); if (!admitted) return admitted;
		return this->lifecycle.State() == LifecycleState::Ready ? Status::Ok() : Failure(ErrorCategory::Internal,"instance resource requires Ready state");
	}
	Result<std::array<uint64_t,2>> Resources(const Scene::InstanceBatchKey &key) const
	{
		const auto mesh = this->meshes.NativeTokenForSubmission(key.mesh); if (!mesh) return mesh.GetError();
		const auto material = this->materials.NativeTokenForSubmission(key.material); if (!material) return material.GetError();
		const auto info = this->materials.Info(key.material); if (!info) return info.GetError();
		if (key.cast_shadows != info.Value().descriptor.cast_shadows || key.receive_shadows != info.Value().descriptor.receive_shadows) return Error(ErrorCategory::InvalidData,"batch shadow flags differ from its material");
		return std::array<uint64_t,2>{mesh.Value(),material.Value()};
	}
	Status Remove(InstanceHandle handle)
	{
		const auto *entry = this->table.Get(handle);
		if (!entry) return Failure(ErrorCategory::InvalidData,"stale instance batch");
		if (!entry->named && !this->record_only) { const auto destroyed = this->storage->DestroyNativeInstances(entry->token); if (!destroyed) return destroyed; }
		this->table.Destroy(handle); std::erase(this->live,handle); return Status::Ok();
	}
};
}
#endif /* WORLD3D_BACKEND_INSTANCE_RESOURCES_H */
