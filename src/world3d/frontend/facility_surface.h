/* OpenTTD-3D, GNU GPL version 2. Backend-neutral authored surface declarations. */
#ifndef WORLD3D_FRONTEND_FACILITY_SURFACE_H
#define WORLD3D_FRONTEND_FACILITY_SURFACE_H
#include "facility_geometry.h"
#include "../scene/material_descriptor.h"
#include <map>
#include <optional>
#include <string>
namespace World3D::Frontend {
/** Face order: +Y,-Y,-X,+Z,+X,-Z. Native Normal/identity draws only. */
using FacilitySurfaceSlots=std::map<uint8_t,std::array<std::string,6>>;
using FacilitySurfaceBindings=std::map<uint16_t,FacilitySurfaceSlots>;
struct FacilitySurfacePatch {
	std::array<float,4> uv_rect{};
	uint32_t source_sprite=0;
	uint8_t climates=0;
	bool opaque=false;
};
/** The runtime owns both textures; this immutable value owns no GPU resources. */
struct FacilitySurfaceAtlas {
	Scene::MaterialDescriptor material;
	std::string manifest_sha256;
	std::map<std::string,FacilitySurfacePatch> patches;
};
/** Complete opaque Normal/identity body. Source streams are never modified. */
inline std::optional<Scene::MeshDescriptor> BindFacilitySurfaces(const FacilityModel &model,const FacilitySurfaceSlots &slots,const FacilitySurfaceAtlas &atlas,uint8_t climate)
{
	const auto &mesh=model.mesh;
	if(!model.surface_sprite || climate>3 || !Scene::ValidateMeshDescriptor(mesh) || !Scene::ValidateMaterialDescriptor(atlas.material) || atlas.material.mode!=Scene::MaterialMode::Opaque || !atlas.material.texture || !atlas.material.palette_texture || atlas.manifest_sha256.size()!=64 || atlas.manifest_sha256.find_first_not_of("0123456789abcdef")!=std::string::npos)return {};
	constexpr std::array<Vec3,6> normals{{{0,1,0},{0,-1,0},{-1,0,0},{0,0,1},{1,0,0},{0,0,-1}}};
	Scene::MeshDescriptor out;out.bounds=mesh.bounds;size_t next=0;
	for(const auto &group:model.groups) {
		if(group.first_index!=next || !group.index_count || group.index_count%3 || group.index_count>mesh.indices.size()-next)return {};
		const auto declared=slots.find(group.material);if(declared==slots.end())return {};
		for(size_t i=next;i<next+group.index_count;i+=3) {
			const auto normal=mesh.normals[mesh.indices[i]];size_t face=0;
			while(face<normals.size() && (normal.x!=normals[face].x || normal.y!=normals[face].y || normal.z!=normals[face].z))++face;
			if(face==normals.size())return {};
			const auto patch=atlas.patches.find(declared->second[face]);if(patch==atlas.patches.end())return {};
			const auto &p=patch->second;const auto &uv=p.uv_rect;
			if(!p.opaque || p.source_sprite!=model.surface_sprite || !(p.climates&(1u<<climate)) || !std::isfinite(uv[0]) || !std::isfinite(uv[1]) || !std::isfinite(uv[2]) || !std::isfinite(uv[3]) || uv[0]<0 || uv[1]<0 || uv[2]>1 || uv[3]>1 || uv[0]>=uv[2] || uv[1]>=uv[3])return {};
			const auto a=mesh.positions[mesh.indices[i]],b=mesh.positions[mesh.indices[i+1]],c=mesh.positions[mesh.indices[i+2]];
			const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};
			const Vec3 cross{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};
			if(cross.x*normal.x+cross.y*normal.y+cross.z*normal.z<=0 || (normal.x && (a.x!=b.x || a.x!=c.x)) || (normal.y && (a.y!=b.y || a.y!=c.y)) || (normal.z && (a.z!=b.z || a.z!=c.z)))return {};
			for(unsigned corner=0;corner<3;++corner) {
				const auto index=mesh.indices[i+corner];const auto n=mesh.normals[index];const auto local=mesh.uv0[index];
				if(n.x!=normal.x || n.y!=normal.y || n.z!=normal.z || mesh.company_mask[index]!=0 || local[0]<0 || local[0]>1 || local[1]<0 || local[1]>1)return {};
				out.indices.push_back(uint32_t(out.positions.size()));out.positions.push_back(mesh.positions[index]);out.normals.push_back(n);
				if(!mesh.tangents.empty())out.tangents.push_back(mesh.tangents[index]);
				out.uv0.push_back({uv[0]+local[0]*(uv[2]-uv[0]),uv[1]+local[1]*(uv[3]-uv[1])});out.colours.push_back({1,1,1,1});out.company_mask.push_back(0);
			}
		}next+=group.index_count;
	}
	if(next!=mesh.indices.size())return {};
	return out;
}
}
#endif
