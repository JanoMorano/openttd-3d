/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file instanced_picker.h Picking of many copies of one model without a copy of its triangles for each of them. */
#ifndef WORLD3D_PICKING_INSTANCED_PICKER_H
#define WORLD3D_PICKING_INSTANCED_PICKER_H
#include "pick_bvh.h"
#include "pick_visibility.h"
#include "../scene/instance_batch.h"
#include "../scene/mesh_descriptor.h"
#include <memory>
namespace World3D::Picking {
class InstancedPicker {
public:
	struct Instance { RenderObjectKey key; PickTile tile; std::array<float,12> transform; };
	static std::optional<InstancedPicker> Build(std::shared_ptr<const Scene::MeshDescriptor> model,std::vector<Instance> instances) {
		if(!model || model->positions.empty() || model->indices.size()%3)return {};
		for(const auto index:model->indices)if(index>=model->positions.size())return {};
		std::vector<Bounds3> boxes;boxes.reserve(instances.size());
		for(const auto &instance:instances) {
			if(!instance.key.IsValid() || instance.key.category!=RenderObjectCategory::Tile)return {};
			Bounds3 box{Place(instance,model->bounds.min),Place(instance,model->bounds.min)};
			for(unsigned corner=1;corner<8;++corner)Grow(box,Place(instance,{corner&1?model->bounds.max.x:model->bounds.min.x,corner&2?model->bounds.max.y:model->bounds.min.y,corner&4?model->bounds.max.z:model->bounds.min.z}));
			boxes.push_back(box);
		}
		auto index=PickBvh::Build(boxes);if(!index)return {};return InstancedPicker{std::move(model),std::move(instances),std::move(*index)};
	}
	std::vector<PickCandidate> Candidates(const Ray3 &ray,Backend::PointerRoute route) const {
		if(route.consumer!=Backend::PointerConsumer::World || !ValidPickRay(ray))return {};
		std::vector<PickCandidate> hits;const size_t faces=this->model->indices.size()/3;
		for(const uint32_t i:this->index.Query(ray)) {
			const auto &instance=this->instances[i];
			for(size_t face=0;face<faces;++face)if(const auto hit=RayTriangle(ray,this->Point(instance,face*3),this->Point(instance,face*3+1),this->Point(instance,face*3+2)))
				hits.push_back({{instance.key,PickLayer::Terrain,hit->distance,hit->point,hit->normal,instance.tile,uint32_t(i*faces+face),false},true});
		}
		return hits;
	}
	/** Enlarge the box of a selected tile by the copies standing on it. */
	void Extend(RenderObjectKey key,Bounds3 &box) const {
		for(const auto &instance:this->instances)if(instance.key==key)for(size_t i=0;i<this->model->indices.size();++i)Grow(box,this->Point(instance,i));
	}
private:
	std::shared_ptr<const Scene::MeshDescriptor> model;
	std::vector<Instance> instances;
	PickBvh index;
	InstancedPicker(std::shared_ptr<const Scene::MeshDescriptor> model,std::vector<Instance> instances,PickBvh index):model(std::move(model)),instances(std::move(instances)),index(std::move(index)) {}
	static Vec3 Place(const Instance &instance,Vec3 p) {const auto &m=instance.transform;return {m[0]*p.x+m[1]*p.y+m[2]*p.z+m[3],m[4]*p.x+m[5]*p.y+m[6]*p.z+m[7],m[8]*p.x+m[9]*p.y+m[10]*p.z+m[11]};}
	static void Grow(Bounds3 &box,Vec3 p) {box.min={std::min(box.min.x,p.x),std::min(box.min.y,p.y),std::min(box.min.z,p.z)};box.max={std::max(box.max.x,p.x),std::max(box.max.y,p.y),std::max(box.max.z,p.z)};}
	Vec3 Point(const Instance &instance,size_t i) const {return Place(instance,this->model->positions[this->model->indices[i]]);}
};
}
#endif
