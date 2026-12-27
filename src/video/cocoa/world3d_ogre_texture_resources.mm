/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "world3d_ogre_texture_resources.h"
#include "OgreRoot.h"
#include "OgreRenderSystem.h"
#include "OgreTextureGpu.h"
#include "OgreTextureGpuManager.h"
#include "OgreStagingTexture.h"
#include "OgreTextureBox.h"
#include "Vao/OgreVaoManager.h"
#include <algorithm>
#include <atomic>
#include <cstring>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>

using namespace World3D::Backend;
using namespace World3D::Scene;
namespace {
std::atomic<uint64_t> next_texture_token{1};
Result<uint64_t> ReserveToken()
{
	auto next = next_texture_token.load(std::memory_order_relaxed);
	while (next < std::numeric_limits<uint64_t>::max()) {
		if (next_texture_token.compare_exchange_weak(next, next + 1, std::memory_order_relaxed)) return next;
	}
	return Error(ErrorCategory::Internal, "native texture tokens exhausted");
}
Ogre::PixelFormatGpu Format(TextureFormat format)
{
	if (format == TextureFormat::BC3_sRGB) return Ogre::PFG_BC3_UNORM_SRGB;
	return format == TextureFormat::RGBA8_sRGB ? Ogre::PFG_RGBA8_UNORM_SRGB : Ogre::PFG_R8_UNORM;
}
/* Same manual-texture staging lifetime as the existing compositor GUI upload. */
struct StagingLease {
	Ogre::TextureGpuManager *textures;
	Ogre::StagingTexture *staging;
	bool mapped = false;
	StagingLease(Ogre::TextureGpuManager *textures, Ogre::StagingTexture *staging) : textures(textures), staging(staging) {}
	~StagingLease()
	{
		if (!this->staging) return;
		try {
			if (this->mapped) this->staging->stopMapRegion();
			this->textures->removeStagingTexture(this->staging);
		} catch (...) {}
	}
	Ogre::TextureBox Map(uint32_t width, uint32_t height, Ogre::PixelFormatGpu format)
	{
		this->staging->startMapRegion(); this->mapped = true;
		return this->staging->mapRegion(width, height, 1u, 1u, format);
	}
	void Upload(const Ogre::TextureBox &source, Ogre::TextureGpu *texture, const Ogre::TextureBox &destination, Ogre::uint8 step = 0)
	{
		this->staging->stopMapRegion(); this->mapped = false;
		this->staging->upload(source, texture, step, nullptr, &destination, true);
	}
};
void Upload(Ogre::TextureGpuManager &textures, Ogre::TextureGpu *texture, const TextureDescriptor &descriptor)
{
	const auto format = Format(descriptor.format);
	if (descriptor.format == TextureFormat::BC3_sRGB) {
		const uint8_t *from = descriptor.bytes.data();
		for (uint32_t step = 0; step < descriptor.steps; ++step) {
			const uint32_t width = descriptor.width >> step, height = descriptor.height >> step;
			for (uint32_t y = 0; y < height; y += 1024) { // In strips, so that the largest picture needs no second copy.
				const uint32_t rows = std::min(1024u, height - y);
				StagingLease staging(&textures, textures.getStagingTexture(width, rows, 1u, 1u, format));
				const auto box = staging.Map(width, rows, format);
				if (!box.data) throw std::runtime_error("native texture staging map is empty");
				for (uint32_t row = 0; row < rows / 4; ++row, from += size_t(width) * 4) std::memcpy(static_cast<uint8_t *>(box.data) + size_t(row) * box.bytesPerRow, from, size_t(width) * 4);
				auto destination = box;
				destination.x = 0; destination.y = y; destination.z = 0; destination.sliceStart = 0;
				staging.Upload(box, texture, destination, Ogre::uint8(step));
			}
		}
		return;
	}
	StagingLease staging(&textures, textures.getStagingTexture(descriptor.width, descriptor.height, 1u, 1u, format));
	const auto box = staging.Map(descriptor.width, descriptor.height, format);
	const size_t row_bytes = size_t(descriptor.width) * (descriptor.format == TextureFormat::RGBA8_sRGB ? 4 : 1);
	if (!box.data) throw std::runtime_error("native texture staging map is empty");
	for (uint32_t y = 0; y < descriptor.height; ++y) std::memcpy(box.at(0, y, 0u), descriptor.bytes.data() + size_t(y) * row_bytes, row_bytes);
	auto destination = box;
	destination.x = 0; destination.y = 0; destination.z = 0; destination.sliceStart = 0;
	staging.Upload(box, texture, destination);
}
}

struct World3DOgreTextureResources::Impl {
	struct Entry {
		Ogre::TextureGpu *texture = nullptr;
		uint32_t width, height;
		TextureFormat format;
		bool dynamic, published = false;
	};
	Ogre::Root &root;
	RenderThreadGuard thread;
	std::map<uint64_t, Entry> entries;
	explicit Impl(Ogre::Root &root) : root(root) { this->thread.Claim(); }
	void Destroy(Ogre::TextureGpu *texture)
	{
		if (!texture) return;
		auto *renderer = this->root.getRenderSystem();
		renderer->getVaoManager()->waitForTailFrameToFinish();
		renderer->getTextureGpuManager()->destroyTexture(texture);
	}
};

