/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_PICK_BOUNDS_H
#define WORLD3D_PICKING_PICK_BOUNDS_H
#include "ray_geometry.h"
namespace World3D::Picking {
/** Selectable authored volume; its visual mesh need not fill the box. */
struct PickBound {
	RenderObjectKey key;PickLayer layer;Bounds3 bounds;PickTile tile;uint32_t subobject=0;
	bool visible=true,interactive=true;
	bool route_surface=false;
	RenderObjectKey render_key{}; // Invalid means the logical key also owns the geometry.
};
inline bool ValidPickBound(const PickBound &object) {
	const auto &b=object.bounds;return object.key.IsValid() && object.layer<=PickLayer::Gizmo && IsFinite(b) && b.min.x<=b.max.x && b.min.y<=b.max.y && b.min.z<=b.max.z;
}
inline std::optional<PickCandidate> CastPickBound(const Ray3 &ray,const PickBound &object) {
	if(!object.visible || !object.interactive)return {};const auto entry=RayBoundsIntersection(ray,object.bounds);if(!entry)return {};
	const Vec3 point{float(ray.origin.x+entry->distance*ray.direction.x),float(ray.origin.y+entry->distance*ray.direction.y),float(ray.origin.z+entry->distance*ray.direction.z)};
	return PickCandidate{{object.key,object.layer,entry->distance,point,entry->normal,object.tile,object.subobject,object.route_surface},true};
}
}
#endif
