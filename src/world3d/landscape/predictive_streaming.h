/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_PREDICTIVE_STREAMING_H
#define WORLD3D_LANDSCAPE_PREDICTIVE_STREAMING_H
#include "chunk_visibility.h"
#include <span>
#include <stdexcept>
#include <set>
namespace World3D::Landscape {
class PredictiveStreaming {
public:
	explicit PredictiveStreaming(size_t limit=256) : limit(limit) { if (limit<64 || limit>1024) throw std::invalid_argument("resident limit outside64..1024"); }
	std::optional<ChunkKey> Update(std::span<const VisibleChunk> base,Vec3 position,Vec3 velocity,double seconds,uint32_t width,uint32_t height)
	{
		if (!IsFinite(position) || !IsFinite(velocity) || !std::isfinite(seconds) || seconds<0 || !width || !height || width>MaximumMapTiles || height>MaximumMapTiles) throw std::invalid_argument("invalid prefetch input");
		std::set<ChunkKey> keys;
		for (const auto &entry:base) if (!BuildChunkBounds(entry.key,width,height) || !keys.insert(entry.key).second) throw std::invalid_argument("invalid prefetch chunk set");
		if (keys.empty() || keys.size()>=this->limit) { this->leading.reset(); this->stopped_seconds=0; return {}; }
		if (this->leading) {
			bool adjacent=false; for (const auto &key:keys) if (std::abs(int(key.x)-int(this->leading->x))+std::abs(int(key.y)-int(this->leading->y))==1) adjacent=true;
			if (!adjacent || keys.contains(*this->leading) || !BuildChunkBounds(*this->leading,width,height)) this->leading.reset();
		}
		if (std::hypot(double(velocity.x),double(velocity.z))<=ChunkTiles*.5) {
			this->stopped_seconds=std::min(.5,this->stopped_seconds+seconds); if (this->stopped_seconds>=.5) this->leading.reset(); return this->leading;
		}
		this->stopped_seconds=0; this->leading.reset(); double nearest=INFINITY;
		const bool x_axis=std::abs(velocity.x)>=std::abs(velocity.z); const int dx=x_axis?(velocity.x>0?1:-1):0,dy=x_axis?0:(velocity.z>0?1:-1);
		for (const auto &key:keys) {
			const int x=int(key.x)+dx,y=int(key.y)+dy; if (x<0 || y<0) continue;
			const ChunkKey candidate{uint32_t(x),uint32_t(y)}; if (keys.contains(candidate)) continue;
			const auto bounds=BuildChunkBounds(candidate,width,height); if (!bounds) continue;
			const double cx=(bounds->core.x0+bounds->core.x1)*.5-position.x,cy=(bounds->core.y0+bounds->core.y1)*.5-position.z,distance=cx*cx+cy*cy;
			if (!this->leading || distance<nearest || (distance==nearest && candidate<*this->leading)) { this->leading=candidate; nearest=distance; }
		}
		return this->leading;
	}
private:
	size_t limit;
	std::optional<ChunkKey> leading;
	double stopped_seconds=0;
};
}
#endif
