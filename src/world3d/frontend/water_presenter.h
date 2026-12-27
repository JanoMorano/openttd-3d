/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_WATER_PRESENTER_H
#define WORLD3D_FRONTEND_WATER_PRESENTER_H
#include "../landscape/water_proxy.h"
#include "../backend/result.h"
#include <string_view>
namespace World3D::Frontend {
struct WaterAppearance {
	using Colour = std::array<uint8_t, 4>;
	Colour sea{}, river{}, shallow{}, side{}, bank{}, bed{};
	float depth = .25f;
};
Backend::Result<WaterAppearance> ReadWaterAppearance(std::string_view);
std::optional<Landscape::TerrainMesh> BuildVoxelWater(const Landscape::LandscapeChunkInput &, const WaterAppearance &);
std::optional<Landscape::TerrainMesh> MaskWetTerrain(const Landscape::LandscapeChunkInput &, const Landscape::TerrainMesh &);
Scene::MaterialDescriptor VoxelWaterMaterial();
}
#endif
