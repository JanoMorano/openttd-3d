/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_PICK_VISIBILITY_H
#define WORLD3D_PICKING_PICK_VISIBILITY_H
#include "pick_bounds.h"
#include "../snapshot/presentation_events.h"
namespace World3D::Picking {
/** Exact source transparency bit ordinals,not asset or object category IDs. */
enum class PickTransparency : uint8_t { Signs,Trees,Houses,Industries,Buildings,Bridges,Structures,Catenary,Text,None=255 };
inline bool AdmitBridgeLevel(const Snapshot::PresentationState &state,bool under=false) {
	constexpr uint32_t mask=1u<<uint8_t(PickTransparency::Bridges);
	return !(state.transparency&mask) || (!(state.invisibility&mask) && !under);
}
inline bool AdmitVisiblePick(const PickBound &object,PickTransparency group,const Snapshot::PresentationState &state,bool under=false) {
	if(!object.visible || !object.interactive || !ValidPickBound(object))return false;
	if(group==PickTransparency::None)return true;
	const auto index=uint8_t(group);if(index>uint8_t(PickTransparency::Text))return false;
	const uint32_t mask=1u<<index;
	return !(state.transparency&mask) || (!(state.invisibility&mask) && !under);
}
}
#endif
