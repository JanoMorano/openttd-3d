/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file instance_batch_key.h Complete immutable render-state batching identity. */

#ifndef WORLD3D_SCENE_INSTANCE_BATCH_KEY_H
#define WORLD3D_SCENE_INSTANCE_BATCH_KEY_H

#include "../backend/handles.h"
#include <compare>
#include <tuple>

namespace World3D::Scene {

/** Shared layer vocabulary; W08-010 owns the draw/sort policy. */
enum class RenderLayer : uint8_t { Terrain, Infrastructure, OpaqueObjects, CutoutVegetation, Transparent, Effects, Selection };

/** Transforms,colours and company parameters belong to each instance,not this key. */
struct InstanceBatchKey {
	Backend::MeshHandle mesh;
	Backend::MaterialHandle material;
	RenderLayer layer = RenderLayer::OpaqueObjects;
	bool cast_shadows = true;
	bool receive_shadows = true;
	uint8_t lod = 0;

	bool operator==(const InstanceBatchKey &) const = default;
	std::strong_ordering operator<=>(const InstanceBatchKey &other) const
	{
		return std::tuple{this->mesh.Value(), this->material.Value(), this->layer, this->cast_shadows, this->receive_shadows, this->lod} <=>
			std::tuple{other.mesh.Value(), other.material.Value(), other.layer, other.cast_shadows, other.receive_shadows, other.lod};
	}
};

} // namespace World3D::Scene

#endif /* WORLD3D_SCENE_INSTANCE_BATCH_KEY_H */
