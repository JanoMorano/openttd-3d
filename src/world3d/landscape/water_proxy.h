/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_WATER_PROXY_H
#define WORLD3D_LANDSCAPE_WATER_PROXY_H
#include "chunk_input.h"
#include "../coordinate.h"
#include "terrain_mesher.h"
#include "../scene/material_descriptor.h"
namespace World3D::Landscape {
inline std::optional<TerrainMesh> BuildWaterProxy(const LandscapeChunkInput &input)
{
	TerrainMesh mesh; std::map<std::pair<uint32_t,uint32_t>,const Snapshot::TerrainRecord *> ordered;
	const auto bounds=BuildChunkBounds(input.Key(),input.Width(),input.Height());
	for (const auto &tile:input.Water()) if (bounds->core.Contains(tile.x,tile.y)) ordered.emplace(std::pair{tile.x,tile.y},&tile);
	constexpr std::array<uint8_t,16> coast{1,2,3,4,6,7,8,9,11,12,13,14,23,27,29,30};
	for (const auto &[position,record]:ordered) {
		const auto &tile=*record; const float level=tile.base_height*World3D::Coordinate::HEIGHT_SCALE;
		const bool river=tile.water==Snapshot::WaterClass::River;
		if (tile.water!=Snapshot::WaterClass::Sea && tile.water!=Snapshot::WaterClass::Canal && !river) return {};
		if (tile.coast) {if(tile.water!=Snapshot::WaterClass::Sea || std::find(coast.begin(),coast.end(),tile.slope)==coast.end())return {};}
		else if(tile.slope && (!river || (tile.slope!=3 && tile.slope!=6 && tile.slope!=9 && tile.slope!=12)))return {};
		const auto append=[&](Vec3 a,Vec3 b,Vec3 c) {
			mesh.faces.push_back({tile.key,tile.x,tile.y,false});
			for (auto p:{a,b,c}) { TerrainVertex v; v.position=p; v.uv={p.x,p.z}; const uint8_t tint=(tile.x+tile.y)%2?220:255; v.tint={tint,tint,255,255}; mesh.indices.push_back(uint32_t(mesh.vertices.size())); mesh.vertices.push_back(v); }
		};
		if (!tile.coast) {
			std::array<Vec3,4> corners; for (uint8_t c=0;c<4;++c) {corners[c]=WorldTransform::TileCorner(tile.x,tile.y,tile.base_height,tile.slope,c);if(river)corners[c].y+=1.f/512;}
			append(corners[0],corners[2],corners[1]); append(corners[0],corners[3],corners[2]);
		} else {
			const auto ground=BuildTerrain({&tile,1},input.Key(),input.Width(),input.Height()); if (!ground) return {};
			for (size_t i=0;i<ground->indices.size();i+=3) { const auto a=ground->vertices[ground->indices[i]].position,b=ground->vertices[ground->indices[i+1]].position,c=ground->vertices[ground->indices[i+2]].position; if(a.y==level && b.y==level && c.y==level) append(a,b,c); }
		}
	}
	return mesh;
}
inline Scene::MaterialDescriptor WaterProxyMaterial()
{
	Scene::MaterialDescriptor out; out.mode=Scene::MaterialMode::Transparent; out.base_colour={.05f,.3f,.6f,.72f}; out.roughness=.2f; out.cast_shadows=false; out.receive_shadows=false; return out;
}
}
#endif
