/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file texture_resources.h Owned texture uploads and retained native bindings. */
#ifndef WORLD3D_BACKEND_TEXTURE_RESOURCES_H
#define WORLD3D_BACKEND_TEXTURE_RESOURCES_H
#include "backend.h"
#include "handles.h"
#include "thread_guard.h"
#include "../scene/texture_descriptor.h"
#include <atomic>
#include <limits>
#include <optional>
#include <utility>

namespace World3D::Backend {
struct TextureInfo {
	Scene::TextureDescriptor descriptor;
	bool dynamic = false;
	size_t native_pins = 0;
};
struct TextureLayout {
	uint32_t width,height;
	Scene::TextureFormat format;
};
class ITextureStorage {
public:
	virtual ~ITextureStorage() = default;
	virtual Result<uint64_t> CreateNativeTexture(const Scene::TextureDescriptor &, bool) = 0;
	virtual Status UpdateNativeTexture(uint64_t, const Scene::TextureDescriptor &) = 0;
	virtual Status DestroyNativeTexture(uint64_t) = 0;
};

class TextureResources {
public:
	TextureResources(LifecycleGuard &lifecycle, RenderThreadGuard &thread, ITextureStorage *storage, bool record_only = false) : lifecycle(lifecycle), thread(thread), storage(storage), record_only(record_only) {}
	TextureResources(const TextureResources &) = delete;
	TextureResources &operator=(const TextureResources &) = delete;
	Result<TextureHandle> Create(const Scene::TextureDescriptor &descriptor, bool dynamic)
	{
		const auto admitted = this->AdmitReady(); if (!admitted) return admitted.GetError();
		if (!Scene::ValidateTextureDescriptor(descriptor)) return Error(ErrorCategory::InvalidData, "invalid tight texture descriptor");
		const auto generation = this->ReserveGeneration(); if (!generation) return generation.GetError();
		/* A 32-bit picture is large and never read back, so only its layout stays here. */
		const bool large = descriptor.format == Scene::TextureFormat::BC3_sRGB;
		if (large && dynamic) return Error(ErrorCategory::Unsupported, "a compressed texture cannot change");
		Scene::TextureDescriptor owned = large ? Scene::TextureDescriptor{descriptor.width, descriptor.height, descriptor.format, {}, descriptor.steps} : descriptor;
		uint64_t token = 0;
		if (!this->record_only) {
			if (!this->storage) return Error(ErrorCategory::Unsupported, "native texture storage unavailable");
			auto created = this->storage->CreateNativeTexture(descriptor, dynamic); if (!created) return created.GetError();
			token = created.Value();
		}
		return this->Publish({{std::move(owned), dynamic, 0}, token, false}, generation.Value());
	}
	Status Update(TextureHandle handle, const Scene::TextureDescriptor &descriptor)
	{
		const auto admitted = this->AdmitReady(); if (!admitted) return admitted;
		auto *entry = this->Find(handle);
		if (!entry || entry->named || !Scene::ValidateTextureDescriptor(descriptor)) return Failure(ErrorCategory::InvalidData, "stale texture or invalid descriptor");
		const auto &previous = entry->info.descriptor;
		if (!entry->info.dynamic || descriptor.width != previous.width || descriptor.height != previous.height || descriptor.format != previous.format || descriptor.bytes.size() != previous.bytes.size()) return Failure(ErrorCategory::Unsupported, "immutable texture or changed dynamic layout");
		Scene::TextureDescriptor owned = descriptor;
		if (!this->record_only) {
			const auto updated = this->storage->UpdateNativeTexture(entry->token, owned); if (!updated) return updated;
		}
		entry->info.descriptor = std::move(owned);
		return Status::Ok();
	}
	Result<TextureInfo> Info(TextureHandle handle) const
	{
		const auto admitted = this->AdmitReady(); if (!admitted) return admitted.GetError();
		const auto *entry = this->Find(handle);
		if (!entry || entry->named) return Error(ErrorCategory::InvalidData, "stale or named texture");
		return entry->info;
	}
	Result<TextureLayout> Layout(TextureHandle handle) const
	{
		const auto admitted = this->AdmitReady(); if (!admitted) return admitted.GetError();
		const auto *entry = this->Find(handle);
		if (!entry || entry->named) return Error(ErrorCategory::InvalidData, "stale or named texture");
		const auto &descriptor = entry->info.descriptor;
		return TextureLayout{descriptor.width, descriptor.height, descriptor.format};
	}
	Status Destroy(TextureHandle handle)
	{
		const auto admitted = this->AdmitReady(); if (!admitted) return admitted;
		const auto *entry = this->Find(handle);
		if (!entry || entry->named) return Failure(ErrorCategory::InvalidData, "stale or named texture");
		return this->Remove(handle);
	}
	Result<uint64_t> PinNative(TextureHandle handle)
	{
		const auto admitted = this->AdmitReady(); if (!admitted) return admitted.GetError();
		auto *entry = this->Find(handle);
		if (!entry || entry->named || entry->info.native_pins == std::numeric_limits<size_t>::max()) return Error(ErrorCategory::InvalidData, "stale, named or exhausted texture binding");
		++entry->info.native_pins;
		return entry->token;
	}
	/** CPU ownership cleanup remains legal while presentation is suspended/lost. */
	Status Unpin(TextureHandle handle)
	{
		const auto admitted = this->thread.Admit("unpin texture"); if (!admitted) return admitted;
		auto *entry = this->Find(handle);
		if (!entry || entry->named || entry->info.native_pins == 0) return Failure(ErrorCategory::InvalidData, "stale or unpinned texture");
		--entry->info.native_pins;
		return Status::Ok();
	}
	size_t LiveCount() const { return this->live_count; }
	Status ReleaseAll() { return this->Cleanup(false); }
	Status InvalidateForResize() { return this->Cleanup(true); }
	/** Owner calls only after native device destruction; never touches storage. */
	void InvalidateAfterDeviceTeardown()
	{
		if (!this->thread.Admit("invalidate destroyed texture device")) return;
		this->free_slots.clear();
		for (uint32_t i = 0; i < this->slots.size(); ++i) {
			this->slots[i] = {};
			this->free_slots.push_back(i);
		}
		this->live_count = 0;
	}
private:
	friend class NullRenderBackend;
	struct Entry { TextureInfo info; uint64_t token; bool named; };
	struct Slot { TextureHandle handle; std::optional<Entry> entry; };
	LifecycleGuard &lifecycle;
	RenderThreadGuard &thread;
	ITextureStorage *storage;
	bool record_only;
	std::vector<Slot> slots;
	std::vector<uint32_t> free_slots;
	size_t live_count = 0;
	inline static std::atomic<uint64_t> next_generation{1};

