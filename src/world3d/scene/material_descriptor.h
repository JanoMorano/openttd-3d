/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file material_descriptor.h Neutral immutable-material values,not GPU ownership. */

#ifndef WORLD3D_SCENE_MATERIAL_DESCRIPTOR_H
#define WORLD3D_SCENE_MATERIAL_DESCRIPTOR_H

#include "../backend/handles.h"
#include <array>
#include <cmath>

namespace World3D::Scene {

enum class MaterialMode : uint8_t { Opaque, Cutout, Transparent, Emissive };

/** Texture lifetime is managed by the renderer; company colour is a runtime slot. */
struct MaterialDescriptor {
	MaterialMode mode = MaterialMode::Opaque;
	std::array<float, 4> base_colour{1, 1, 1, 1}; ///< Linear RGBA modulation.
	Backend::TextureHandle texture; ///< Zero means no base texture.
	float roughness = 0.5f;
	float metalness = 0;
	float alpha_cutoff = 0.5f;
	bool double_sided = false;
	bool cast_shadows = true;
	bool receive_shadows = true;
	bool sky_cloud = false;    ///< Fades away in front of the camera.
	bool cloud_shadow = false; ///< The clouds of the sky darken it.
	bool water_shine = false;  ///< Its water reflects the sky and the sun.
	bool own_light = false; ///< A transparent material shows its colours as they are, without sun and shade.
	Backend::TextureHandle palette_texture; ///< Zero preserves the existing base-texture path.
};

inline bool ValidateMaterialDescriptor(const MaterialDescriptor &material)
{
	if (material.palette_texture && !material.texture) return false;
	switch (material.mode) {
		case MaterialMode::Opaque: case MaterialMode::Cutout:
		case MaterialMode::Transparent: case MaterialMode::Emissive: break;
		default: return false;
	}
	const auto normalized = [](float value) { return std::isfinite(value) && value >= 0 && value <= 1; };
	for (float value : material.base_colour) if (!normalized(value)) return false;
	return normalized(material.roughness) && normalized(material.metalness) && normalized(material.alpha_cutoff);
}

} // namespace World3D::Scene

#endif /* WORLD3D_SCENE_MATERIAL_DESCRIPTOR_H */
