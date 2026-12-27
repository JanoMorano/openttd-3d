/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_TERRAIN_PICKER_H
#define WORLD3D_PICKING_TERRAIN_PICKER_H
#include "pick_bvh.h"
#include "pick_visibility.h"
#include "../landscape/terrain_vertex.h"
#include "../scene/indexed_coverage.h"
#include <memory>
namespace World3D::Picking {
class TerrainPicker {
	std::shared_ptr<const Landscape::TerrainMesh> mesh;
	PickBvh index;
public:
	static std::optional<TerrainPicker> Build(std::shared_ptr<const Landscape::TerrainMesh> mesh) {
		if(!mesh || mesh->indices.size()%3 || mesh->faces.size()!=mesh->indices.size()/3)return {};
		for(const auto &v:mesh->vertices)if(!IsFinite(v.position) || !std::isfinite(v.uv[0]) || !std::isfinite(v.uv[1]))return {};
		std::vector<Bounds3> bounds;bounds.reserve(mesh->faces.size());
		for(size_t face=0;face<mesh->faces.size();++face) {
			const auto &owner=mesh->faces[face].owner;if(!owner.IsValid() || owner.category!=RenderObjectCategory::Tile)return {};
			Bounds3 box;std::array<Vec3,3> points;
			for(unsigned j=0;j<3;++j) {const auto i=mesh->indices[face*3+j];if(i>=mesh->vertices.size())return {};const auto p=points[j]=mesh->vertices[i].position;if(!j)box={p,p};else {box.min={std::min(box.min.x,p.x),std::min(box.min.y,p.y),std::min(box.min.z,p.z)};box.max={std::max(box.max.x,p.x),std::max(box.max.y,p.y),std::max(box.max.z,p.z)};}}
			const auto a=points[0],b=points[1],c=points[2];
			const double nx=(double(b.y)-a.y)*(c.z-a.z)-(double(b.z)-a.z)*(c.y-a.y),ny=(double(b.z)-a.z)*(c.x-a.x)-(double(b.x)-a.x)*(c.z-a.z),nz=(double(b.x)-a.x)*(c.y-a.y)-(double(b.y)-a.y)*(c.x-a.x);
			if(std::hypot(nx,ny,nz)==0)return {};bounds.push_back(box);
		}
		auto index=PickBvh::Build(bounds);if(!index)return {};return TerrainPicker{std::move(mesh),std::move(*index)};
	}
	/** Merge owned candidates across indices,then SelectPick once globally. */
	std::vector<PickCandidate> Candidates(const Ray3 &ray,Backend::PointerRoute route,const Snapshot::PresentationState *presentation=nullptr,bool under=false,const Scene::IndexedCoverage *coverage=nullptr) const {
		if(route.consumer!=Backend::PointerConsumer::World || !ValidPickRay(ray))return {};std::vector<PickCandidate> hits;
		for(uint32_t face:this->index.Query(ray)) {
			const auto &surface=this->mesh->faces[face];
			if(surface.role==Landscape::SurfaceRole::Bridge && presentation && !AdmitBridgeLevel(*presentation,under))continue;
			const auto a=this->mesh->vertices[this->mesh->indices[face*3]].position,b=this->mesh->vertices[this->mesh->indices[face*3+1]].position,c=this->mesh->vertices[this->mesh->indices[face*3+2]].position;
			if(const auto hit=RayTriangle(ray,a,b,c)) {
				if(coverage) {
					std::array<float,2> uv{};
					for(unsigned axis=0;axis<2;++axis) {
						double value=0;for(unsigned corner=0;corner<3;++corner)value+=hit->barycentric[corner]*this->mesh->vertices[this->mesh->indices[face*3+corner]].uv[axis];uv[axis]=float(value);
					}
					const auto visible=Scene::IndexedCoverageVisible(*coverage,uv);if(!visible || !visible.Value())continue;
				}
				const auto &owner=this->mesh->faces[face];hits.push_back({{owner.owner,owner.role==Landscape::SurfaceRole::Ground?PickLayer::Terrain:PickLayer::Infrastructure,hit->distance,hit->point,hit->normal,{owner.x,owner.y},face,owner.role!=Landscape::SurfaceRole::Ground},true});
			}
		}return hits;
	}
	/** Standalone query only; combining Cast winners loses global depth ties. */
	std::optional<PickResult> Cast(const Ray3 &ray,Backend::PointerRoute route) const {return SelectPick(this->Candidates(ray,route),route);}
private:
	TerrainPicker(std::shared_ptr<const Landscape::TerrainMesh> mesh,PickBvh index):mesh(std::move(mesh)),index(std::move(index)) {}
};
}
#endif
