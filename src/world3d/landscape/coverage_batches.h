/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_COVERAGE_BATCHES_H
#define WORLD3D_LANDSCAPE_COVERAGE_BATCHES_H
#include "chunk_visibility.h"
#include <span>
#include <bit>
#include <set>
namespace World3D::Landscape {
struct CoverageBatch { ChunkKey origin; uint32_t span=1; bool operator==(const CoverageBatch &) const = default; };
inline bool Contains(const CoverageBatch &batch,ChunkKey key) { return key.x>=batch.origin.x && key.y>=batch.origin.y && uint64_t(key.x)<uint64_t(batch.origin.x)+batch.span && uint64_t(key.y)<uint64_t(batch.origin.y)+batch.span; }
inline std::optional<std::vector<CoverageBatch>> SelectCoverageBatches(std::span<const VisibleChunk> visible,uint32_t width,uint32_t height,size_t limit=256)
{
	if(!width || !height || width>MaximumMapTiles || height>MaximumMapTiles || limit<64 || limit>1024)return {};
	std::vector<VisibleChunk> ordered(visible.begin(),visible.end());std::set<ChunkKey> keys;
	for(const auto &v:ordered)if(!BuildChunkBounds(v.key,width,height) || !std::isfinite(v.distance_squared) || v.distance_squared<0 || !keys.insert(v.key).second)return {};
	std::sort(ordered.begin(),ordered.end(),[](const auto &a,const auto &b){return a.distance_squared!=b.distance_squared?a.distance_squared<b.distance_squared:a.key<b.key;});
	std::vector<CoverageBatch> leaves;if(ordered.empty())return leaves;
	leaves.push_back({{0,0},std::bit_ceil(std::max((width+15)/16,(height+15)/16))});
	for(const auto &v:ordered)for(;;) {
		const auto found=std::find_if(leaves.begin(),leaves.end(),[&](const auto &b){return Contains(b,v.key);});
		if(found==leaves.end() || found->span==1)break;
		const uint32_t half=found->span/2;std::vector<CoverageBatch> children;
		for(uint32_t y=0;y<2;++y)for(uint32_t x=0;x<2;++x) {CoverageBatch child{{found->origin.x+x*half,found->origin.y+y*half},half};if(std::any_of(ordered.begin(),ordered.end(),[&](const auto &entry){return Contains(child,entry.key);}))children.push_back(child);}
		if(leaves.size()-1+children.size()>limit)break;
		leaves.erase(found);leaves.insert(leaves.end(),children.begin(),children.end());
	}
	std::sort(leaves.begin(),leaves.end(),[](const auto &a,const auto &b){return std::tie(a.origin,a.span)<std::tie(b.origin,b.span);});return leaves;
}
}
#endif
