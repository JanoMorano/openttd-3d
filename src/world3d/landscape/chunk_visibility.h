/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_CHUNK_VISIBILITY_H
#define WORLD3D_LANDSCAPE_CHUNK_VISIBILITY_H
#include "chunk_coordinates.h"
#include "../math/camera_matrices.h"
#include "../math/object_frustum.h"
#include <optional>
#include <vector>
#include <array>
#include <algorithm>
namespace World3D::Landscape {
inline constexpr uint32_t MaximumMapTiles=4096;
struct VisibleChunk { ChunkKey key; bool in_frustum=false; double distance_squared=0; bool operator==(const VisibleChunk &) const = default; };
/** @param margin Fraction of the clip volume selected beyond the exact view, 0 for the exact frustum. */
inline std::optional<std::vector<VisibleChunk>> SelectVisibleChunks(const CameraMatrices &camera,ClipDepth depth,uint32_t width,uint32_t height,float low,float high,double margin=0)
{
	if (!width || !height || width>MaximumMapTiles || height>MaximumMapTiles || !IsFinite(camera.position) || !IsFinite(camera.view_projection) || !std::isfinite(low) || !std::isfinite(high) || low>high) return {};
	if (depth!=ClipDepth::ZeroToOne && depth!=ClipDepth::MinusOneToOne) return {};
	if (!(margin>=0) || !std::isfinite(margin)) return {};
	const auto &m=camera.view_projection.values; std::array<std::array<double,4>,6> planes{}; const double widened=1+margin;
	for (size_t i=0;i<4;++i) {
		const double w=double(m[i*4+3])*widened;
		planes[0][i]=w+m[i*4]; planes[1][i]=w-m[i*4];
		planes[2][i]=w+m[i*4+1]; planes[3][i]=w-m[i*4+1];
		planes[4][i]=depth==ClipDepth::ZeroToOne?double(m[i*4+2])+double(m[i*4+3])*margin:w+m[i*4+2]; planes[5][i]=w-m[i*4+2];
	}
	std::array<double,6> tolerances{};
	for (size_t i=0;i<planes.size();++i) { const auto &p=planes[i]; const double length=std::hypot(p[0],p[1],p[2]); if (length==0 || !std::isfinite(length)) return {}; tolerances[i]=length*1e-6; }
	const uint32_t columns=(width+15)/ChunkTiles,rows=(height+15)/ChunkTiles;
	std::vector<uint8_t> flags(size_t(columns)*rows,0);
	for (uint32_t y=0;y<rows;++y) for (uint32_t x=0;x<columns;++x) {
		const auto bounds=BuildChunkBounds({x,y},width,height)->core; bool inside=true;
		for (size_t i=0;i<planes.size();++i) {
			const auto &p=planes[i]; const double maximum=p[0]*(p[0]>=0?bounds.x1:bounds.x0)+p[1]*(p[1]>=0?high:low)+p[2]*(p[2]>=0?bounds.y1:bounds.y0)+p[3];
			if (maximum< -tolerances[i]) { inside=false; break; }
		}
		if (inside) flags[size_t(y)*columns+x]=2;
	}
	for (uint32_t y=0;y<rows;++y) for (uint32_t x=0;x<columns;++x) if (flags[size_t(y)*columns+x]==2) {
		for (int dy=-1;dy<=1;++dy) for (int dx=-1;dx<=1;++dx) {
			const int nx=int(x)+dx,ny=int(y)+dy; if (nx<0 || ny<0 || nx>=int(columns) || ny>=int(rows)) continue;
			auto &flag=flags[size_t(ny)*columns+nx]; if (flag==0) flag=1;
		}
	}
	std::vector<VisibleChunk> result;
	for (uint32_t y=0;y<rows;++y) for (uint32_t x=0;x<columns;++x) if (const auto flag=flags[size_t(y)*columns+x]) {
		const auto bounds=BuildChunkBounds({x,y},width,height)->core;
		const double dx=(bounds.x0+bounds.x1)*.5-camera.position.x,dz=(bounds.y0+bounds.y1)*.5-camera.position.z,dy=(double(low)+high)*.5-camera.position.y;
		result.push_back({{x,y},flag==2,dx*dx+dy*dy+dz*dz});
	}
	std::sort(result.begin(),result.end(),[](const auto &a,const auto &b) { return a.distance_squared!=b.distance_squared?a.distance_squared<b.distance_squared:a.key<b.key; });
	return result;
}
/** Retains a banded selection while the exact view stays inside the band it was selected for. */
class ChunkSelectionBand {
	std::vector<VisibleChunk> selection;
	std::optional<ObjectFrustum> band;
	ClipDepth depth=ClipDepth::ZeroToOne;
	uint32_t width=0,height=0;
	float low=0,high=0;
	double margin=-1;
public:
	const std::vector<VisibleChunk> *Select(const CameraMatrices &camera,ClipDepth depth,uint32_t width,uint32_t height,float low,float high,double margin)
	{
		const bool compatible=this->band && this->depth==depth && this->width==width && this->height==height && this->low==low && this->high==high && this->margin==margin;
		if (compatible) {
			const auto corners=ObjectFrustum::Corners(camera.view_projection);
			if (corners && this->band->Contains(*corners)) return &this->selection;
		}
		auto selected=SelectVisibleChunks(camera,depth,width,height,low,high,margin);
		auto built=ObjectFrustum::Build(camera.view_projection,margin);
		if (!selected || !built) { this->band.reset(); return nullptr; }
		this->selection=std::move(*selected); this->band=std::move(built);
		this->depth=depth; this->width=width; this->height=height; this->low=low; this->high=high; this->margin=margin;
		return &this->selection;
	}
	void Clear() { this->selection.clear(); this->band.reset(); this->margin=-1; }
};
}
#endif
