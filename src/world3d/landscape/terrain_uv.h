/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_TERRAIN_UV_H
#define WORLD3D_LANDSCAPE_TERRAIN_UV_H
#include "terrain_vertex.h"
namespace World3D::Landscape {
inline constexpr uint32_t TerrainWallRegion=1u<<31;
/** Attribute-only mapping; final atlas transforms bind per material region,not per chunk. */
inline std::optional<TerrainMesh> TerrainUV(const TerrainMesh &mesh)
{
	TerrainMesh out=mesh;
	for (auto &v:out.vertices) {
		const auto n=UnpackTerrainNormal(v.normal); if (!n || n->y<0 || !IsFinite(v.position)) return {};
		if (n->y>0) { v.uv={v.position.x,v.position.z}; v.material&=~TerrainWallRegion; }
		else {
			const double x=v.position.x,z=v.position.z;
			const double u=n->z==0?z:(n->x==0?x:(n->x*n->z<0?x+z:x-z)/std::sqrt(2.0));
			v.uv={float(u),float(double(v.position.y)*4)}; v.material|=TerrainWallRegion;
		}
		if (!std::isfinite(v.uv[0]) || !std::isfinite(v.uv[1])) return {};
	}
	return out;
}
}
#endif
