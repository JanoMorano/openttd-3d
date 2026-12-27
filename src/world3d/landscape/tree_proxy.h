/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_TREE_PROXY_H
#define WORLD3D_LANDSCAPE_TREE_PROXY_H
#include "chunk_input.h"
#include "terrain_mesher.h"
#include "../scene/instance_batch.h"
#include "../scene/material_descriptor.h"
namespace World3D::Landscape {
struct TreeProxy { std::vector<std::vector<Scene::InstanceDescriptor>> slots=std::vector<std::vector<Scene::InstanceDescriptor>>(4); size_t Count() const { size_t n=0; for(const auto &s:slots)n+=s.size(); return n; } };
inline std::array<float,2> TreeProxyPosition(uint32_t x,uint32_t y,size_t slot)
{
	uint32_t hash=x*0x9e3779b9u+y*0x85ebca6bu+uint32_t(slot)*0xc2b2ae35u;
	hash^=hash>>16; hash*=0x7feb352du; hash^=hash>>15;
	return {x+(slot&1?.75f:.25f)+(int(hash&255)-128)/2048.f,y+(slot&2?.75f:.25f)+(int((hash>>8)&255)-128)/2048.f};
}
/** Caller supplies the actual surface height at the deterministic root position. */
inline Scene::InstanceDescriptor PlaceTreeProxy(const Snapshot::VegetationRecord &v,size_t slot,float ground)
{
	Scene::InstanceDescriptor instance; const auto p=TreeProxyPosition(v.x,v.y,slot); const float scale=v.growth<4?(v.growth+1)*.25f:1.f;
	instance.object_id=v.key; instance.transform={scale,0,0,p[0],0,scale,0,ground,0,0,scale,p[1]};
	if(v.growth==4)instance.colour={1,.7f,.4f,1}; if(v.growth==5)instance.colour={.8f,.4f,.2f,1}; if(v.growth==6)instance.colour={.4f,.4f,.4f,1};
	return instance;
}
inline std::optional<TreeProxy> BuildTreeProxy(const LandscapeChunkInput &input)
{
	const auto terrain=BuildTerrain(input.Terrain(),input.Key(),input.Width(),input.Height(),input.Foundations()); if(!terrain)return {};
	std::map<RenderObjectKey,std::vector<size_t>> faces;
	for(size_t i=0;i<terrain->faces.size();++i)if(!terrain->faces[i].wall)faces[terrain->faces[i].owner].push_back(i);
	std::vector<Snapshot::VegetationRecord> trees; for(const auto &v:input.Vegetation())if(v.x/16==input.Key().x && v.y/16==input.Key().y)trees.push_back(v);
	std::sort(trees.begin(),trees.end(),[](const auto &a,const auto &b){return a.key<b.key;}); TreeProxy out;
	for(const auto &v:trees) {
		if(v.tree_count>4 || (v.tree_count && v.growth>6))return {};
		for(size_t slot=0;slot<v.tree_count;++slot) {
			const auto p=TreeProxyPosition(v.x,v.y,slot); std::optional<float> ground;
			for(const auto face:faces[v.key]) {
				const auto a=terrain->vertices[terrain->indices[face*3]].position,b=terrain->vertices[terrain->indices[face*3+1]].position,c=terrain->vertices[terrain->indices[face*3+2]].position;
				const float d=(b.z-c.z)*(a.x-c.x)+(c.x-b.x)*(a.z-c.z),u=((b.z-c.z)*(p[0]-c.x)+(c.x-b.x)*(p[1]-c.z))/d,w=((c.z-a.z)*(p[0]-c.x)+(a.x-c.x)*(p[1]-c.z))/d;
				if(u>=-1e-5f && w>=-1e-5f && u+w<=1+1e-5f) {ground=u*a.y+w*b.y+(1-u-w)*c.y; break;}
			}
			if(!ground)return {}; out.slots[slot].push_back(PlaceTreeProxy(v,slot,*ground));
		}
	}
	return out;
}
inline Scene::MeshDescriptor TreeProxyMesh()
{
	Scene::MeshDescriptor mesh;
	const auto box=[&](Bounds3 bounds,std::array<float,4> colour) {
		const auto a=bounds.min,b=bounds.max; const std::array<Vec3,8> p{{{a.x,a.y,a.z},{b.x,a.y,a.z},{b.x,b.y,a.z},{a.x,b.y,a.z},{a.x,a.y,b.z},{b.x,a.y,b.z},{b.x,b.y,b.z},{a.x,b.y,b.z}}};
		constexpr unsigned faces[6][4]{{1,2,6,5},{4,7,3,0},{7,6,2,3},{0,1,5,4},{5,6,7,4},{0,3,2,1}};
		constexpr Vec3 normals[6]{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
		for(size_t f=0;f<6;++f) { const uint32_t base=uint32_t(mesh.positions.size()); for(auto corner:faces[f]) {mesh.positions.push_back(p[corner]);mesh.normals.push_back(normals[f]);mesh.uv0.push_back({0,0});mesh.colours.push_back(colour);mesh.company_mask.push_back(0);} for(auto i:{0u,1u,2u,0u,2u,3u})mesh.indices.push_back(base+i); }
	};
	box({{-.045f,0,-.045f},{.045f,.55f,.045f}},{.24f,.12f,.04f,1});
	box({{-.18f,.35f,-.18f},{.18f,1.15f,.18f}},{.12f,.42f,.08f,1}); mesh.bounds={{-.18f,0,-.18f},{.18f,1.15f,.18f}}; return mesh;
}
inline Scene::MaterialDescriptor TreeProxyMaterial() { Scene::MaterialDescriptor m; m.roughness=1; return m; }
}
#endif
