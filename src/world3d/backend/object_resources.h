/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_BACKEND_OBJECT_RESOURCES_H
#define WORLD3D_BACKEND_OBJECT_RESOURCES_H
#include "mesh_resources.h"
#include "material_resources.h"
#include "../scene/instance_batch_key.h"
#include "../scene/render_transform.h"
#include "../snapshot/object_key.h"
namespace World3D::Backend {
struct ObjectDescriptor {
	MeshHandle mesh;
	MaterialHandle material;
	RenderObjectKey key;
	Scene::RenderTransform transform;
	Scene::RenderLayer layer = Scene::RenderLayer::OpaqueObjects;
};
class IObjectStorage {
public:
	virtual ~IObjectStorage() = default;
	virtual Result<uint64_t> CreateNativeObject(uint64_t, uint64_t, const ObjectDescriptor &) = 0;
	virtual Status UpdateNativeObject(uint64_t, const ObjectDescriptor &) = 0;
	virtual Status DestroyNativeObject(uint64_t) = 0;
};
class ObjectResources {
public:
	ObjectResources(LifecycleGuard &lifecycle, RenderThreadGuard &thread, MeshResources &meshes, MaterialResources &materials, IObjectStorage *storage, bool record_only=false) : lifecycle(lifecycle), thread(thread), meshes(meshes), materials(materials), storage(storage), record_only(record_only) {}
	ObjectResources(const ObjectResources &) = delete;
	ObjectResources &operator=(const ObjectResources &) = delete;
	Result<ObjectHandle> Create(const ObjectDescriptor &descriptor)
	{
		const auto admitted=this->Admit(); if (!admitted) return admitted.GetError();
		const auto resources=this->Validate(descriptor); if (!resources) return resources.GetError();
		uint64_t token=0;
		if (!this->record_only) {
			if (!this->storage) return Error(ErrorCategory::Unsupported,"native object storage unavailable");
			const auto created=this->storage->CreateNativeObject(resources.Value()[0],resources.Value()[1],descriptor);
			if (!created) return created.GetError(); token=created.Value();
		}
		const auto handle=this->table.Create({token,descriptor,this->live.size()}); this->live.push_back(handle); return handle;
	}
	Status Update(ObjectHandle handle, const ObjectDescriptor &descriptor)
	{
		const auto admitted=this->Admit(); if (!admitted) return admitted;
		auto *entry=this->table.Get(handle); if (!entry) return Failure(ErrorCategory::InvalidData,"stale object");
		const auto &old=entry->descriptor;
		if (old.mesh!=descriptor.mesh || old.material!=descriptor.material || old.key!=descriptor.key || old.layer!=descriptor.layer) return Failure(ErrorCategory::InvalidData,"object binding is immutable");
		const auto resources=this->Validate(descriptor); if (!resources) return resources.GetError();
		if (!this->record_only) { const auto status=this->storage->UpdateNativeObject(entry->token,descriptor); if (!status) return status; }
		entry->descriptor=descriptor; return Status::Ok();
	}
	Status Destroy(ObjectHandle handle) { const auto admitted=this->Admit(); return admitted ? this->Remove(handle) : admitted; }
	Result<ObjectDescriptor> Info(ObjectHandle handle) const
	{
		const auto admitted=this->Admit(); if (!admitted) return admitted.GetError();
		const auto *entry=this->table.Get(handle); if (!entry) return Error(ErrorCategory::InvalidData,"stale object");
		return entry->descriptor;
	}
	size_t LiveCount() const { return this->table.LiveCount(); }
	void ReleaseAll()
	{
		if (!this->thread.Admit("release objects")) return;
		const auto handles=this->live; for (auto handle:handles) this->Remove(handle);
	}
private:
	struct Entry { uint64_t token; ObjectDescriptor descriptor; size_t live_index; };
	LifecycleGuard &lifecycle;
	RenderThreadGuard &thread;
	MeshResources &meshes;
	MaterialResources &materials;
	IObjectStorage *storage;
	bool record_only;
	ResourceTable<ResourceKind::Object,Entry> table;
	std::vector<ObjectHandle> live;
	Status Admit() const
	{
		const auto admitted=this->thread.Admit("object resource"); if (!admitted) return admitted;
		return this->lifecycle.State()==LifecycleState::Ready ? Status::Ok() : Failure(ErrorCategory::Internal,"object resource requires Ready state");
	}
	Result<std::array<uint64_t,2>> Validate(const ObjectDescriptor &descriptor) const
	{
		if (!descriptor.key.IsValid() || descriptor.layer>Scene::RenderLayer::Selection || !Scene::BuildObjectMatrix(descriptor.transform)) return Error(ErrorCategory::InvalidData,"invalid object descriptor");
		const auto mesh=this->meshes.NativeTokenForSubmission(descriptor.mesh); if (!mesh) return mesh.GetError();
		const auto material=this->materials.NativeTokenForSubmission(descriptor.material); if (!material) return material.GetError();
		const auto info=this->meshes.Info(descriptor.mesh); if (!info) return info.GetError();
		if (!Scene::BuildRenderBounds(info.Value().bounds,descriptor.transform)) return Error(ErrorCategory::InvalidData,"object bounds overflow");
		return std::array<uint64_t,2>{mesh.Value(),material.Value()};
	}
	Status Remove(ObjectHandle handle)
	{
		const auto *entry=this->table.Get(handle); if (!entry) return Failure(ErrorCategory::InvalidData,"stale object");
		if (!this->record_only) { const auto status=this->storage->DestroyNativeObject(entry->token); if (!status) return status; }
		// The private live list has no ordering contract. Keep removal constant-time
		// even when a scene releases millions of objects in creation order.
		const auto index=entry->live_index;
		this->live[index]=this->live.back();
		this->table.Get(this->live[index])->live_index=index;
		this->live.pop_back();
		this->table.Destroy(handle); return Status::Ok();
	}
};
}
#endif
