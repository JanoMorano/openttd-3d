/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_TEXTURE_BRIDGE_CODEC_H
#define WORLD3D_TEXTURE_BRIDGE_CODEC_H
#include "world3d_candidate_bridge_api.h"
#include "../../world3d/backend/result.h"
#include "../../world3d/scene/texture_descriptor.h"
#include <cstring>
#include <limits>

/** Borrowed bytes remain valid until the synchronous bridge call returns. */
inline W3DBridgeTextureDescriptor World3DTextureToWire(const World3D::Scene::TextureDescriptor &descriptor, uint64_t generation)
{
	return {sizeof(W3DBridgeTextureDescriptor), 1u, generation, descriptor.width, descriptor.height,
		static_cast<uint32_t>(descriptor.format), descriptor.steps - 1u, static_cast<uint64_t>(descriptor.bytes.size()),
		static_cast<uint64_t>(reinterpret_cast<uintptr_t>(descriptor.bytes.data()))};
}

/** Valid same-process borrowed storage is copied only after metadata admission. */
inline World3D::Backend::Result<World3D::Scene::TextureDescriptor> World3DCopyTextureFromWire(const W3DBridgeTextureDescriptor &wire, uint64_t current_generation)
{
	using namespace World3D;
	if (wire.size != sizeof(wire) || wire.version != 1 || (wire.format != 2 && wire.reserved != 0) ||
			current_generation == 0 || wire.generation != current_generation || wire.format > 2 ||
			wire.width == 0 || wire.height == 0 || wire.pixels == 0) {
		return Backend::Error(Backend::ErrorCategory::InvalidData, "texture wire metadata rejected");
	}
	const bool compressed = wire.format == 2;
	const size_t channels = wire.format == 0 ? 4 : 1;
	if (wire.width > std::numeric_limits<size_t>::max() / wire.height) return Backend::Error(Backend::ErrorCategory::InvalidData, "texture wire dimensions overflow");
	const size_t pixels = static_cast<size_t>(wire.width) * wire.height;
	if (pixels > std::numeric_limits<size_t>::max() / channels) return Backend::Error(Backend::ErrorCategory::InvalidData, "texture wire bytes overflow");
	const size_t count = compressed ? Scene::CompressedTextureBytes(wire.width, wire.height, wire.reserved + 1u) : pixels * channels;
	if (count == 0 || wire.byte_count != count || wire.pixels > std::numeric_limits<uintptr_t>::max() || count > std::numeric_limits<uintptr_t>::max() - wire.pixels) {
		return Backend::Error(Backend::ErrorCategory::InvalidData, "texture wire byte count or pointer span rejected");
	}
	Scene::TextureDescriptor descriptor{wire.width, wire.height, static_cast<Scene::TextureFormat>(wire.format), std::vector<uint8_t>(count), compressed ? wire.reserved + 1u : 1u};
	std::memcpy(descriptor.bytes.data(), reinterpret_cast<const void *>(static_cast<uintptr_t>(wire.pixels)), count);
	return descriptor;
}
#endif /* WORLD3D_TEXTURE_BRIDGE_CODEC_H */
