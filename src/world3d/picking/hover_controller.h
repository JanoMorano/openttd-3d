/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_HOVER_CONTROLLER_H
#define WORLD3D_PICKING_HOVER_CONTROLLER_H
#include "pick_result.h"
#include "../backend/coordinates.h"
#include "../backend/capture_controller.h"
namespace World3D::Picking {
struct HoverSampleInput {
	Backend::LogicalPoint pointer;
	uint64_t scene_revision=0,camera_revision=0;
	Backend::PointerRoute route;
};
class HoverController {
	std::optional<PickResult> current;
	std::optional<HoverSampleInput> sampled;
	std::optional<uint64_t> sampled_at,forced_releases;
public:
	const std::optional<PickResult> &Current() const {return this->current;}
	/** Cancels visibility immediately,but never resets the query rate gate. */
	void Clear() {this->current.reset();this->sampled.reset();}
	/** Query consumes logical coordinates and returns an owned optional PickResult.
	 * Camera capture and its ordinary release do not invalidate the current hit.
	 * The owner must supply the latest displayed scene/camera revisions each frame;
	 * GUI routing,focus/mode loss and pointer availability remain caller-owned. */
	template<typename Query> bool Update(uint64_t now,const HoverSampleInput &input,const Backend::PointerCaptureController &capture,Query &&query) {
		const bool forced=this->forced_releases && *this->forced_releases!=capture.Forced();this->forced_releases=capture.Forced();
		if(forced || input.route.consumer!=Backend::PointerConsumer::World || capture.Owner()==Backend::CaptureOwner::Gui || !std::isfinite(input.pointer.x) || !std::isfinite(input.pointer.y)) {this->Clear();return false;}
		if(this->sampled && input.pointer.x==this->sampled->pointer.x && input.pointer.y==this->sampled->pointer.y && input.scene_revision==this->sampled->scene_revision && input.camera_revision==this->sampled->camera_revision)return false;
		if(this->sampled_at && (now<*this->sampled_at || now-*this->sampled_at<16666667))return false;
		auto hit=query(input.pointer);this->current=hit && ValidPick(*hit)?std::move(hit):std::nullopt;
		this->sampled=input;this->sampled_at=now;return true;
	}
};
}
#endif
