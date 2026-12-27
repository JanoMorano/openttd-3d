/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_TERRAIN_SEMANTICS_H
#define WORLD3D_LANDSCAPE_TERRAIN_SEMANTICS_H
#include "terrain_vertex.h"
#include "../coordinate.h"
#include "chunk_coordinates.h"
#include "../scene/semantic_ids.h"
#include "../snapshot/schema.h"
#include <map>
namespace World3D::Landscape {
/** Coarse height only; each triangle still belongs to an actual copied tile. */
inline std::optional<TerrainMesh> BuildTerrainProxy(std::span<const Snapshot::TerrainRecord> tiles,ChunkKey key,uint32_t width,uint32_t height)
{
	const auto bounds=BuildChunkBounds(key,width,height); if (!bounds || width>4096 || height>4096) return {};
	using Position=std::pair<uint32_t,uint32_t>; std::map<Position,const Snapshot::TerrainRecord *> core;
	uint8_t minimum=255; bool found=false;
	for (const auto &tile:tiles) {
		if (IsVoidNeighbor(tile.x,tile.y,width,height) || !bounds->apron.Contains(tile.x,tile.y)) return {};
		if (!bounds->core.Contains(tile.x,tile.y)) continue;
		if (!tile.key.IsValid() || tile.key.category!=RenderObjectCategory::Tile || !core.emplace(Position{tile.x,tile.y},&tile).second) return {};
		if (tile.tile_class!=Snapshot::TileClass::Void) { minimum=std::min(minimum,tile.base_height); found=true; }
	}
	if (core.size()!=size_t(bounds->core.x1-bounds->core.x0)*(bounds->core.y1-bounds->core.y0)) return {};
	TerrainMesh out; std::map<Position,uint32_t> vertices; const auto normal=PackTerrainNormal({0,1,0});
	const auto vertex=[&](uint32_t x,uint32_t y) { const auto [it,added]=vertices.emplace(Position{x,y},uint32_t(out.vertices.size())); if (added) { TerrainVertex v; v.position={float(x),(found?minimum:0)*World3D::Coordinate::HEIGHT_SCALE,float(y)}; v.normal=*normal; v.uv={float(x),float(y)}; out.vertices.push_back(v); } return it->second; };
	for (const auto &[position,tile]:core) {
		const auto [x,y]=position; const std::array indices{vertex(x,y),vertex(x+1,y),vertex(x+1,y+1),vertex(x,y+1)};
		for (auto index:{0,2,1,0,3,2}) out.indices.push_back(indices[index]);
		out.faces.push_back({tile->key,x,y,false}); out.faces.push_back({tile->key,x,y,false});
	}
	return out;
}
/** Triangle order/positions pair immutable ownership with the actual displayed mesh. */
inline std::optional<std::vector<Scene::SemanticPrimitive>> TerrainSemantics(const TerrainMesh &geometry,const Scene::MeshDescriptor &displayed,const Scene::MaterialDescriptor &material)
{
	if (geometry.indices.empty() && geometry.vertices.empty() && geometry.faces.empty() && displayed.indices.empty() && displayed.positions.empty()) return std::vector<Scene::SemanticPrimitive>{};
	if (!Scene::ValidateMeshDescriptor(displayed) || !Scene::ValidateMaterialDescriptor(material) || material.texture || geometry.indices.size()!=displayed.indices.size() || geometry.faces.size()*3!=geometry.indices.size()) return {};
	std::map<RenderObjectKey,Scene::MeshDescriptor> groups; std::map<RenderObjectKey,std::pair<uint32_t,uint32_t>> owners;
	for (size_t i=0;i<geometry.indices.size();i+=3) {
		const auto &face=geometry.faces[i/3]; if (!face.owner.IsValid() || face.owner.category!=RenderObjectCategory::Tile) return {};
		const auto [owner,inserted]=owners.emplace(face.owner,std::pair{face.x,face.y}); if (!inserted && owner->second!=std::pair{face.x,face.y}) return {};
		auto &out=groups[face.owner];
		for (size_t j=0;j<3;++j) {
			const auto index=geometry.indices[i+j],source=displayed.indices[i+j]; if (index>=geometry.vertices.size()) return {};
			const auto p=geometry.vertices[index].position,q=displayed.positions[source];
			if (p.x!=q.x || p.y!=q.y || p.z!=q.z || p.x<face.x || p.x>double(face.x)+1 || p.z<face.y || p.z>double(face.y)+1) return {};
			if (out.positions.empty()) out.bounds={q,q}; else { out.bounds.min={std::min(out.bounds.min.x,q.x),std::min(out.bounds.min.y,q.y),std::min(out.bounds.min.z,q.z)}; out.bounds.max={std::max(out.bounds.max.x,q.x),std::max(out.bounds.max.y,q.y),std::max(out.bounds.max.z,q.z)}; }
			out.indices.push_back(uint32_t(out.positions.size())); out.positions.push_back(q); out.normals.push_back(displayed.normals[source]); out.uv0.push_back(displayed.uv0[source]); out.colours.push_back(displayed.colours[source]); out.company_mask.push_back(displayed.company_mask[source]); if (!displayed.tangents.empty()) out.tangents.push_back(displayed.tangents[source]);
		}
	}
	std::vector<Scene::SemanticPrimitive> result; for (auto &[key,mesh]:groups) { Scene::SemanticPrimitive primitive; primitive.mesh=std::make_shared<const Scene::MeshDescriptor>(std::move(mesh)); primitive.material=material; primitive.instance.object_id=key; primitive.layer=Scene::RenderLayer::Terrain; result.push_back(std::move(primitive)); } return result;
}
}
#endif
