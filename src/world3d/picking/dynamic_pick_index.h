/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_DYNAMIC_PICK_INDEX_H
#define WORLD3D_PICKING_DYNAMIC_PICK_INDEX_H
#include "pick_bounds.h"
#include "pick_bvh.h"
#include <stdexcept>
namespace World3D::Picking {
struct DynamicPickStats {size_t objects=0,nodes=0;uint64_t builds=0,refits=0,frame=0;};
/** Consumes the renderer's current interpolated world volumes,not native state. */
class DynamicPickIndex {
	uint64_t epoch;DynamicPickStats stats;
	std::vector<PickBound> objects;PickBvh index;
public:
	explicit DynamicPickIndex(uint64_t epoch):epoch(epoch) {if(!epoch)throw std::invalid_argument("invalid dynamic pick epoch");}
	bool Update(uint64_t epoch,uint64_t frame,std::span<const PickBound> input) {
		if(epoch!=this->epoch || !frame || frame<this->stats.frame)return false;if(frame==this->stats.frame)return true;
		std::vector<PickBound> objects(input.begin(),input.end());
		const auto identity=[](const PickBound &object) {return std::pair{object.key,object.subobject};};
		std::sort(objects.begin(),objects.end(),[&](const auto &a,const auto &b) {return identity(a)<identity(b);});
		std::vector<Bounds3> bounds;bounds.reserve(objects.size());bool same=objects.size()==this->objects.size();
		for(size_t i=0;i<objects.size();++i) {const auto &object=objects[i];if(!ValidPickBound(object) || (object.key.category!=RenderObjectCategory::Vehicle && object.key.category!=RenderObjectCategory::Effect) || (object.key.category==RenderObjectCategory::Vehicle && object.layer!=PickLayer::Vehicle) || (i && identity(objects[i-1])==identity(object)))return false;if(same && identity(object)!=identity(this->objects[i]))same=false;bounds.push_back(object.bounds);}
		if(same && this->stats.frame) {if(!this->index.Refit(bounds))return false;++this->stats.refits;}
		else {auto index=PickBvh::Build(bounds);if(!index)return false;this->index=std::move(*index);++this->stats.builds;}
		this->objects=std::move(objects);this->stats.objects=this->objects.size();this->stats.nodes=this->index.NodeCount();this->stats.frame=frame;return true;
	}
	DynamicPickStats Statistics() const {return this->stats;}
	/** Merge owned candidates across indices,then SelectPick once globally. */
	std::vector<PickCandidate> Candidates(const Ray3 &ray,Backend::PointerRoute route,bool debug_effects=false) const {
		if(route.consumer!=Backend::PointerConsumer::World || !ValidPickRay(ray))return {};std::vector<PickCandidate> hits;
		for(uint32_t item:this->index.Query(ray)) {const auto &object=this->objects[item];if(object.key.category==RenderObjectCategory::Effect && !debug_effects)continue;if(const auto hit=CastPickBound(ray,object))hits.push_back(*hit);}
		return hits;
	}
	/** Standalone query only; combining Cast winners loses global depth ties. */
	std::optional<PickResult> Cast(const Ray3 &ray,Backend::PointerRoute route,bool debug_effects=false) const {return SelectPick(this->Candidates(ray,route,debug_effects),route);}
};
}
#endif
