/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file catalog_ground.h Catalog pictures of grass, soil, rocks, fields, snow, desert, shores and water on the game's own terrain. */
#ifndef WORLD3D_FRONTEND_CATALOG_GROUND_H
#define WORLD3D_FRONTEND_CATALOG_GROUND_H
#include "../content/catalog_pack.h"
#include "grass_terrain_parts.h"
#include <memory>
namespace World3D::Frontend {
class CatalogGround {
public:
	/** Nothing when the pack lacks one of the pictures. */
	static std::shared_ptr<const CatalogGround> Of(std::shared_ptr<const Content::CatalogPack>);
	/** Surfaces with a picture go to the indexed part; walls and unknown ground stay as they were. */
	std::optional<GrassTerrainParts> Terrain(const Landscape::LandscapeChunkInput &,const Landscape::TerrainMesh &,uint8_t climate) const;
	/** Water in one catalog material: pictures on top, the former colours on the banks and the bed. */
	std::optional<Landscape::TerrainMesh> Water(const Landscape::LandscapeChunkInput &,const Landscape::TerrainMesh &) const;
private:
	using Picture=const Content::CatalogMesh *;
	using Slopes=std::array<Picture,32>; ///< By native slope; a missing one is covered by the flat picture.
	std::shared_ptr<const Content::CatalogPack> pack;
	std::array<Picture,4> bare{},flat_grass{};
	Slopes grass{},shore{};
	std::array<Slopes,9> fields{};
	std::array<Slopes,8> rough{};
	std::array<Slopes,2> rocks{};
	Picture snow=nullptr,desert=nullptr;
	std::array<Picture,3> water{}; ///< Sea, canal, river.
	Picture Choose(const Snapshot::TerrainRecord &,const Snapshot::InfrastructureRecord *,uint8_t climate) const;
};
}
#endif
