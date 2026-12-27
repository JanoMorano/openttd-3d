/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file indexed_coverage.h Owned indexed alpha inputs shared by presentation and picking. */
#ifndef WORLD3D_SCENE_INDEXED_COVERAGE_H
#define WORLD3D_SCENE_INDEXED_COVERAGE_H
#include "texture_descriptor.h"
#include "indexed_palette.h"
#include "material_descriptor.h"
#include <algorithm>

namespace World3D::Scene {
struct IndexedCoverage {
	TextureDescriptor indices;
	IndexedPaletteLut lut;
	float opacity=1,alpha_cutoff=0;
};
inline Backend::Result<IndexedCoverage> CreateIndexedCoverage(const TextureDescriptor &indices,const IndexedPaletteLut &lut,const MaterialDescriptor &material)
{
	/* The 32-bit pictures have no holes. */
	if (indices.format==TextureFormat::BC3_sRGB) return CreateIndexedCoverage({1,1,TextureFormat::R8_UNorm,{1}},lut,material);
	if (indices.format!=TextureFormat::R8_UNorm || !ValidateTextureDescriptor(indices) || !lut.source_epoch || !ValidateMaterialDescriptor(material)) {
		return Backend::Error(Backend::ErrorCategory::InvalidData,"invalid indexed coverage inputs");
	}
	return IndexedCoverage{indices,lut,material.base_colour[3],material.mode==MaterialMode::Cutout?material.alpha_cutoff:0};
}
inline Backend::Result<uint8_t> SampleIndexedAlpha(const IndexedCoverage &coverage,std::array<float,2> uv)
{
	const auto &indices=coverage.indices;
	if (indices.format!=TextureFormat::R8_UNorm || !ValidateTextureDescriptor(indices) || !coverage.lut.source_epoch ||
		!std::isfinite(coverage.opacity) || coverage.opacity<0 || coverage.opacity>1 ||
		!std::isfinite(coverage.alpha_cutoff) || coverage.alpha_cutoff<0 || coverage.alpha_cutoff>1 ||
		!std::isfinite(uv[0]) || !std::isfinite(uv[1])) {
		return Backend::Error(Backend::ErrorCategory::InvalidData,"invalid indexed coverage sample");
	}
	const auto x=std::min<std::size_t>(indices.width-1,std::size_t(double(std::clamp(uv[0],0.f,1.f))*indices.width));
	const auto y=std::min<std::size_t>(indices.height-1,std::size_t(double(std::clamp(uv[1],0.f,1.f))*indices.height));
	const uint8_t index=indices.bytes[y*indices.width+x];
	return index?coverage.lut.rgba[4*index+3]:uint8_t(0);
}
inline Backend::Result<bool> IndexedCoverageVisible(const IndexedCoverage &coverage,std::array<float,2> uv)
{
	const auto alpha=SampleIndexedAlpha(coverage,uv);if (!alpha) return alpha.GetError();
	const float effective=(alpha.Value()/255.f)*coverage.opacity;
	return effective>0 && effective>=coverage.alpha_cutoff;
}
}
#endif /* WORLD3D_SCENE_INDEXED_COVERAGE_H */
