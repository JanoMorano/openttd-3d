/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_SELECTION_FOCUS_H
#define WORLD3D_PICKING_SELECTION_FOCUS_H
#include "pick_bounds.h"
namespace World3D {
bool CenterOnSelectionBounds(Bounds3,float aspect);
}
namespace World3D::Picking {
/** Canonical resolves a live full key; vehicle parts share their primary key. */
template<typename Canonical>
std::optional<Bounds3> SelectionFocusBounds(const std::optional<PickBound> &selected,std::span<const PickBound> actors,Canonical &&canonical) {
	if(!selected || !ValidPickBound(*selected))return {};
	const auto key=canonical(selected->key);if(!key || !key->IsValid())return {};
	auto bounds=selected->bounds;
	for(const auto &actor:actors) {
		const auto owner=canonical(actor.key);if(!owner || *owner!=*key)continue;
		if(!ValidPickBound(actor))return {};
		bounds.min={std::min(bounds.min.x,actor.bounds.min.x),std::min(bounds.min.y,actor.bounds.min.y),std::min(bounds.min.z,actor.bounds.min.z)};
		bounds.max={std::max(bounds.max.x,actor.bounds.max.x),std::max(bounds.max.y,actor.bounds.max.y),std::max(bounds.max.z,actor.bounds.max.z)};
	}return bounds;
}
}
#endif