	Status AdmitReady() const
	{
		const auto admitted = this->thread.Admit("texture resource"); if (!admitted) return admitted;
		return this->lifecycle.State() == LifecycleState::Ready ? Status::Ok() : Failure(ErrorCategory::Internal, "texture resource requires Ready state");
	}
	Status AdmitNamed() const
	{
		const auto admitted = this->thread.Admit("named texture resource"); if (!admitted) return admitted;
		const auto state = this->lifecycle.State();
		return state == LifecycleState::Ready || state == LifecycleState::InFrame || state == LifecycleState::Suspended ? Status::Ok() : Failure(ErrorCategory::Internal, "named texture requires a live device");
	}
	Result<uint32_t> ReserveGeneration() const
	{
		if (this->free_slots.empty() && this->slots.size() >= std::numeric_limits<uint32_t>::max()) return Error(ErrorCategory::Internal, "texture slots exhausted");
		auto next = next_generation.load(std::memory_order_relaxed);
		while (next <= std::numeric_limits<uint32_t>::max()) {
			if (next_generation.compare_exchange_weak(next, next + 1, std::memory_order_relaxed)) return static_cast<uint32_t>(next);
		}
		return Error(ErrorCategory::Internal, "texture generation tickets exhausted");
	}
	TextureHandle Publish(Entry entry, uint32_t generation)
	{
		uint32_t index;
		if (this->free_slots.empty()) { index = static_cast<uint32_t>(this->slots.size()); this->slots.push_back({}); }
		else { index = this->free_slots.back(); this->free_slots.pop_back(); }
		const auto handle = TextureHandle::FromValue((static_cast<uint64_t>(generation) << 32) | (static_cast<uint64_t>(index) + 1));
		this->slots[index] = {handle, std::move(entry)};
		++this->live_count;
		return handle;
	}
	const Entry *Find(TextureHandle handle) const
	{
		if (!handle || handle.Index() >= this->slots.size()) return nullptr;
		const auto &slot = this->slots[handle.Index()];
		return slot.handle == handle && slot.entry ? &*slot.entry : nullptr;
	}
	Entry *Find(TextureHandle handle) { return const_cast<Entry *>(std::as_const(*this).Find(handle)); }
	Status Remove(TextureHandle handle)
	{
		auto *entry = this->Find(handle); if (!entry) return Failure(ErrorCategory::InvalidData, "stale texture handle");
		if (entry->info.native_pins != 0) return Failure(ErrorCategory::InvalidData, "texture is retained by a native material");
		if (!entry->named && !this->record_only) {
			const auto destroyed = this->storage->DestroyNativeTexture(entry->token); if (!destroyed) return destroyed;
		}
		this->slots[handle.Index()].entry.reset();
		this->free_slots.push_back(handle.Index());
		--this->live_count;
		return Status::Ok();
	}
	Status Cleanup(bool preserve_named)
	{
		const auto admitted = this->thread.Admit("texture cleanup"); if (!admitted) return admitted;
		const auto state = this->lifecycle.State();
		if (state != LifecycleState::Ready && state != LifecycleState::Suspended) return Failure(ErrorCategory::Internal, "texture cleanup requires Ready or Suspended state");
		Status result;
		for (const auto &slot : this->slots) {
			if (!slot.entry || (preserve_named && slot.entry->named)) continue;
			const auto removed = this->Remove(slot.handle);
			if (!removed && result) result = removed;
		}
		return result;
	}
	Result<TextureHandle> CreateNamed()
	{
		const auto admitted = this->AdmitNamed(); if (!admitted) return admitted.GetError();
		const auto generation = this->ReserveGeneration(); if (!generation) return generation.GetError();
		return this->Publish({{}, 0, true}, generation.Value());
	}
	Status DestroyNamed(TextureHandle handle)
	{
		const auto admitted = this->AdmitNamed(); if (!admitted) return admitted;
		const auto *entry = this->Find(handle);
		if (!entry || !entry->named) return Failure(ErrorCategory::InvalidData, "stale or uploaded named texture");
		return this->Remove(handle);
	}
};
}
#endif /* WORLD3D_BACKEND_TEXTURE_RESOURCES_H */
