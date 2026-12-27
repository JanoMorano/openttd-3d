/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_VEGETATION_PRESENTER_H
#define WORLD3D_FRONTEND_VEGETATION_PRESENTER_H
#include "../landscape/tree_proxy.h"
#include "../backend/result.h"
#include "../content/catalog_pack.h"
#include "../math/screen_ray.h"
#include <memory>
#include <string_view>
#include <algorithm>
namespace World3D::Frontend {
/** Ultra keeps the original distance indices0..2; other profiles occupy separate banks. */
inline uint8_t VegetationModelIndex(uint8_t quality,uint8_t lod) {return (3-std::min<uint8_t>(quality,3))*3+std::min<uint8_t>(lod,2);}
struct VegetationVariant {
	uint8_t climate = 0, family = 0;
	float scale = 1, yaw = 0;
	std::array<float,3> tint{1,1,1};
};
struct VegetationAppearance {
	std::vector<std::array<std::shared_ptr<const Scene::MeshDescriptor>,12>> models=std::vector<std::array<std::shared_ptr<const Scene::MeshDescriptor>,12>>(14);
	bool by_type = false; ///< One catalog model per native tree type, then the snowy forms of types 12 to 19.
	std::array<VegetationVariant,41> types;
	std::array<float,7> growth_scales;
	std::array<std::array<float,3>,7> growth_tints;
};
struct VegetationHit { RenderObjectKey key; size_t ordinal; double distance; };
Backend::Result<std::shared_ptr<const VegetationAppearance>> ReadVegetationAppearance(std::string_view mapping, std::array<std::string_view,3> packs);
/** Same trees with catalog shapes and pictures; far away they lose detail but keep the colours of their pictures. */
std::shared_ptr<const VegetationAppearance> CatalogVegetation(const VegetationAppearance &, const Content::CatalogPack &);
std::optional<Landscape::TreeProxy> BuildVoxelVegetation(const Landscape::LandscapeChunkInput &, uint8_t climate, const VegetationAppearance &);
std::optional<Bounds3> VegetationBounds(const VegetationAppearance &, size_t group, uint8_t lod, const Scene::InstanceDescriptor &);
std::optional<VegetationHit> PickVoxelVegetation(const VegetationAppearance &, const Landscape::TreeProxy &, uint8_t lod, const Ray3 &);
}
#endif
