/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file world3d_light_groups.h Visibility flags that tell the shadow map and the mirror image what an object is. */
#ifndef WORLD3D_LIGHT_GROUPS_H
#define WORLD3D_LIGHT_GROUPS_H
#include "../../world3d/scene/instance_batch_key.h"
#include "../../world3d/snapshot/object_key.h"
enum World3DLightGroup : uint32_t {
	W3D_GROUP_ANY = 0xFF, ///< Every object has these.
	W3D_GROUP_BUILDING = 1u << 8,
	W3D_GROUP_VEHICLE = 1u << 9,
	W3D_GROUP_SCENERY = 1u << 10, ///< Trees, fences, bridges, masts, signals.
	W3D_GROUP_MIRRORED = 1u << 11, ///< Everything solid, the ground too.
};
/** Foundations and depots are named after their tile and count as buildings. Transparent things cast nothing. */
inline uint32_t World3DLightGroups(World3D::RenderObjectCategory category, World3D::Scene::RenderLayer layer)
{
	using World3D::RenderObjectCategory;
	using World3D::Scene::RenderLayer;
	switch (layer) {
		case RenderLayer::Terrain: return W3D_GROUP_ANY | W3D_GROUP_MIRRORED;
		case RenderLayer::Infrastructure:
		case RenderLayer::CutoutVegetation: return W3D_GROUP_ANY | W3D_GROUP_MIRRORED | W3D_GROUP_SCENERY;
		case RenderLayer::OpaqueObjects:
			if (category == RenderObjectCategory::Effect) return W3D_GROUP_ANY;
			return W3D_GROUP_ANY | W3D_GROUP_MIRRORED | (category == RenderObjectCategory::Vehicle ? W3D_GROUP_VEHICLE : W3D_GROUP_BUILDING);
		default: return W3D_GROUP_ANY;
	}
}
/** What casts a shadow for each choice of gui.world3d_shadows. */
inline uint32_t World3DShadowCasters(uint32_t shadows)
{
	return (shadows >= 1 ? W3D_GROUP_BUILDING : 0u) | (shadows >= 2 ? W3D_GROUP_VEHICLE : 0u) | (shadows >= 3 ? W3D_GROUP_SCENERY : 0u);
}
#endif
