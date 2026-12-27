/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_INSPECTION_TOOLTIP_H
#define WORLD3D_PICKING_INSPECTION_TOOLTIP_H
#include "pick_result.h"
#include <string>
namespace World3D::Picking {
struct InspectionTooltip {RenderObjectKey key;std::string text;bool operator==(const InspectionTooltip &) const = default;};
/** Native game-state owner only; returns copied localized text,never a pointer. */
std::optional<std::string> ReadInspectionTooltip(RenderObjectKey,uint64_t epoch);
class InspectionTooltipController {
	std::optional<InspectionTooltip> current;
	std::optional<RenderObjectKey> hovered;
	std::optional<uint64_t> last;
	uint64_t since=0;
public:
	const std::optional<InspectionTooltip> &Current() const {return this->current;}
	template<typename Resolve> bool Update(uint64_t now,const std::optional<PickResult> &hit,bool blocked,Resolve &&resolve) {
		const bool rollback=this->last && now<*this->last;this->last=now;
		if(blocked || !hit || !ValidPick(*hit)) {const bool changed=this->current.has_value();this->current.reset();this->hovered.reset();return changed;}
		if(rollback || !this->hovered || *this->hovered!=hit->key) {
			const bool changed=this->current.has_value();this->current.reset();this->hovered=hit->key;this->since=now;return changed;
		}
		if(now-this->since<250000000)return false;
		const auto text=resolve(hit->key);std::optional<InspectionTooltip> next;
		if(text && !text->empty())next=InspectionTooltip{hit->key,*text};
		const bool changed=next!=this->current;this->current=std::move(next);return changed;
	}
};
}
#endif
