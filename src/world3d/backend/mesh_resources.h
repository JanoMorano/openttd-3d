/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file mesh_resources.h Generation-checked mesh ownership at the backend seam. */
#ifndef WORLD3D_BACKEND_MESH_RESOURCES_H
#define WORLD3D_BACKEND_MESH_RESOURCES_H
#include "backend.h"
#include "handles.h"
#include "thread_guard.h"
#include "../scene/mesh_descriptor.h"
#include <algorithm>
#include <memory>

namespace World3D::Backend {

struct MeshInfo {
	size_t vertices = 0, indices = 0;
	uint32_t vertex_stride = 0;
	Scene::IndexWidth index_width = Scene::IndexWidth::Bits16;
	bool dynamic = false;
	Bounds3 bounds{};
};

inline MeshInfo DescribeMesh(const Scene::MeshDescriptor &mesh, bool dynamic)
{
	/* Metal HLMS needs a float2 UV channel; company weight is (weight,0). */
	return {mesh.positions.size(), mesh.indices.size(), mesh.tangents.empty() ? 56u : 72u, Scene::GetIndexWidth(mesh), dynamic, mesh.bounds};
}

/** Native tokens are never returned to callers of MeshResources. */
class IMeshStorage {
public:
	virtual ~IMeshStorage() = default;
	virtual Result<uint64_t> CreateNativeMesh(const Scene::MeshDescriptor &, bool) = 0;
	virtual Status UpdateNativeMesh(uint64_t, const Scene::MeshDescriptor &) = 0;
	virtual Status DestroyNativeMesh(uint64_t) = 0;
	virtual Result<MeshInfo> NativeMeshInfo(uint64_t) = 0;
};

class MeshResources {
public:
	MeshResources(LifecycleGuard &lifecycle, RenderThreadGuard &thread, IMeshStorage *storage, bool record_only = false) : lifecycle(lifecycle), thread(thread), storage(storage), record_only(record_only) {}
	MeshResources(const MeshResources &) = delete;
	MeshResources &operator=(const MeshResources &) = delete;
	Result<MeshHandle> Create(const Scene::MeshDescriptor &mesh, bool dynamic)
	{
		const Status admitted = this->Admit();
		if (!admitted) return admitted.GetError();
		if (!Scene::ValidateMeshDescriptor(mesh)) return Error(ErrorCategory::InvalidData, "invalid mesh descriptor");
		uint64_t token = 0;
		if (!this->record_only) {
			if (this->storage == nullptr) return Error(ErrorCategory::Unsupported, "native mesh storage unavailable");
			const auto created = this->storage->CreateNativeMesh(mesh, dynamic);
			if (!created) return created.GetError();
			token = created.Value();
		}
		Entry entry{token,DescribeMesh(mesh,dynamic),false};
		if (this->record_only) entry.recorded=std::make_shared<const Scene::MeshDescriptor>(mesh);
		const MeshHandle handle = this->table.Create(std::move(entry));
		this->live.push_back(handle);
		return handle;
	}

	Status Update(MeshHandle handle, const Scene::MeshDescriptor &mesh)
	{
		const Status admitted = this->Admit();
		if (!admitted) return admitted;
		Entry *entry = this->table.Get(handle);
		if (entry == nullptr || entry->named || !Scene::ValidateMeshDescriptor(mesh)) return Failure(ErrorCategory::InvalidData, "stale mesh handle or invalid descriptor");
		const MeshInfo next = DescribeMesh(mesh, true);
		if (!entry->info.dynamic || next.vertices != entry->info.vertices || next.indices != entry->info.indices || next.vertex_stride != entry->info.vertex_stride || next.index_width != entry->info.index_width) return Failure(ErrorCategory::Unsupported, "immutable mesh or changed dynamic layout");
		if (!this->record_only) {
			const Status updated = this->storage->UpdateNativeMesh(entry->token, mesh);
			if (!updated) return updated;
		}
		if (this->record_only) entry->recorded=std::make_shared<const Scene::MeshDescriptor>(mesh);
		entry->info = next;
		return Status::Ok();
	}

