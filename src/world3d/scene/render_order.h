/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_SCENE_RENDER_ORDER_H
#define WORLD3D_SCENE_RENDER_ORDER_H
#include "instance_batch_key.h"
#include "material_descriptor.h"
#include "../backend/frame_plan.h"
#include "../snapshot/object_key.h"
#include <optional>
#include <span>
#include <vector>
#include <algorithm>
#include <cmath>
#include <set>
namespace World3D::Scene {
struct RenderSortItem { RenderObjectKey key; InstanceBatchKey state; MaterialMode mode=MaterialMode::Opaque; float depth=0; };
inline Backend::FramePass PassFor(RenderLayer layer,MaterialMode mode)
{
	if (layer==RenderLayer::Selection) return Backend::FramePass::Selection;
	if (layer==RenderLayer::Transparent || layer==RenderLayer::Effects || mode==MaterialMode::Transparent) return Backend::FramePass::TransparentEffects;
	if (layer==RenderLayer::CutoutVegetation || mode==MaterialMode::Cutout) return Backend::FramePass::WorldCutout;
	return Backend::FramePass::WorldOpaque;
}
inline std::optional<std::vector<RenderObjectKey>> BuildRenderOrder(std::span<const RenderSortItem> input)
{
	std::set<RenderObjectKey> seen;
	for (const auto &item:input) {
		if (!item.key.IsValid() || !seen.insert(item.key).second || !item.state.mesh || !item.state.material || item.state.layer>RenderLayer::Selection || item.mode>MaterialMode::Emissive || !std::isfinite(item.depth)) return std::nullopt;
	}
	std::vector<RenderSortItem> sorted(input.begin(),input.end());
	std::sort(sorted.begin(),sorted.end(),[](const auto &a,const auto &b) {
		const auto ap=PassFor(a.state.layer,a.mode),bp=PassFor(b.state.layer,b.mode);
		if (ap!=bp) return ap<bp;
		if (ap==Backend::FramePass::TransparentEffects && a.depth!=b.depth) return a.depth>b.depth;
		if (a.state.layer!=b.state.layer) return a.state.layer<b.state.layer;
		if (a.state!=b.state) return a.state<b.state;
		return a.key<b.key;
	});
	std::vector<RenderObjectKey> output; output.reserve(sorted.size());
	for (const auto &item:sorted) output.push_back(item.key);
	return output;
}
}
#endif