World3DOgreTextureResources::World3DOgreTextureResources(Ogre::Root &root) : impl(std::make_unique<Impl>(root)) {}
World3DOgreTextureResources::~World3DOgreTextureResources() { this->Clear(); }
Result<uint64_t> World3DOgreTextureResources::CreateNativeTexture(const TextureDescriptor &descriptor, bool dynamic)
{
	const auto admitted = this->impl->thread.Admit("native texture create"); if (!admitted) return admitted.GetError();
	if (!ValidateTextureDescriptor(descriptor)) return Error(ErrorCategory::InvalidData, "invalid native texture descriptor");
	const auto token = ReserveToken(); if (!token) return token.GetError();
	try {
		auto *textures = this->impl->root.getRenderSystem()->getTextureGpuManager();
		auto &entry = this->impl->entries.emplace(token.Value(), Impl::Entry{nullptr, descriptor.width, descriptor.height, descriptor.format, dynamic, false}).first->second;
		entry.texture = textures->createTexture("World3DTexture" + std::to_string(token.Value()), Ogre::GpuPageOutStrategy::Discard, Ogre::TextureFlags::ManualTexture, Ogre::TextureTypes::Type2D);
		entry.texture->setResolution(descriptor.width, descriptor.height);
		entry.texture->setNumMipmaps(static_cast<Ogre::uint8>(descriptor.steps));
		entry.texture->setPixelFormat(Format(descriptor.format));
		entry.texture->_transitionTo(Ogre::GpuResidency::Resident, static_cast<Ogre::uint8 *>(nullptr));
		entry.texture->_setNextResidencyStatus(Ogre::GpuResidency::Resident);
		Upload(*textures, entry.texture, descriptor);
		entry.published = true;
		return token.Value();
	} catch (const std::exception &e) {
		const auto found = this->impl->entries.find(token.Value());
		if (found != this->impl->entries.end()) {
			try { this->impl->Destroy(found->second.texture); this->impl->entries.erase(found); }
			catch (...) { /* Partial native allocation remains owned for Clear retry. */ }
		}
		return Error(ErrorCategory::Internal, e.what());
	}
}
Status World3DOgreTextureResources::UpdateNativeTexture(uint64_t token, const TextureDescriptor &descriptor)
{
	const auto admitted = this->impl->thread.Admit("native texture update"); if (!admitted) return admitted;
	if (!ValidateTextureDescriptor(descriptor)) return Failure(ErrorCategory::InvalidData, "invalid native texture descriptor");
	const auto found = this->impl->entries.find(token);
	if (found == this->impl->entries.end() || !found->second.published) return Failure(ErrorCategory::InvalidData, "stale native texture token");
	const auto &entry = found->second;
	if (!entry.dynamic || entry.width != descriptor.width || entry.height != descriptor.height || entry.format != descriptor.format) return Failure(ErrorCategory::Unsupported, "immutable native texture or changed layout");
	try {
		auto *renderer = this->impl->root.getRenderSystem();
		renderer->getVaoManager()->waitForTailFrameToFinish();
		Upload(*renderer->getTextureGpuManager(), entry.texture, descriptor);
		return Status::Ok();
	} catch (const std::exception &e) { return Failure(ErrorCategory::Internal, e.what()); }
}
Status World3DOgreTextureResources::DestroyNativeTexture(uint64_t token)
{
	const auto admitted = this->impl->thread.Admit("native texture destroy"); if (!admitted) return admitted;
	const auto found = this->impl->entries.find(token);
	if (found == this->impl->entries.end() || !found->second.published) return Failure(ErrorCategory::InvalidData, "stale native texture token");
	try {
		this->impl->Destroy(found->second.texture);
		this->impl->entries.erase(found);
		return Status::Ok();
	} catch (const std::exception &e) { return Failure(ErrorCategory::Internal, e.what()); }
}
Ogre::TextureGpu *World3DOgreTextureResources::FindNativeTexture(uint64_t token) const
{
	if (!this->impl->thread.Admit("native texture lookup")) return nullptr;
	const auto found = this->impl->entries.find(token);
	return found != this->impl->entries.end() && found->second.published ? found->second.texture : nullptr;
}
size_t World3DOgreTextureResources::LiveCount() const { return this->impl->entries.size(); }
Status World3DOgreTextureResources::Clear()
{
	const auto admitted = this->impl->thread.Admit("clear native textures"); if (!admitted) return admitted;
	Status result;
	for (auto it = this->impl->entries.begin(); it != this->impl->entries.end();) {
		try { this->impl->Destroy(it->second.texture); it = this->impl->entries.erase(it); }
		catch (const std::exception &e) { if (result) result = Failure(ErrorCategory::Internal, e.what()); ++it; }
	}
	return result;
}
