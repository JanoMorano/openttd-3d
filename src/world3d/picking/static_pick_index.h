/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_STATIC_PICK_INDEX_H
#define WORLD3D_PICKING_STATIC_PICK_INDEX_H
#include "pick_bounds.h"
#include "pick_bvh.h"
#include "../landscape/chunk_coordinates.h"
#include <map>
#include <set>
#include <stdexcept>
namespace World3D::Picking {
struct StaticPickStats {size_t chunks=0,objects=0,nodes=0;uint64_t builds=0;};
/** Client-owned component revisions,not global root revisions. */
class StaticPickIndex {
	struct Entry {uint64_t revision;std::vector<PickBound> objects;PickBvh index;};
	uint64_t epoch,builds=0;size_t capacity;std::map<Landscape::ChunkKey,Entry> chunks;
public:
	explicit StaticPickIndex(uint64_t epoch,size_t capacity=256):epoch(epoch),capacity(capacity) {if(!epoch || capacity<64 || capacity>1024)throw std::invalid_argument("invalid static pick world/capacity");}
	bool Update(uint64_t epoch,Landscape::ChunkKey key,uint64_t revision,std::span<const PickBound> objects) {
		if(epoch!=this->epoch || !revision || key.x>=256 || key.y>=256)return false;
		const auto found=this->chunks.find(key);if(found!=this->chunks.end()) {if(revision<found->second.revision)return false;if(revision==found->second.revision)return true;}else if(this->chunks.size()>=this->capacity)return false;
		std::set<std::pair<RenderObjectKey,uint32_t>> keys;std::vector<Bounds3> bounds;bounds.reserve(objects.size());
		for(const auto &object:objects) {if(!ValidPickBound(object) || object.key.category==RenderObjectCategory::Vehicle || object.key.category==RenderObjectCategory::Effect || object.layer==PickLayer::Vehicle || !keys.emplace(object.key,object.subobject).second)return false;bounds.push_back(object.bounds);}
		auto index=PickBvh::Build(bounds);if(!index)return false;
		this->chunks.insert_or_assign(key,Entry{revision,{objects.begin(),objects.end()},std::move(*index)});++this->builds;return true;
	}
	bool Remove(uint64_t epoch,Landscape::ChunkKey key) {return epoch==this->epoch && this->chunks.erase(key)!=0;}
	void Clear() {this->chunks.clear();}
	StaticPickStats Statistics() const {StaticPickStats out{this->chunks.size(),0,0,this->builds};for(const auto &[key,entry]:this->chunks) {out.objects+=entry.objects.size();out.nodes+=entry.index.NodeCount();}return out;}
	/** Merge owned candidates across indices,then SelectPick once globally. */
	std::vector<PickCandidate> Candidates(const Ray3 &ray,Backend::PointerRoute route) const {
		if(route.consumer!=Backend::PointerConsumer::World || !ValidPickRay(ray))return {};std::vector<PickCandidate> hits;
		for(const auto &[key,entry]:this->chunks)for(uint32_t item:entry.index.Query(ray))if(const auto hit=CastPickBound(ray,entry.objects[item]))hits.push_back(*hit);
		return hits;
	}
	/** Standalone query only; combining Cast winners loses global depth ties. */
	std::optional<PickResult> Cast(const Ray3 &ray,Backend::PointerRoute route) const {return SelectPick(this->Candidates(ray,route),route);}
};
}
#endif
