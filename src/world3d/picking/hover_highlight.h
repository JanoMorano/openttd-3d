/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_HOVER_HIGHLIGHT_H
#define WORLD3D_PICKING_HOVER_HIGHLIGHT_H
#include "pick_result.h"
#include "../scene/instance_batch_key.h"
#include "../scene/material_descriptor.h"
namespace World3D::Picking {
struct HoverRenderItem {
	RenderObjectKey target;
	Scene::RenderLayer layer=Scene::RenderLayer::Selection;
	std::array<float,3> tint;
	std::optional<PickLayer> surface_layer{}; ///< Exact hovered level; absent for legacy whole-object effects.
};
inline std::optional<HoverRenderItem> BuildHoverHighlight(const std::optional<PickResult> &hit,bool enabled=true,bool accessible=true)
{
	if(!enabled || !hit || !ValidPick(*hit))return {};
	constexpr std::array colours{std::array{.65f,1.f,.25f},std::array{.25f,.8f,1.f},std::array{1.f,.75f,.2f},std::array{1.f,.4f,.15f},std::array{.3f,1.f,1.f},std::array{.85f,.45f,1.f}};
	return HoverRenderItem{hit->key,Scene::RenderLayer::Selection,accessible?colours[uint8_t(hit->layer)]:std::array{1.f,.1f,.1f},hit->layer};
}
/** Selection-effect classification does not reorder the original draw. Replace
 * its material,not its geometry/layer/depth state; translucent sorting and
 * cutout coverage remain source-owned. No duplicate coplanar overlay. */
inline std::optional<Scene::MaterialDescriptor> ApplyHoverTint(const HoverRenderItem &item,RenderObjectKey source_key,const Scene::MaterialDescriptor &source)
{
	if(!item.target.IsValid() || item.target!=source_key || item.layer!=Scene::RenderLayer::Selection || !Scene::ValidateMaterialDescriptor(source))return {};
	for(float value:item.tint)if(!std::isfinite(value) || value<0 || value>1)return {};
	auto output=source;for(unsigned c=0;c<3;++c)output.base_colour[c]=source.base_colour[c]*.65f+item.tint[c]*.35f;return output;
}
}
#endif
