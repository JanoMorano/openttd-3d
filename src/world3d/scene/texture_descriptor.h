/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file texture_descriptor.h Tight owned texture bytes, independent of native GPU storage. */
#ifndef WORLD3D_SCENE_TEXTURE_DESCRIPTOR_H
#define WORLD3D_SCENE_TEXTURE_DESCRIPTOR_H
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace World3D::Scene {
/** BC3 textures hold what a texel is in their alpha, see tools/world3d/hires_paint.py. */
enum class TextureFormat : uint8_t { RGBA8_sRGB, R8_UNorm, BC3_sRGB };
struct TextureDescriptor {
	uint32_t width = 0, height = 0;
	TextureFormat format = TextureFormat::RGBA8_sRGB;
	std::vector<uint8_t> bytes;
	uint32_t steps = 1; ///< Only BC3 has more than one: each is half as large and follows the previous one.
};
/** Bytes of a BC3 texture with whole blocks in every step, or nothing. */
inline std::size_t CompressedTextureBytes(uint32_t width, uint32_t height, uint32_t steps)
{
	std::size_t total = 0;
	if (width > 16384 || height > 16384 || steps == 0 || steps > 13) return 0;
	for (uint32_t step = 0; step < steps; ++step, width /= 2, height /= 2) {
		if (width == 0 || height == 0 || width % 4 != 0 || height % 4 != 0) return 0;
		total += std::size_t(width) * height;
	}
	return total;
}


inline bool ValidateTextureDescriptor(const TextureDescriptor &texture)
{
	std::size_t channels;
	if (texture.format == TextureFormat::BC3_sRGB) return !texture.bytes.empty() && texture.bytes.size() == CompressedTextureBytes(texture.width, texture.height, texture.steps);
	if (texture.steps != 1) return false;
	switch (texture.format) {
		case TextureFormat::RGBA8_sRGB: channels = 4; break;
		case TextureFormat::R8_UNorm: channels = 1; break;
		default: return false;
	}
	if (texture.width == 0 || texture.height == 0) return false;
	if (texture.width > std::numeric_limits<std::size_t>::max() / texture.height) return false;
	const std::size_t pixels = static_cast<std::size_t>(texture.width) * texture.height;
	return pixels <= std::numeric_limits<std::size_t>::max() / channels && texture.bytes.size() == pixels * channels;
}
}
#endif /* WORLD3D_SCENE_TEXTURE_DESCRIPTOR_H */
