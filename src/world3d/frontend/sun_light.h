/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file sun_light.h Where the sun stands, what its shadow map has to cover and which water shows a mirror image. */
#ifndef WORLD3D_FRONTEND_SUN_LIGHT_H
#define WORLD3D_FRONTEND_SUN_LIGHT_H
#include "../landscape/terrain_vertex.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <vector>
namespace World3D::Frontend {
/** Choices of gui.world3d_shadows. */
enum class ShadowDetail:uint8_t {Off,Buildings,Traffic,Everything};
/** Unit vector to the sun. The original pictures have their light walls on this side; the shader of the pictures repeats the numbers. */
inline constexpr Vec3 TO_SUN{-.5418f,.8209f,.1806f};
/** Ground square under the camera; the shadow map of the sun covers its circle. */
struct ShadowArea {Vec3 centre;float half=0;};
/** Far ground is left out, so that the near one keeps sharp shadows. The size changes in steps, or the edges of all shadows would creep with every movement. */
inline std::optional<ShadowArea> FitShadowArea(Vec3 eye,Vec3 target,float vertical_fov_degrees,float aspect) {
	const auto unit=[](Vec3 v){const float n=std::sqrt(v.x*v.x+v.y*v.y+v.z*v.z);return Vec3{v.x/n,v.y/n,v.z/n};};
	const auto cross=[](Vec3 a,Vec3 b){return Vec3{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};};
	const Vec3 ray{target.x-eye.x,target.y-eye.y,target.z-eye.z};const float distance=std::sqrt(ray.x*ray.x+ray.y*ray.y+ray.z*ray.z);
	if(!(distance>1e-3f) || !std::isfinite(distance) || !(aspect>0) || !(vertical_fov_degrees>0 && vertical_fov_degrees<179) || ray.y>=0)return {};
	const Vec3 forward=unit(ray);Vec3 right=cross(forward,{0,1,0});
	right=std::hypot(right.x,right.z)>1e-4f?unit(right):Vec3{1,0,0};
	const Vec3 up=cross(right,forward);const float h=std::tan(vertical_fov_degrees*3.14159265f/360),limit=2.5f*distance+6;
	float x0=INFINITY,x1=-INFINITY,z0=INFINITY,z1=-INFINITY;
	for(const float sx:{-1.f,1.f})for(const float sy:{-1.f,1.f}) {
		const float a=sx*h*aspect,b=sy*h;const Vec3 d=unit({forward.x+right.x*a+up.x*b,forward.y+right.y*a+up.y*b,forward.z+right.z*a+up.z*b});
		const float t=d.y<-1e-3f?std::min((eye.y-target.y)/-d.y,limit):limit;
		x0=std::min(x0,eye.x+d.x*t);x1=std::max(x1,eye.x+d.x*t);z0=std::min(z0,eye.z+d.z*t);z1=std::max(z1,eye.z+d.z*t);
	}
	const float half=std::hypot(x1-x0,z1-z0)/2+2;
	return ShadowArea{{(x0+x1)/2,target.y,(z0+z1)/2},std::pow(1.25f,std::ceil(std::log(half)/std::log(1.25f)))};
}
/** A mirror image fits one level of water only: the one that fills most of the view. */
class WaterLevel {
	struct Surface {float x=0,z=0;std::map<float,unsigned> tiles;};
	std::map<std::shared_ptr<const Landscape::TerrainMesh>,Surface> surfaces;
	std::optional<float> level;
	static Surface Read(const Landscape::TerrainMesh &mesh) {
		std::map<std::pair<uint32_t,uint32_t>,float> tops;Surface out;
		for(size_t face=0;face<mesh.faces.size();++face) {
			const auto &owner=mesh.faces[face];if(owner.wall)continue;
			const auto y=[&](size_t c){return mesh.vertices[mesh.indices[face*3+c]].position.y;};
			if(std::abs(y(0)-y(1))>1e-4f || std::abs(y(0)-y(2))>1e-4f)continue;
			const auto [at,added]=tops.emplace(std::pair{owner.x,owner.y},y(0));if(!added)at->second=std::max(at->second,y(0));
		}
		for(const auto &[tile,top]:tops){out.x+=tile.first+.5f;out.z+=tile.second+.5f;++out.tiles[std::round(top*1000)/1000];}
		if(!tops.empty()){out.x/=tops.size();out.z/=tops.size();}
		return out;
	}
public:
	std::optional<float> Update(std::span<const std::shared_ptr<const Landscape::TerrainMesh>> water,Vec3 middle) {
		std::map<float,float> weight;std::map<std::shared_ptr<const Landscape::TerrainMesh>,Surface> next;
		for(const auto &mesh:water) {
			if(!mesh || mesh->faces.empty())continue;
			const auto old=this->surfaces.find(mesh);const auto &surface=next.emplace(mesh,old!=this->surfaces.end()?old->second:Read(*mesh)).first->second;
			const float dx=surface.x-middle.x,dz=surface.z-middle.z;
			for(const auto &[y,count]:surface.tiles)weight[y]+=count/(64+dx*dx+dz*dz);
		}
		this->surfaces=std::move(next);
		const auto best=std::max_element(weight.begin(),weight.end(),[](const auto &a,const auto &b){return a.second<b.second;});
		if(best==weight.end())this->level.reset();
		else if(const auto now=this->level?weight.find(*this->level):weight.end();now==weight.end() || best->second>1.5f*now->second)this->level=best->first; // No flicker between two lakes.
		return this->level;
	}
};
}
#endif