	Status Destroy(MeshHandle handle)
	{
		const Status admitted = this->Admit();
		if (!admitted) return admitted;
		return this->Remove(handle);
	}

	Result<MeshInfo> Info(MeshHandle handle)
	{
		const Status admitted = this->Admit();
		if (!admitted) return admitted.GetError();
		const Entry *entry = this->table.Get(handle);
		if (entry == nullptr || entry->named) return Error(ErrorCategory::InvalidData, "stale or named diagnostic mesh handle");
		return this->record_only ? Result<MeshInfo>(entry->info) : this->storage->NativeMeshInfo(entry->token);
	}

	size_t LiveCount() const { return this->table.LiveCount(); }
	Result<std::shared_ptr<const Scene::MeshDescriptor>> RecordedDescriptor(MeshHandle handle) const
	{
		const auto admitted=this->Admit(); if (!admitted) return admitted.GetError();
		const auto *entry=this->table.Get(handle); if (!entry || entry->named) return Error(ErrorCategory::InvalidData,"stale or named recorded mesh");
		if (!entry->recorded) return Error(ErrorCategory::Unsupported,"CPU geometry is recorded only by Null backend");
		return entry->recorded;
	}
	/** Render-owner submission seam; never a simulation-facing identifier. */
	Result<uint64_t> NativeTokenForSubmission(MeshHandle handle) const
	{
		const auto admitted = this->Admit(); if (!admitted) return admitted.GetError();
		const auto *entry = this->table.Get(handle);
		if (!entry || entry->named) return Error(ErrorCategory::InvalidData,"stale or named mesh");
		return entry->token;
	}

	/** Owner-only teardown before native device destruction; preserve generations. */
	void ReleaseAll()
	{
		if (!this->thread.Admit("release all meshes")) return;
		for (MeshHandle handle : this->live) {
			const Entry *entry = this->table.Get(handle);
			if (entry != nullptr && !entry->named && !this->record_only) this->storage->DestroyNativeMesh(entry->token);
			this->table.Destroy(handle);
		}
		this->live.clear();
	}

	void InvalidateForResize()
	{
		if (!this->thread.Admit("resize mesh resources")) return;
		const auto handles = this->live;
		for (MeshHandle handle : handles) {
			const Entry *entry = this->table.Get(handle);
			if (entry != nullptr && !entry->named) this->Remove(handle);
		}
	}
private:
	friend class NullRenderBackend;
	/** Compatibility for the existing Null recorder; caller admits/logs the call. */
	MeshHandle CreateNamed()
	{
		const auto handle = this->table.Create(Entry{0, {}, true});
		this->live.push_back(handle);
		return handle;
	}
	Status DestroyNamed(MeshHandle handle) { return this->Remove(handle); }

	LifecycleGuard &lifecycle;
	RenderThreadGuard &thread;
	IMeshStorage *storage;
	bool record_only;
	struct Entry { uint64_t token; MeshInfo info; bool named; std::shared_ptr<const Scene::MeshDescriptor> recorded{}; };
	ResourceTable<ResourceKind::Mesh, Entry> table;
	std::vector<MeshHandle> live;

	Status Admit() const
	{
		const Status on_thread = this->thread.Admit("mesh resource");
		if (!on_thread) return on_thread;
		if (this->lifecycle.State() != LifecycleState::Ready) return Failure(ErrorCategory::Internal, "mesh resource call requires Ready state");
		return Status::Ok();
	}

	Status Remove(MeshHandle handle)
	{
		const Entry *entry = this->table.Get(handle);
		if (entry == nullptr) return Failure(ErrorCategory::InvalidData, "stale mesh handle");
		if (!entry->named && !this->record_only) {
			const Status destroyed = this->storage->DestroyNativeMesh(entry->token);
			if (!destroyed) return destroyed;
		}
		this->table.Destroy(handle);
		std::erase(this->live, handle);
		return Status::Ok();
	}
};
}
#endif /* WORLD3D_BACKEND_MESH_RESOURCES_H */
