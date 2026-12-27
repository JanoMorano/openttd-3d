/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_PICK_RESULT_H
#define WORLD3D_PICKING_PICK_RESULT_H
#include "../math/types.h"
#include "../snapshot/object_key.h"
#include "../backend/pointer_router.h"
#include <optional>
#include <algorithm>
#include <compare>
#include <span>
#include <tuple>
namespace World3D::Picking {
inline constexpr double PickMaximumDistance=4096;
inline constexpr double PickEpsilon=1e-5;
enum class PickLayer : uint8_t { Terrain,Infrastructure,Structure,Device,Vehicle,Gizmo };
struct PickTile { uint32_t x=0,y=0;auto operator<=>(const PickTile &) const = default; };
/** Owned world-space values; no simulation pointer or transient GPU identifier. */
struct PickResult {
	RenderObjectKey key;
	PickLayer layer=PickLayer::Terrain;
	double distance=0;
	Vec3 point,normal;
	PickTile tile;
	uint32_t subobject=0;
	bool route_surface=false; ///< Tile key identifies the canonical native route head, tile remains actual hit location.
};
struct PickCandidate { PickResult hit;bool visible=true; };
inline bool ValidPick(const PickResult &hit)
{
	const double length=double(hit.normal.x)*hit.normal.x+double(hit.normal.y)*hit.normal.y+double(hit.normal.z)*hit.normal.z;
	return hit.key.IsValid() && hit.layer<=PickLayer::Gizmo && std::isfinite(hit.distance) && hit.distance>=0 && hit.distance<=PickMaximumDistance && IsFinite(hit.point) && IsFinite(hit.normal) && std::abs(length-1)<=PickEpsilon;
}
/** Only depth-coincident candidates compete by category. Anchor tolerance at the
 * global nearest hit,not the previous winner: epsilon chains must not see through
 * a foreground surface or depend on iteration order. GUI always wins first. */
inline std::optional<PickResult> SelectPick(std::span<const PickCandidate> candidates,Backend::PointerRoute route)
{
	if(route.consumer!=Backend::PointerConsumer::World)return {};
	double nearest=INFINITY;
	for(const auto &candidate:candidates)if(candidate.visible && ValidPick(candidate.hit))nearest=std::min(nearest,candidate.hit.distance);
	const PickResult *best=nullptr;
	for(const auto &candidate:candidates) {
		const auto &hit=candidate.hit;if(!candidate.visible || !ValidPick(hit) || hit.distance>nearest+PickEpsilon)continue;
		if(!best || hit.layer>best->layer || (hit.layer==best->layer && std::tie(hit.key,hit.subobject,hit.tile,hit.distance)<std::tie(best->key,best->subobject,best->tile,best->distance)))best=&hit;
	}
	return best?std::optional<PickResult>(*best):std::nullopt;
}
}
#endif
