/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file material_resources.h Shared immutable materials with independent reference handles. */
#ifndef WORLD3D_BACKEND_MATERIAL_RESOURCES_H
#define WORLD3D_BACKEND_MATERIAL_RESOURCES_H
#include "backend.h"
#include "thread_guard.h"
#include "texture_resources.h"
#include "../scene/material_descriptor.h"
#include <algorithm>

namespace World3D::Backend {
enum class MaterialQueue : uint8_t { Opaque, Transparent };
struct MaterialInfo {
	Scene::MaterialDescriptor descriptor;
	MaterialQueue queue = MaterialQueue::Opaque;
};
class IMaterialStorage {
public:
	virtual ~IMaterialStorage() = default;
	virtual Result<uint64_t> CreateNativeMaterial(const Scene::MaterialDescriptor &) = 0;
	virtual Result<uint64_t> CreateNativeTexturedMaterial(const Scene::MaterialDescriptor &, uint64_t) { return Error(ErrorCategory::Unsupported, "native textured material storage unavailable"); }
	virtual Result<uint64_t> CreateNativeIndexedMaterial(const Scene::MaterialDescriptor &, uint64_t, uint64_t) { return Error(ErrorCategory::Unsupported, "native indexed material storage unavailable"); }
	virtual Status DestroyNativeMaterial(uint64_t) = 0;
};
class MaterialResources {
public:
	MaterialResources(LifecycleGuard &lifecycle, RenderThreadGuard &thread, IMaterialStorage *storage, bool record_only = false, TextureResources *textures = nullptr) : lifecycle(lifecycle), thread(thread), storage(storage), record_only(record_only), textures(textures) {}
	MaterialResources(const MaterialResources &) = delete;
	MaterialResources &operator=(const MaterialResources &) = delete;
	/** Read-only admission for coordinated uploads; allocation still owns pinning and native storage. */
	Status Validate(const Scene::MaterialDescriptor &descriptor) const
	{
		const auto admitted = this->Admit(); if (!admitted) return admitted;
		if (!Scene::ValidateMaterialDescriptor(descriptor)) return Failure(ErrorCategory::InvalidData, "invalid material descriptor");
		if (!descriptor.texture) return Status::Ok();
		if (!this->textures) return Failure(ErrorCategory::InvalidData, "material has no texture owner");
		const auto texture = this->textures->Layout(descriptor.texture); if (!texture) return texture.GetError();
		if (descriptor.palette_texture) {
			const auto palette = this->textures->Layout(descriptor.palette_texture); if (!palette) return palette.GetError();
			if (texture.Value().format == Scene::TextureFormat::RGBA8_sRGB || palette.Value().format != Scene::TextureFormat::RGBA8_sRGB || palette.Value().width != 256 || palette.Value().height != 1) return Failure(ErrorCategory::InvalidData, "indexed material requires R8 indices or a BC3 picture and a 256x1 sRGB palette");
		}
		return Status::Ok();
	}
	Result<MaterialHandle> Create(const Scene::MaterialDescriptor &descriptor)
	{
		const auto admitted = this->Admit();
		if (!admitted) return admitted.GetError();
		auto resource = this->Acquire(descriptor);
		if (!resource) return resource.GetError();
		const auto handle = this->table.Create(resource.Value());
		this->live.push_back(handle);
		return handle;
	}
	Status Update(MaterialHandle handle, const Scene::MaterialDescriptor &descriptor)
	{
		const auto admitted = this->Admit();
		if (!admitted) return admitted;
		auto *entry = this->table.Get(handle);
		if (entry == nullptr || !*entry) return Failure(ErrorCategory::InvalidData, "stale or named material");
		auto next = this->Acquire(descriptor);
		if (!next) return next.GetError();
		const auto released = this->Release(*entry);
		if (!released) {
			/* A failed rollback still owns its GPU resource, but no caller reference. */
			if (!this->Release(next.Value())) next.Value()->references = 0;
			return released;
		}
		*entry = next.Value();
		return Status::Ok();
	}
	Status Destroy(MaterialHandle handle)
	{
		const auto admitted = this->Admit();
		return admitted ? this->Remove(handle) : admitted;
	}
	Result<MaterialInfo> Info(MaterialHandle handle) const
	{
		const auto admitted = this->Admit();
		if (!admitted) return admitted.GetError();
		const auto *entry = this->table.Get(handle);
		if (entry == nullptr || !*entry) return Error(ErrorCategory::InvalidData, "stale or named material");
		return MaterialInfo{(*entry)->descriptor, (*entry)->descriptor.mode == Scene::MaterialMode::Transparent ? MaterialQueue::Transparent : MaterialQueue::Opaque};
	}
	size_t LiveCount() const { return this->table.LiveCount(); }
	/** Render-owner submission seam; caller still uses typed material handles. */
	Result<uint64_t> NativeTokenForSubmission(MaterialHandle handle) const
	{
		const auto admitted = this->Admit(); if (!admitted) return admitted.GetError();
		const auto *entry = this->table.Get(handle);
		if (!entry || !*entry) return Error(ErrorCategory::InvalidData,"stale or named material");
		return (*entry)->token;
	}
	size_t UniqueCount() const { return this->pool.size(); }
	/** Owner calls after native device destruction; only CPU references remain. */
	void InvalidateAfterDeviceTeardown()
	{
		if (!this->thread.Admit("invalidate destroyed material device")) return;
		for (const auto &resource : this->pool) this->UnpinTextures(resource->descriptor);
		for (auto handle : this->live) this->table.Destroy(handle);
		this->live.clear(); this->pool.clear();
	}
	void ReleaseAll()
	{
		if (!this->thread.Admit("release all materials")) return;
		for (auto it = this->pool.begin(); it != this->pool.end();) {
			auto *resource = it->get();
			if (!this->record_only && !this->storage->DestroyNativeMaterial(resource->token)) { ++it; continue; }
			this->UnpinTextures(resource->descriptor);
			this->DropHandles(resource);
			it = this->pool.erase(it);
		}
		this->DropHandles(nullptr); // Named Null resources have no native storage.
	}
	void InvalidateForResize()
	{
		if (!this->thread.Admit("resize material resources")) return;
		const auto handles = this->live;
		for (auto handle : handles) if (*this->table.Get(handle)) this->Remove(handle);
	}
private:
	friend class NullRenderBackend;
	MaterialHandle CreateNamed()
	{
		const auto handle = this->table.Create(nullptr);
		this->live.push_back(handle);
		return handle;
	}
	Status DestroyNamed(MaterialHandle handle) { return this->Remove(handle); }
	struct Resource { Scene::MaterialDescriptor descriptor; uint64_t token; size_t references; };
	LifecycleGuard &lifecycle;
	RenderThreadGuard &thread;
	IMaterialStorage *storage;
	bool record_only;
	TextureResources *textures;
	ResourceTable<ResourceKind::Material, Resource *> table;
	std::vector<MaterialHandle> live;
	std::vector<std::unique_ptr<Resource>> pool;
	Status Admit() const
	{
		const auto admitted = this->thread.Admit("material resource");
		if (!admitted) return admitted;
		return this->lifecycle.State() == LifecycleState::Ready ? Status::Ok() : Failure(ErrorCategory::Internal, "material resource requires Ready state");
	}
	static bool Equal(const Scene::MaterialDescriptor &a, const Scene::MaterialDescriptor &b)
	{
		return a.mode == b.mode && a.base_colour == b.base_colour && a.texture == b.texture && a.palette_texture == b.palette_texture && a.roughness == b.roughness && a.metalness == b.metalness && a.alpha_cutoff == b.alpha_cutoff && a.double_sided == b.double_sided && a.cast_shadows == b.cast_shadows && a.receive_shadows == b.receive_shadows && a.own_light == b.own_light &&
			a.sky_cloud == b.sky_cloud && a.cloud_shadow == b.cloud_shadow && a.water_shine == b.water_shine;
	}
	Result<Resource *> Acquire(const Scene::MaterialDescriptor &descriptor)
	{
		const auto valid = this->Validate(descriptor); if (!valid) return valid.GetError();
		uint64_t texture_token = 0, palette_token = 0;
		if (descriptor.texture) {
			if (!this->textures) return Error(ErrorCategory::InvalidData, "material has no texture owner");
			const auto pinned = this->textures->PinNative(descriptor.texture);
			if (!pinned) return pinned.GetError();
			texture_token = pinned.Value();
		}
		if (descriptor.palette_texture) {
			const auto pinned = this->textures->PinNative(descriptor.palette_texture);
			if (!pinned) {
				this->textures->Unpin(descriptor.texture);
				return pinned.GetError();
			}
			palette_token = pinned.Value();
		}
		for (auto &resource : this->pool) if (Equal(resource->descriptor, descriptor)) {
			this->UnpinTextures(descriptor);
			++resource->references;
			return resource.get();
		}
		uint64_t token = 0;
		if (!this->record_only) {
			if (!this->storage) {
				this->UnpinTextures(descriptor);
				return Error(ErrorCategory::Unsupported, "native material storage unavailable");
			}
			auto created = descriptor.palette_texture ? this->storage->CreateNativeIndexedMaterial(descriptor, texture_token, palette_token) : descriptor.texture ? this->storage->CreateNativeTexturedMaterial(descriptor, texture_token) : this->storage->CreateNativeMaterial(descriptor);
			if (!created) {
				this->UnpinTextures(descriptor);
				return created.GetError();
			}
			token = created.Value();
		}
		this->pool.push_back(std::make_unique<Resource>(Resource{descriptor, token, 1}));
		return this->pool.back().get();
	}
	Status Release(Resource *resource)
	{
		if (!resource) return Status::Ok();
		if (resource->references > 1) { --resource->references; return Status::Ok(); }
		if (!this->record_only) {
			const auto destroyed = this->storage->DestroyNativeMaterial(resource->token);
			if (!destroyed) return destroyed;
		}
		this->UnpinTextures(resource->descriptor);
		std::erase_if(this->pool, [resource](const auto &candidate) { return candidate.get() == resource; });
		return Status::Ok();
	}
	void UnpinTextures(const Scene::MaterialDescriptor &descriptor)
	{
		if (descriptor.texture) this->textures->Unpin(descriptor.texture);
		if (descriptor.palette_texture) this->textures->Unpin(descriptor.palette_texture);
	}
	void DropHandles(Resource *resource)
	{
		for (auto it = this->live.begin(); it != this->live.end();) {
			const auto *entry = this->table.Get(*it);
			if (entry && *entry == resource) { this->table.Destroy(*it); it = this->live.erase(it); }
			else ++it;
		}
	}
	Status Remove(MaterialHandle handle)
	{
		auto *entry = this->table.Get(handle);
		if (!entry) return Failure(ErrorCategory::InvalidData, "stale material handle");
		const auto released = this->Release(*entry);
		if (!released) return released;
		this->table.Destroy(handle); std::erase(this->live, handle);
		return Status::Ok();
	}
};
}
#endif /* WORLD3D_BACKEND_MATERIAL_RESOURCES_H */
