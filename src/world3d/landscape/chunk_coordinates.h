/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_CHUNK_COORDINATES_H
#define WORLD3D_LANDSCAPE_CHUNK_COORDINATES_H
#include "../coordinate.h"
#include "../snapshot/world_source.h"
namespace World3D::Landscape {
inline constexpr int32_t ChunkTiles=16;
using ChunkKey=Snapshot::ChunkAddress;
struct TileBounds {
	int64_t x0=0,y0=0,x1=0,y1=0;
	bool Contains(int64_t x,int64_t y) const { return x>=x0 && y>=y0 && x<x1 && y<y1; }
	bool operator==(const TileBounds &) const = default;
};
struct ChunkBounds { TileBounds core,apron; };
inline std::optional<TileCoordinate> CameraChunk(Vec3 position)
{
	if (!IsFinite(position)) return {};
	return WorldTransform::TileAt({position.x/ChunkTiles,0,position.z/ChunkTiles});
}
inline bool IsVoidNeighbor(int64_t x,int64_t y,uint32_t width,uint32_t height)
{
	return x<0 || y<0 || uint64_t(x)>=width || uint64_t(y)>=height;
}
inline std::optional<ChunkKey> TileOwner(int64_t x,int64_t y,uint32_t width,uint32_t height)
{
	if (IsVoidNeighbor(x,y,width,height)) return {};
	return ChunkKey{uint32_t(x/ChunkTiles),uint32_t(y/ChunkTiles)};
}
inline std::optional<ChunkBounds> BuildChunkBounds(ChunkKey key,uint32_t width,uint32_t height)
{
	const int64_t x=int64_t(key.x)*ChunkTiles,y=int64_t(key.y)*ChunkTiles;
	if (!width || !height || x>=width || y>=height) return {};
	const TileBounds core{x,y,std::min(x+ChunkTiles,int64_t(width)),std::min(y+ChunkTiles,int64_t(height))};
	return ChunkBounds{core,{core.x0-1,core.y0-1,core.x1+1,core.y1+1}};
}
}
#endif
