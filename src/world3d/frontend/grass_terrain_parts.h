/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_GRASS_TERRAIN_PARTS_H
#define WORLD3D_FRONTEND_GRASS_TERRAIN_PARTS_H
#include "../landscape/chunk_input.h"
#include "../coordinate.h"
#include "../landscape/terrain_vertex.h"
#include <bit>
#include <map>
#include <set>

namespace World3D::Frontend {
struct GrassTerrainParts { Landscape::TerrainMesh plain,indexed; };
/** Only an explicit native-proven whitelist admits grass; this helper does not prove source identity. */
inline std::optional<GrassTerrainParts> BuildGrassTerrainParts(const Landscape::LandscapeChunkInput &input,const Landscape::TerrainMesh &mesh,std::span<const RenderObjectKey> admitted_tiles,std::array<float,4> uv_rect)
{
	using namespace Landscape;
	for(float v:uv_rect)if(!std::isfinite(v) || v<0 || v>1)return {};
	if(uv_rect[0]>=uv_rect[2] || uv_rect[1]>=uv_rect[3] || mesh.indices.size()%3 || mesh.faces.size()!=mesh.indices.size()/3 || (mesh.indices.empty() && !mesh.vertices.empty()))return {};
	for(const auto &v:mesh.vertices)if(!IsFinite(v.position) || !UnpackTerrainNormal(v.normal) || !std::isfinite(v.uv[0]) || !std::isfinite(v.uv[1]))return {};
	for(auto index:mesh.indices)if(index>=mesh.vertices.size())return {};
	using Coordinate=std::pair<uint32_t,uint32_t>;
	std::map<Coordinate,const Snapshot::TerrainRecord *> terrain;
	std::map<Coordinate,const Snapshot::InfrastructureRecord *> foundations;
	for(const auto &t:input.Terrain())terrain.emplace(Coordinate{t.x,t.y},&t);
	for(const auto &f:input.Foundations())foundations.emplace(Coordinate{f.x,f.y},&f);
	const std::set<RenderObjectKey> admitted(admitted_tiles.begin(),admitted_tiles.end());
	GrassTerrainParts result;
	std::array<std::map<std::array<uint32_t,8>,uint32_t>,2> vertices;
	for(size_t i=0;i<mesh.faces.size();++i) {
		const auto &face=mesh.faces[i];const auto tile=terrain.find({face.x,face.y});
		if(!face.owner.IsValid() || tile==terrain.end())return {};
		const auto &source=*tile->second;
		if(face.role==SurfaceRole::Ground && face.owner!=source.key)return {};
		const auto a=mesh.vertices[mesh.indices[3*i]].position,b=mesh.vertices[mesh.indices[3*i+1]].position,c=mesh.vertices[mesh.indices[3*i+2]].position;
		const std::array<double,3> ab{double(b.x)-a.x,double(b.y)-a.y,double(b.z)-a.z},ac{double(c.x)-a.x,double(c.y)-a.y,double(c.z)-a.z};
		const std::array<double,3> normal{ab[1]*ac[2]-ab[2]*ac[1],ab[2]*ac[0]-ab[0]*ac[2],ab[0]*ac[1]-ab[1]*ac[0]};
		if(std::hypot(normal[0],normal[1],normal[2])==0)return {};
		const auto foundation=foundations.find({face.x,face.y});
		const bool selected=face.role==SurfaceRole::Ground && !face.wall && normal[1]>0 && admitted.contains(face.owner) &&
			source.tile_class==Snapshot::TileClass::Clear && source.ground==Snapshot::GroundClass::Grass && source.density==3 && !source.snow && source.slope==0 &&
			foundation!=foundations.end() && !foundation->second->has_foundation;
		auto &part=selected?result.indexed:result.plain;part.faces.push_back(face);
		for(size_t corner=0;corner<3;++corner) {
			auto vertex=mesh.vertices[mesh.indices[3*i+corner]];
			if(selected) {
				const float x=vertex.position.x-float(face.x),z=vertex.position.z-float(face.y);
				if(x<0 || x>1 || z<0 || z>1 || vertex.position.y!=source.base_height*World3D::Coordinate::HEIGHT_SCALE || vertex.normal!=(511u<<10))return {};
				vertex.uv={uv_rect[0]+x*(uv_rect[2]-uv_rect[0]),uv_rect[1]+z*(uv_rect[3]-uv_rect[1])};
				vertex.tint={255,255,255,255};
			}
			const auto [at,added]=vertices[selected].emplace(std::bit_cast<std::array<uint32_t,8>>(vertex),uint32_t(part.vertices.size()));
			if(added)part.vertices.push_back(vertex);part.indices.push_back(at->second);
		}
	}
	return result;
}
}
#endif
