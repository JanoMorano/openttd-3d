/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_PICK_BVH_H
#define WORLD3D_PICKING_PICK_BVH_H
#include "ray_geometry.h"
#include <numeric>
#include <vector>
namespace World3D::Picking {
/** Owned median BVH; at most2Nnodes,8primitives/leaf. No history accumulates. */
class PickBvh {
	struct Node { Bounds3 bounds;uint32_t begin=0,count=0,left=0,right=0; };
	std::vector<Bounds3> bounds;
	std::vector<uint32_t> order;
	std::vector<Node> nodes;
	uint32_t Split(uint32_t begin,uint32_t end) {
		const uint32_t id=uint32_t(this->nodes.size());Node node;node.bounds=this->bounds[this->order[begin]];
		for(uint32_t i=begin+1;i<end;++i) {const auto &b=this->bounds[this->order[i]];node.bounds.min={std::min(node.bounds.min.x,b.min.x),std::min(node.bounds.min.y,b.min.y),std::min(node.bounds.min.z,b.min.z)};node.bounds.max={std::max(node.bounds.max.x,b.max.x),std::max(node.bounds.max.y,b.max.y),std::max(node.bounds.max.z,b.max.z)};}
		this->nodes.push_back(node);if(end-begin<=8) {this->nodes[id].begin=begin;this->nodes[id].count=end-begin;return id;}
		unsigned axis=0;for(unsigned a=1;a<3;++a)if(Axis(node.bounds.max,a)-Axis(node.bounds.min,a)>Axis(node.bounds.max,axis)-Axis(node.bounds.min,axis))axis=a;
		const uint32_t middle=begin+(end-begin)/2;
		std::nth_element(this->order.begin()+begin,this->order.begin()+middle,this->order.begin()+end,[&](uint32_t a,uint32_t b) {const double x=Axis(this->bounds[a].min,axis)*.5+Axis(this->bounds[a].max,axis)*.5,y=Axis(this->bounds[b].min,axis)*.5+Axis(this->bounds[b].max,axis)*.5;return x!=y?x<y:a<b;});
		const auto left=this->Split(begin,middle),right=this->Split(middle,end);this->nodes[id].left=left;this->nodes[id].right=right;return id;
	}
public:
	static std::optional<PickBvh> Build(std::span<const Bounds3> input) {
		if(input.size()>UINT32_MAX/2)return {};
		for(const auto &b:input)if(!IsFinite(b) || b.min.x>b.max.x || b.min.y>b.max.y || b.min.z>b.max.z)return {};
		PickBvh out;out.bounds.assign(input.begin(),input.end());out.order.resize(input.size());std::iota(out.order.begin(),out.order.end(),0u);out.nodes.reserve(input.size()*2);if(!input.empty())out.Split(0,uint32_t(input.size()));return out;
	}
	std::vector<uint32_t> Query(const Ray3 &ray) const {
		std::vector<uint32_t> hits;if(!ValidPickRay(ray) || this->nodes.empty())return hits;std::vector<uint32_t> pending{0};
		while(!pending.empty()) {const auto id=pending.back();pending.pop_back();const auto &node=this->nodes[id];if(!RayBoundsEntry(ray,node.bounds))continue;if(node.count) {for(uint32_t i=node.begin;i<node.begin+node.count;++i)if(RayBoundsEntry(ray,this->bounds[this->order[i]]))hits.push_back(this->order[i]);}else {pending.push_back(node.right);pending.push_back(node.left);}}
		return hits;
	}
	/** Keep topology/primitive IDs when only presented transforms change. */
	bool Refit(std::span<const Bounds3> input) {
		if(input.size()!=this->bounds.size())return false;
		for(const auto &b:input)if(!IsFinite(b) || b.min.x>b.max.x || b.min.y>b.max.y || b.min.z>b.max.z)return false;
		this->bounds.assign(input.begin(),input.end());
		for(size_t i=this->nodes.size();i>0;--i) {
			auto &node=this->nodes[i-1];Bounds3 box=node.count?this->bounds[this->order[node.begin]]:this->nodes[node.left].bounds;
			const auto merge=[&](const Bounds3 &b) {box.min={std::min(box.min.x,b.min.x),std::min(box.min.y,b.min.y),std::min(box.min.z,b.min.z)};box.max={std::max(box.max.x,b.max.x),std::max(box.max.y,b.max.y),std::max(box.max.z,b.max.z)};};
			if(node.count)for(uint32_t j=1;j<node.count;++j)merge(this->bounds[this->order[node.begin+j]]);else merge(this->nodes[node.right].bounds);node.bounds=box;
		}return true;
	}
	size_t NodeCount() const {return this->nodes.size();}
};
}
#endif
