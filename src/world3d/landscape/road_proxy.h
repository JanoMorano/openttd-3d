/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_ROAD_PROXY_H
#define WORLD3D_LANDSCAPE_ROAD_PROXY_H
#include "chunk_input.h"
#include "terrain_mesher.h"
#include "../scene/material_descriptor.h"
namespace World3D::Landscape {
inline constexpr float RoadProxyWidth=.62f,RoadProxyLift=1.f/512;
struct RoadProxyDiagnostic { RenderObjectKey owner; uint8_t road_type=63,tram_type=63,rail_bits=0; };
struct RoadProxy { TerrainMesh mesh; std::vector<RoadProxyDiagnostic> unsupported; };
inline std::optional<RoadProxy> BuildRoadProxy(const LandscapeChunkInput &input)
{
	RoadProxy out; const auto bounds=BuildChunkBounds(input.Key(),input.Width(),input.Height()); std::map<std::pair<uint32_t,uint32_t>,const Snapshot::TerrainRecord *> ordered;
	for(const auto &t:input.Roads()) if(bounds->core.Contains(t.x,t.y)) ordered.emplace(std::pair{t.x,t.y},&t);
	const float lo=.5f-RoadProxyWidth*.5f,hi=.5f+RoadProxyWidth*.5f;
	const std::array<std::array<float,4>,5> rectangles{{{lo,hi,lo,hi},{lo,hi,0,lo},{hi,1,lo,hi},{lo,hi,hi,1},{0,lo,lo,hi}}};
	for(const auto &[position,record]:ordered) {
		const auto &tile=*record; const auto &f=*std::find_if(input.Foundations().begin(),input.Foundations().end(),[&](const auto &f){return f.key==tile.key;});
		/* Depots are source-owned structures, not zero-bit normal roads. Their
		 * inspection actor remains visible; do not invent a paved connection. */
		if(!f.road_bits && std::ranges::any_of(input.Structures(),[&](const auto &s){return s.key==tile.key && s.kind==Snapshot::StructureClass::RoadDepot;}))continue;
		if(!f.road_bits || f.road_bits>15)return {};
		const auto surface=BuildTerrain({&tile,1},input.Key(),input.Width(),input.Height(),{&f,1}); if(!surface || surface->indices.empty())return {};
		const auto &first=surface->vertices[surface->indices[0]]; const auto p=first.position,q=surface->vertices[surface->indices[1]].position,r=surface->vertices[surface->indices[2]].position;
		const Vec3 a{q.x-p.x,q.y-p.y,q.z-p.z},b{r.x-p.x,r.y-p.y,r.z-p.z},n{a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x}; if(n.y<=0)return {};
		const auto height=[&](float x,float z){return p.y-(n.x*(x-p.x)+n.z*(z-p.z))/n.y;};
		for(const auto &v:surface->vertices)if(std::abs(height(v.position.x,v.position.z)-v.position.y)>1e-5f)return {};
		const bool unsupported=f.road_type!=0 || f.tram_type!=63 || f.rail_bits!=0;
		if(unsupported)out.unsupported.push_back({tile.key,f.road_type,f.tram_type,f.rail_bits});
		for(size_t i=0;i<rectangles.size();++i) {
			if(i && !(f.road_bits&(1u<<(i-1))))continue;
			const auto box=rectangles[i]; std::array<Vec3,4> corners{{{tile.x+box[1],0,tile.y+box[2]},{tile.x+box[1],0,tile.y+box[3]},{tile.x+box[0],0,tile.y+box[3]},{tile.x+box[0],0,tile.y+box[2]}}};
			for(auto &corner:corners)corner.y=height(corner.x,corner.z)+RoadProxyLift;
			for(const auto triangle:{std::array<uint8_t,3>{0,2,1},std::array<uint8_t,3>{0,3,2}}) {
				out.mesh.faces.push_back({tile.key,tile.x,tile.y,false});
				for(auto c:triangle) { TerrainVertex v; v.position=corners[c]; v.normal=first.normal; v.uv={v.position.x,v.position.z}; v.tint=unsupported?std::array<uint8_t,4>{255,170,30,255}:std::array<uint8_t,4>{62,64,68,255}; v.material=unsupported?0x40000000u|f.road_type:0; out.mesh.indices.push_back(uint32_t(out.mesh.vertices.size())); out.mesh.vertices.push_back(v); }
			}
		}
	}
	return out;
}
inline Scene::MaterialDescriptor RoadProxyMaterial() { Scene::MaterialDescriptor out; out.roughness=1; return out; }
}
#endif
