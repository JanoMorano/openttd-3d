/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_TERRAIN_SKIRTS_H
#define WORLD3D_LANDSCAPE_TERRAIN_SKIRTS_H
#include "terrain_mesher.h"
#include "../coordinate.h"
namespace World3D::Landscape {
/** The profile of one clockwise tile edge; half-tile endpoints belong to this edge's side. */
inline std::optional<std::array<Vec3,2>> TerrainEdge(const Snapshot::TerrainRecord &source,const Snapshot::InfrastructureRecord *foundation,uint8_t edge)
{
	if (edge>=4 || (source.slope>14 && source.slope!=23 && source.slope!=27 && source.slope!=29 && source.slope!=30)) return {};
	auto tile=source;
	if (foundation && foundation->has_foundation) {
		if (foundation->key.IsValid() && foundation->key!=source.key) return {};
		tile.base_height=foundation->surface_base_height; tile.slope=foundation->surface_slope;
	}
	const auto slope=uint8_t(tile.slope&31); const bool half=tile.slope&32;
	if ((!half && tile.slope!=slope) || (slope>15 && slope!=23 && slope!=27 && slope!=29 && slope!=30)) return {};
	std::array<Vec3,2> points{WorldTransform::TileCorner(tile.x,tile.y,tile.base_height,tile.slope,edge),WorldTransform::TileCorner(tile.x,tile.y,tile.base_height,tile.slope,(edge+1)&3)};
	const uint8_t h=tile.slope>>6;
	if (half && (edge==h || ((edge+1)&3)==h)) for (auto &p:points) p.y=(tile.base_height+(slope&16?2:1))*World3D::Coordinate::HEIGHT_SCALE;
	return points;
}
inline std::optional<TerrainMesh> BuildTerrainSkirts(std::span<const Snapshot::TerrainRecord> tiles,ChunkKey key,uint32_t width,uint32_t height,std::span<const Snapshot::InfrastructureRecord> infrastructure={},uint8_t climate=0)
{
	const auto bounds=BuildChunkBounds(key,width,height); if (!bounds || width>4096 || height>4096) return {};
	using Position=std::pair<uint32_t,uint32_t>;
	std::map<Position,const Snapshot::TerrainRecord *> records; std::map<Position,const Snapshot::InfrastructureRecord *> foundations;
	for (const auto &tile:tiles) if (IsVoidNeighbor(tile.x,tile.y,width,height) || !bounds->apron.Contains(tile.x,tile.y) || !records.emplace(Position{tile.x,tile.y},&tile).second) return {};
	for (const auto &f:infrastructure) if (IsVoidNeighbor(f.x,f.y,width,height) || !bounds->apron.Contains(f.x,f.y) || !foundations.emplace(Position{f.x,f.y},&f).second) return {};
	const auto foundation=[&](Position p)->const Snapshot::InfrastructureRecord * { const auto it=foundations.find(p); return it==foundations.end()?nullptr:it->second; };
	TerrainMesh mesh; std::map<std::array<uint32_t,8>,uint32_t> vertices;
	TerrainFace face;
	const auto append=[&](Vec3 a,Vec3 b,Vec3 c,uint32_t material) {
		const Vec3 ab{b.x-a.x,b.y-a.y,b.z-a.z},ac{c.x-a.x,c.y-a.y,c.z-a.z}; const auto normal=PackTerrainNormal({ab.y*ac.z-ab.z*ac.y,0,ab.x*ac.y-ab.y*ac.x}); if (!normal) return;
		mesh.faces.push_back(face);
		for (auto p:{a,b,c}) { TerrainVertex vertex; vertex.position=p; vertex.normal=*normal; vertex.material=material; const auto [it,inserted]=vertices.emplace(std::bit_cast<std::array<uint32_t,8>>(vertex),uint32_t(mesh.vertices.size())); if (inserted) mesh.vertices.push_back(vertex); mesh.indices.push_back(it->second); }
	};
	constexpr int dx[]{1,0,-1,0},dy[]{0,1,0,-1};
	for (const auto &[position,record]:records) {
		const auto &tile=*record; if (!bounds->core.Contains(tile.x,tile.y) || tile.tile_class==Snapshot::TileClass::Void || (tile.tile_class==Snapshot::TileClass::Water && tile.slope==0)) continue;
		face={tile.key,tile.x,tile.y,true};
		const uint32_t material=0x80000000u|(uint32_t(climate)<<16)|(uint32_t(tile.snow)<<24)|uint32_t(tile.ground)|(uint32_t(tile.tree_ground)<<8);
		for (uint8_t edge=0;edge<4;++edge) {
			const auto own=TerrainEdge(tile,foundation(position),edge); if (!own) return {};
			Vec3 a=(*own)[0],b=(*own)[1],low_a{a.x,0,a.z},low_b{b.x,0,b.z};
			const int64_t nx=int64_t(tile.x)+dx[edge],ny=int64_t(tile.y)+dy[edge];
			if (!IsVoidNeighbor(nx,ny,width,height)) {
				const Position p{uint32_t(nx),uint32_t(ny)}; const auto it=records.find(p); if (it==records.end()) return {};
				if (it->second->tile_class!=Snapshot::TileClass::Void) {
					const auto neighbor=TerrainEdge(*it->second,foundation(p),(edge+2)&3); if (!neighbor) return {};
					low_a.y=(*neighbor)[1].y; low_b.y=(*neighbor)[0].y;
				}
			}
			const double da=double(a.y)-low_a.y,db=double(b.y)-low_b.y; if (da<=0 && db<=0) continue;
			if (da<0 || db<0) {
				Vec3 first=a,last=b,under_first=low_a,under_last=low_b;
				if (std::pair{first.x,first.z}>std::pair{last.x,last.z}) { std::swap(first,last); std::swap(under_first,under_last); }
				const double d0=double(first.y)-under_first.y,d1=double(last.y)-under_last.y,t=d0/(d0-d1);
				const double y=(double(first.y)*under_last.y-double(last.y)*under_first.y)/(double(first.y)-last.y-under_first.y+under_last.y);
				const Vec3 cut{float(first.x+(double(last.x)-first.x)*t),float(y),float(first.z+(double(last.z)-first.z)*t)};
				if (da<0) a=low_a=cut; else b=low_b=cut;
			}
			append(low_a,a,b,material); append(low_a,b,low_b,material);
		}
	}
	return mesh;
}
}
#endif
