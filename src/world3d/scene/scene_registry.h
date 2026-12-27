/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_SCENE_SCENE_REGISTRY_H
#define WORLD3D_SCENE_SCENE_REGISTRY_H
#include "../backend/object_resources.h"
#include "../backend/instance_resources.h"
#include "../snapshot/snapshot_exchange.h"
#include <map>
namespace World3D::Scene {
struct RegistryInstance { InstanceBatchKey batch; InstanceDescriptor instance; };
struct RegistryBinding { Backend::ObjectHandle object; Backend::InstanceHandle batch; };
class SceneRegistry {
public:
	explicit SceneRegistry(Backend::IRenderBackend &backend) : backend(backend) { this->thread.Claim(); }
	SceneRegistry(const SceneRegistry &) = delete;
	SceneRegistry &operator=(const SceneRegistry &) = delete;
	~SceneRegistry() { this->Clear(); }
	/** Default0 requires newer source; nonzero allows newer preparation on the same source. */
	Backend::Status Apply(const Snapshot::WorldSnapshot &snapshot,std::span<const Backend::ObjectDescriptor> objects,std::span<const RegistryInstance> instances,uint64_t prepared_revision=0)
	{
		using namespace Backend;
		const auto admitted=this->Admit(); if (!admitted) return admitted;
		if (!this->valid) return Failure(ErrorCategory::Internal,"registry requires Clear after submission failure");
		if (!snapshot.revision || snapshot.revision<this->revision || (snapshot.revision==this->revision && (!prepared_revision || prepared_revision<=this->prepared_revision))) return Failure(ErrorCategory::InvalidData,"stale scene revision");
		std::map<RenderObjectKey,Backend::ObjectDescriptor> desired_objects;
		std::map<InstanceBatchKey,std::vector<InstanceDescriptor>> desired_batches;
		std::set<RenderObjectKey> keys;
		for (const auto &object:objects) {
			const auto mesh=this->backend.Meshes()->Info(object.mesh); const auto material=this->backend.Materials()->Info(object.material);
			if (!object.key.IsValid() || !keys.insert(object.key).second || !mesh || !material || object.layer>RenderLayer::Selection || !BuildRenderBounds(mesh.Value().bounds,object.transform)) return Failure(ErrorCategory::InvalidData,"invalid registry object");
			desired_objects.emplace(object.key,object);
		}
		for (const auto &record:instances) {
			const auto &key=record.batch; const auto material=this->backend.Materials()->Info(key.material);
			if (!keys.insert(record.instance.object_id).second || !this->backend.Meshes()->Info(key.mesh) || !material || key.cast_shadows!=material.Value().descriptor.cast_shadows || key.receive_shadows!=material.Value().descriptor.receive_shadows) return Failure(ErrorCategory::InvalidData,"invalid registry instance assets or identity");
			desired_batches[key].push_back(record.instance);
		}
		std::map<InstanceBatchKey,InstanceBatch> packed;
		for (auto &[key,data]:desired_batches) {
			std::sort(data.begin(),data.end(),[](const auto &a,const auto &b) { return a.object_id<b.object_id; });
			auto batch=BuildInstanceBatch(key,data); if (!batch) return Failure(ErrorCategory::InvalidData,"invalid registry batch");
			packed.emplace(key,std::move(*batch));
		}
		/* A native failure requires Clear/recovery; no stale bindings are exposed. */
		this->valid=false;
		for (const auto &[key,descriptor]:desired_objects) {
			auto found=this->objects.find(key);
			if (found!=this->objects.end() && SameBinding(found->second.descriptor,descriptor)) {
				if (BuildObjectMatrix(found->second.descriptor.transform)->values!=BuildObjectMatrix(descriptor.transform)->values) {
					const auto status=this->backend.Objects()->Update(found->second.handle,descriptor); if (!status) return status;
					found->second.descriptor=descriptor;
				}
			} else {
				const auto handle=this->backend.Objects()->Create(descriptor); if (!handle) return handle.GetError();
				if (found!=this->objects.end()) {
					const auto status=this->backend.Objects()->Destroy(found->second.handle);
					if (!status) { this->pending.push_back(handle.Value()); return status; }
				}
				this->objects[key]={handle.Value(),descriptor};
			}
		}
		for (const auto &[key,batch]:packed) {
			auto found=this->batches.find(key);
			if (found==this->batches.end()) {
				const auto handle=this->backend.Instances()->Create(key,desired_batches.at(key)); if (!handle) return handle.GetError();
				this->batches.emplace(key,BatchEntry{handle.Value(),batch});
			} else if (!SameInstances(found->second.batch.instances,batch.instances)) {
				const auto status=this->backend.Instances()->Update(found->second.handle,desired_batches.at(key)); if (!status) return status;
				found->second.batch=batch;
			}
		}
		for (auto it=this->objects.begin();it!=this->objects.end();) {
			if (desired_objects.contains(it->first)) { ++it; continue; }
			const auto status=this->backend.Objects()->Destroy(it->second.handle); if (!status) return status;
			it=this->objects.erase(it);
		}
		for (auto it=this->batches.begin();it!=this->batches.end();) {
			if (desired_batches.contains(it->first)) { ++it; continue; }
			const auto status=this->backend.Instances()->Destroy(it->second.handle); if (!status) return status;
			it=this->batches.erase(it);
		}
		this->bindings.clear();
		for (const auto &[key,entry]:this->objects) this->bindings.emplace(key,RegistryBinding{entry.handle,{}});
		for (const auto &record:instances) this->bindings.emplace(record.instance.object_id,RegistryBinding{{},this->batches.at(record.batch).handle});
		this->revision=snapshot.revision; this->prepared_revision=prepared_revision; this->valid=true; return Status::Ok();
	}
	std::optional<RegistryBinding> Find(RenderObjectKey key) const
	{
		if (!this->valid || !this->thread.Admit("registry lookup")) return {};
		const auto found=this->bindings.find(key); return found==this->bindings.end() ? std::nullopt : std::optional(found->second);
	}
	size_t Size() const { return this->valid ? this->bindings.size() : 0; }
	uint64_t Revision() const { return this->revision; }
	Backend::Status Clear()
	{
		const auto admitted=this->Admit(); if (!admitted) return admitted;
		this->valid=false;
		while (!this->pending.empty()) { const auto status=this->backend.Objects()->Destroy(this->pending.back()); if (!status) return status; this->pending.pop_back(); }
		while (!this->objects.empty()) { const auto status=this->backend.Objects()->Destroy(this->objects.begin()->second.handle); if (!status) return status; this->objects.erase(this->objects.begin()); }
		while (!this->batches.empty()) { const auto status=this->backend.Instances()->Destroy(this->batches.begin()->second.handle); if (!status) return status; this->batches.erase(this->batches.begin()); }
		this->bindings.clear(); this->revision=this->prepared_revision=0; this->valid=true; return Backend::Status::Ok();
	}
private:
	friend Backend::Result<std::string> DumpScene(const SceneRegistry &);
	struct ObjectEntry { Backend::ObjectHandle handle; Backend::ObjectDescriptor descriptor; };
	struct BatchEntry { Backend::InstanceHandle handle; InstanceBatch batch; };
	Backend::IRenderBackend &backend;
	Backend::RenderThreadGuard thread;
	std::map<RenderObjectKey,ObjectEntry> objects;
	std::map<InstanceBatchKey,BatchEntry> batches;
	std::map<RenderObjectKey,RegistryBinding> bindings;
	std::vector<Backend::ObjectHandle> pending;
	uint64_t revision=0,prepared_revision=0;
	bool valid=true;
	Backend::Status Admit() const
	{
		const auto admitted=this->thread.Admit("scene registry"); if (!admitted) return admitted;
		if (this->backend.State()!=Backend::LifecycleState::Ready) return Backend::Failure(Backend::ErrorCategory::Internal,"registry requires Ready backend");
		if (!this->backend.Objects() || !this->backend.Instances() || !this->backend.Meshes() || !this->backend.Materials()) return Backend::Failure(Backend::ErrorCategory::Unsupported,"registry resource APIs unavailable");
		return Backend::Status::Ok();
	}
	static bool SameBinding(const Backend::ObjectDescriptor &a,const Backend::ObjectDescriptor &b) { return a.mesh==b.mesh && a.material==b.material && a.key==b.key && a.layer==b.layer; }
	static bool SameInstances(const std::vector<PackedInstance> &a,const std::vector<PackedInstance> &b)
	{
		return a.size()==b.size() && std::equal(a.begin(),a.end(),b.begin(),[](const auto &x,const auto &y) { return x.transform==y.transform && x.colour==y.colour && x.company_colour==y.company_colour && x.object_id==y.object_id; });
	}
};
}
#endif
