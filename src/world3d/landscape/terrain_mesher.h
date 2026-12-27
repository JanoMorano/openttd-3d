/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_TERRAIN_MESHER_H
#define WORLD3D_LANDSCAPE_TERRAIN_MESHER_H
#include "terrain_vertex.h"
#include "../coordinate.h"
#include "chunk_coordinates.h"
#include "../snapshot/schema.h"
#include <span>
#include <bit>
#include <map>
namespace World3D::Landscape {
/** Owned CPU-only preparation. Apron records never emit core geometry. */
inline std::optional<TerrainMesh> BuildTerrain(std::span<const Snapshot::TerrainRecord> tiles,ChunkKey key,uint32_t width,uint32_t height,std::span<const Snapshot::InfrastructureRecord> infrastructure={})
{
	const auto bounds=BuildChunkBounds(key,width,height); if (!bounds || width>4096 || height>4096) return {};
	std::map<std::pair<uint32_t,uint32_t>,const Snapshot::TerrainRecord *> ordered;
	std::map<std::pair<uint32_t,uint32_t>,const Snapshot::InfrastructureRecord *> foundations;
	for (const auto &f:infrastructure) {
		if (IsVoidNeighbor(f.x,f.y,width,height) || !bounds->apron.Contains(f.x,f.y) || !foundations.emplace(std::pair{f.x,f.y},&f).second) return {};
	}
	for (const auto &tile:tiles) {
		if (IsVoidNeighbor(tile.x,tile.y,width,height) || !bounds->apron.Contains(tile.x,tile.y)) return {};
		if (bounds->core.Contains(tile.x,tile.y) && !ordered.emplace(std::pair{tile.x,tile.y},&tile).second) return {};
	}
	TerrainMesh mesh; std::map<std::array<uint32_t,8>,uint32_t> vertices;
	TerrainFace face;
	const auto append=[&](Vec3 a,Vec3 b,Vec3 c) {
		const Vec3 ab{b.x-a.x,b.y-a.y,b.z-a.z},ac{c.x-a.x,c.y-a.y,c.z-a.z};
		const auto normal=PackTerrainNormal({ab.y*ac.z-ab.z*ac.y,ab.z*ac.x-ab.x*ac.z,ab.x*ac.y-ab.y*ac.x});
		if (!normal) return; // Clipping can collapse a boundary triangle to a line.
		mesh.faces.push_back(face);
		for (const auto p:{a,b,c}) {
			TerrainVertex vertex; vertex.position=p; vertex.normal=*normal;
			const auto [found,inserted]=vertices.emplace(std::bit_cast<std::array<uint32_t,8>>(vertex),uint32_t(mesh.vertices.size()));
			if (inserted) mesh.vertices.push_back(vertex); mesh.indices.push_back(found->second);
		}
	};
	for (const auto &[position,record]:ordered) {
		auto tile=*record;
		face={tile.key,tile.x,tile.y,false};
		if (tile.tile_class==Snapshot::TileClass::Void || (tile.tile_class==Snapshot::TileClass::Water && tile.slope==0)) continue;
		if (tile.slope>14 && tile.slope!=23 && tile.slope!=27 && tile.slope!=29 && tile.slope!=30) return {};
		if (const auto f=foundations.find(position);f!=foundations.end() && f->second->has_foundation) {
			if (f->second->key.IsValid() && f->second->key!=tile.key) return {};
			tile.base_height=f->second->surface_base_height; tile.slope=f->second->surface_slope;
		}
		const uint8_t slope=tile.slope&31; const bool half=tile.slope&32;
		if ((!half && tile.slope!=slope) || (slope>15 && slope!=23 && slope!=27 && slope!=29 && slope!=30)) return {};
		std::array<Vec3,4> corners;
		for (uint8_t c=0;c<4;++c) corners[c]=WorldTransform::TileCorner(tile.x,tile.y,tile.base_height,tile.slope,c);
		const bool south_north=slope==1 || slope==4 || slope==5 || slope==11 || slope==14;
		const std::array<std::array<uint8_t,3>,2> triangles=south_north?std::array<std::array<uint8_t,3>,2>{{{0,3,1},{1,3,2}}}:std::array<std::array<uint8_t,3>,2>{{{0,2,1},{0,3,2}}};
		const uint8_t h=(tile.slope>>6)&3;
		const auto distance=[&](Vec3 p) { const float x=p.x-tile.x,z=p.z-tile.y; switch (h) { case 0:return x-z; case 1:return x+z-1; case 2:return z-x; default:return 1-x-z; } };
		for (const auto &triangle:triangles) {
			std::vector<Vec3> polygon{corners[triangle[0]],corners[triangle[1]],corners[triangle[2]]};
			if (half) {
				std::vector<Vec3> clipped;
				for (size_t i=0;i<polygon.size();++i) {
					const auto a=polygon[i],b=polygon[(i+1)%polygon.size()]; const float da=distance(a),db=distance(b);
					if (da<=0) clipped.push_back(a);
					if ((da<0 && db>0) || (da>0 && db<0)) { const float t=da/(da-db); clipped.push_back({a.x+t*(b.x-a.x),a.y+t*(b.y-a.y),a.z+t*(b.z-a.z)}); }
				}
				polygon=std::move(clipped);
			}
			for (size_t i=1;i+1<polygon.size();++i) append(polygon[0],polygon[i],polygon[i+1]);
		}
		if (half) {
			const float high=(tile.base_height+(slope&16?2:1))*World3D::Coordinate::HEIGHT_SCALE;
			const auto raised=[&](Vec3 p){ p.y=high; return p; };
			const auto a=corners[(h+3)&3],b=corners[(h+1)&3];
			append(raised(corners[h]),raised(a),raised(b));
			const Vec3 middle{(a.x+b.x)*.5f,(corners[south_north?1:0].y+corners[south_north?3:2].y)*.5f,(a.z+b.z)*.5f};
			const std::array edge{a,middle,b};
			face.wall=true;
			for (size_t i=0;i<2;++i) { append(edge[i],edge[i+1],raised(edge[i+1])); append(edge[i],raised(edge[i+1]),raised(edge[i])); }
		}
	}
	return mesh;
}
}
#endif
