/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_TERRAIN_MATERIAL_H
#define WORLD3D_LANDSCAPE_TERRAIN_MATERIAL_H
#include "../snapshot/schema.h"
#include "../scene/material_descriptor.h"
namespace World3D::Landscape {
enum class TerrainGround : uint8_t { Grass,Rough,Rocks,Fields,Desert,Shore,Diagnostic=255 };
struct TerrainMaterialKey {
	TerrainGround ground=TerrainGround::Diagnostic;
	uint8_t climate=0,density=0,field_type=0;
	bool snow=false,wall=false;
	uint32_t Code() const { return uint32_t(this->ground)|(uint32_t(this->climate)<<8)|(uint32_t(this->density)<<10)|(uint32_t(this->field_type)<<12)|(uint32_t(this->snow)<<16)|(uint32_t(this->wall)<<17); }
	bool operator==(const TerrainMaterialKey &) const = default;
};
inline TerrainMaterialKey ClassifyTerrainMaterial(const Snapshot::TerrainRecord &tile,uint8_t climate,bool wall=false)
{
	TerrainMaterialKey diagnostic; diagnostic.wall=wall; if (climate>3) return diagnostic;
	TerrainMaterialKey key; key.climate=climate; key.wall=wall;
	if (tile.tile_class==Snapshot::TileClass::Clear) {
		if (uint8_t(tile.ground)>4 || tile.density>3 || (tile.ground==Snapshot::GroundClass::Fields && (!tile.field_type || tile.field_type>9))) return diagnostic;
		key.ground=TerrainGround(tile.ground); key.density=tile.density; key.snow=tile.snow; key.field_type=tile.ground==Snapshot::GroundClass::Fields?tile.field_type:0;
		if(tile.ground==Snapshot::GroundClass::Rocks && tile.desert_zone)key.ground=TerrainGround::Desert;
	} else if (tile.tile_class==Snapshot::TileClass::Trees) {
		if (uint8_t(tile.tree_ground)>4 || tile.tree_density>3) return diagnostic;
		key.density=tile.tree_density;
		switch (tile.tree_ground) {
			case Snapshot::TreeGroundClass::Grass:key.ground=TerrainGround::Grass; break;
			case Snapshot::TreeGroundClass::Rough:key.ground=TerrainGround::Rough; break;
			case Snapshot::TreeGroundClass::Shore:key.ground=TerrainGround::Shore; break;
			case Snapshot::TreeGroundClass::SnowOrDesert:case Snapshot::TreeGroundClass::RoughSnow:
				key.ground=climate==2?TerrainGround::Desert:(tile.tree_ground==Snapshot::TreeGroundClass::RoughSnow?TerrainGround::Rough:TerrainGround::Grass); key.snow=climate!=2; break;
			default:return diagnostic;
		}
	} else {
		switch (tile.tile_class) {
			case Snapshot::TileClass::Railway:case Snapshot::TileClass::Road:case Snapshot::TileClass::House:case Snapshot::TileClass::Station:case Snapshot::TileClass::Industry:case Snapshot::TileClass::TunnelBridge:case Snapshot::TileClass::Object:key.ground=TerrainGround::Grass; key.density=3; break;
			case Snapshot::TileClass::Water:if (!tile.coast) return diagnostic; key.ground=TerrainGround::Shore; key.density=3; break;
			default:return diagnostic;
		}
	}
	return key;
}
/** Original texture-free linear palette for the functional slice,not final source sprites. */
inline Scene::MaterialDescriptor TerrainMaterial(const TerrainMaterialKey &key)
{
	Scene::MaterialDescriptor out; out.roughness=1;
	if (uint8_t(key.ground)>5 || key.climate>3 || key.density>3 || (key.ground==TerrainGround::Fields?(!key.field_type || key.field_type>9):key.field_type!=0)) { out.mode=Scene::MaterialMode::Emissive; out.base_colour={.9f,.05f,.8f,1}; return out; }
	using Colour=std::array<float,3>;
	constexpr std::array<Colour,4> grass{{{.28f,.55f,.16f},{.24f,.45f,.2f},{.3f,.6f,.1f},{.35f,.6f,.25f}}},soil{{{.32f,.22f,.12f},{.28f,.24f,.19f},{.43f,.28f,.12f},{.38f,.22f,.19f}}};
	constexpr Colour sand{.7f,.53f,.28f},snow{.82f,.88f,.9f},rock{.4f,.43f,.45f};
	constexpr std::array<Colour,9> fields{{{.3f,.2f,.1f},{.34f,.25f,.12f},{.25f,.4f,.1f},{.3f,.5f,.12f},{.4f,.55f,.14f},{.55f,.57f,.17f},{.66f,.55f,.2f},{.7f,.58f,.23f},{.52f,.36f,.15f}}};
	const auto blend=[](Colour a,Colour b,float t) { for (size_t i=0;i<3;++i) a[i]=a[i]*(1-t)+b[i]*t; return a; };
	Colour colour=grass[key.climate];
	switch (key.ground) {
		case TerrainGround::Grass:colour=blend(soil[key.climate],colour,key.density/3.f); break;
		case TerrainGround::Rough:for (auto &v:colour) v*=.8f; break;
		case TerrainGround::Rocks:colour=rock; break;
		case TerrainGround::Fields:colour=fields[key.field_type-1]; break;
		case TerrainGround::Desert:colour=blend(colour,sand,(key.density+1)/4.f); break;
		case TerrainGround::Shore:colour=blend(soil[key.climate],sand,.75f); break;
		default:break;
	}
	if (key.snow) colour=blend(colour,snow,(key.density+1)/4.f);
	if (key.wall) { colour=key.ground==TerrainGround::Rocks?rock:soil[key.climate]; if (key.ground==TerrainGround::Desert) colour=blend(colour,sand,.5f); for (auto &v:colour) v*=.8f; }
	out.base_colour={colour[0],colour[1],colour[2],1}; return out;
}
}
#endif
