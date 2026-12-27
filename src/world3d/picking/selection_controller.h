/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_SELECTION_CONTROLLER_H
#define WORLD3D_PICKING_SELECTION_CONTROLLER_H
#include "pick_bounds.h"
#include <stdexcept>
#include <utility>
namespace World3D::Picking {
class SelectionController {
	uint64_t epoch;
	std::optional<PickBound> current;
	template<typename Resolve> bool ResolveKey(RenderObjectKey key,Resolve &&resolve) {
		auto target=resolve(key);
		this->current=target && target->key==key && ValidPickBound(*target)?std::move(target):std::nullopt;
		return this->current.has_value();
	}
public:
	explicit SelectionController(uint64_t epoch):epoch(epoch) {if(!epoch)throw std::invalid_argument("invalid selection epoch");}
	const std::optional<PickBound> &Current() const {return this->current;}
	void Clear() {this->current.reset();}
	bool Reset(uint64_t epoch) {if(!epoch)return false;this->epoch=epoch;this->Clear();return true;}
	template<typename Resolve> bool SelectKey(uint64_t epoch,RenderObjectKey key,Resolve &&resolve) {
		if(epoch!=this->epoch)return false;
		if(!key.IsValid()) {this->Clear();return false;}
		return this->ResolveKey(key,std::forward<Resolve>(resolve));
	}
	/** Resolver checks current authoritative identity and returns owned presented
	 * bounds,not a simulation pointer. Absence must mean deleted,not just culled.
	 * Visibility changes do not replace an already selected object's identity. */
	template<typename Resolve> bool Select(uint64_t epoch,const std::optional<PickResult> &hit,Resolve &&resolve) {
		if(epoch!=this->epoch)return false;
		if(!hit || !ValidPick(*hit)) {this->Clear();return false;}
		return this->ResolveKey(hit->key,resolve);
	}
	template<typename Resolve> bool Refresh(uint64_t epoch,Resolve &&resolve) {
		if(epoch!=this->epoch || !this->current)return false;
		return this->ResolveKey(this->current->key,resolve);
	}
};
}
#endif
