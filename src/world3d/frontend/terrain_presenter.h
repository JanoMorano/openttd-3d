/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_TERRAIN_PRESENTER_H
#define WORLD3D_FRONTEND_TERRAIN_PRESENTER_H
#include "../backend/result.h"
#include "../landscape/landscape_build.h"
#include <string_view>
namespace World3D::Frontend {
struct TerrainAppearance {
	using Colour = std::array<uint8_t, 4>;
	float base_depth = 0.5f;
	std::array<Colour, 4> grass{}, soil{};
	Colour rock{}, sand{}, snow{};
	std::array<Colour, 9> fields{};
};
Backend::Result<TerrainAppearance> ReadTerrainAppearance(std::string_view);
std::optional<Landscape::TerrainMesh> PaintVoxelTerrain(const Landscape::LandscapeChunkInput &,
	const Landscape::TerrainMesh &, uint8_t climate, const TerrainAppearance &);
}
#endif
