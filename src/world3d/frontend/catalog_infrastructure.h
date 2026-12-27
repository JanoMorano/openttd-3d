/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file catalog_infrastructure.h Roads, rails, crossings, bridges and tunnels from catalog models. */
#ifndef WORLD3D_FRONTEND_CATALOG_INFRASTRUCTURE_H
#define WORLD3D_FRONTEND_CATALOG_INFRASTRUCTURE_H
#include "../content/catalog_pack.h"
#include "../landscape/road_proxy.h"
#include <optional>
namespace World3D::Frontend {
/** Height of a tile's surface, foundations included; flat water lies at its base height. */
class TileSurface {
	Landscape::TerrainMesh mesh;
	float x=0,y=0,base=0;
	bool flat=true;
public:
	/** Nothing for a slope the game does not have. */
	static std::optional<TileSurface> Of(const Snapshot::TerrainRecord &,const Snapshot::InfrastructureRecord *,uint32_t width,uint32_t height);
	/** Local coordinates; points outside the tile take the height of its edge. */
	float Height(float x,float z) const;
	bool Flat() const {return this->flat;}
};
/** Lower side of every overhead wire above the ground, within reach of a pantograph. */
inline constexpr float WIRE_HEIGHT=.47f;
/** The catalog hangs the tram wire far above any vehicle. Everything over the tracks is lowered together, posts included. */
inline float TramHeight(float y) {
	constexpr float TRACKS=.1f,CATALOG_WIRE=.573f;
	return y>TRACKS?TRACKS+(y-TRACKS)*(WIRE_HEIGHT-TRACKS)/(CATALOG_WIRE-TRACKS):y;
}
/** Native rail and road identifiers beyond the base set have no catalog model; such tiles are reported and stay empty. */
std::optional<Landscape::RoadProxy> BuildCatalogInfrastructure(const Landscape::LandscapeChunkInput &,const Content::CatalogPack &);
/** Opening of the catalog portal in the game's own hillside. */
std::optional<Landscape::TerrainMesh> MaskCatalogTunnelPortals(const Landscape::LandscapeChunkInput &,const Landscape::TerrainMesh &);
}
#endif
