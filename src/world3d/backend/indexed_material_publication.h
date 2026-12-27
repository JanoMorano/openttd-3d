/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_BACKEND_INDEXED_MATERIAL_PUBLICATION_H
#define WORLD3D_BACKEND_INDEXED_MATERIAL_PUBLICATION_H
#include "material_resources.h"
#include "../scene/indexed_coverage.h"

namespace World3D::Backend {
struct IndexedMaterialPublication {
	MaterialHandle material;
	uint64_t native_material=0;
	Snapshot::PartPaletteContext context;
	std::shared_ptr<const Scene::IndexedCoverage> coverage;
};
inline Result<IndexedMaterialPublication> BuildIndexedMaterialPublication(MaterialResources &materials,TextureResources &textures,MaterialHandle material,const Snapshot::PaletteSample &sample,const Snapshot::PartPaletteContext &context,uint64_t expected_source_epoch)
{
	const auto info=materials.Info(material);if(!info)return info.GetError();
	if(!expected_source_epoch || sample.source_epoch!=expected_source_epoch || context.source_epoch!=expected_source_epoch || !context.key.IsValid())return Error(ErrorCategory::InvalidData,"indexed publication source mismatch");
	const auto &descriptor=info.Value().descriptor;
	if(!descriptor.texture || !descriptor.palette_texture)return Error(ErrorCategory::InvalidData,"indexed publication requires live texture pair");
	const auto native=materials.NativeTokenForSubmission(material);if(!native)return native.GetError();
	if(!native.Value())return Error(ErrorCategory::Unsupported,"indexed publication requires native material receipt");
	const auto indices=textures.Info(descriptor.texture);if(!indices)return indices.GetError();
	const auto palette=textures.Info(descriptor.palette_texture);if(!palette)return palette.GetError();
	const auto lut=Scene::ResolveIndexedPalette(sample,context);if(!lut)return lut.GetError();
	const auto &uploaded=palette.Value().descriptor;
	if(uploaded.width!=256 || uploaded.height!=1 || uploaded.format!=Scene::TextureFormat::RGBA8_sRGB || uploaded.bytes.size()!=lut.Value().rgba.size() || !std::equal(uploaded.bytes.begin(),uploaded.bytes.end(),lut.Value().rgba.begin()))return Error(ErrorCategory::InvalidData,"uploaded indexed palette differs from native source");
	const auto coverage=Scene::CreateIndexedCoverage(indices.Value().descriptor,lut.Value(),descriptor);if(!coverage)return coverage.GetError();
	return IndexedMaterialPublication{material,native.Value(),context,std::make_shared<const Scene::IndexedCoverage>(coverage.Value())};
}
}
#endif
