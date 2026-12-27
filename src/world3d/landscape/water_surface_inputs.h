/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_WATER_SURFACE_INPUTS_H
#define WORLD3D_LANDSCAPE_WATER_SURFACE_INPUTS_H
#include "../snapshot/schema.h"
#include <map>
#include <set>
#include <span>
#include <tuple>
namespace World3D::Landscape {
struct WaterSurfaceInput {
	Snapshot::TerrainRecord tile;bool lock=false;
	bool operator==(const WaterSurfaceInput &other) const {
		const auto fields=[](const auto &v){return std::tie(v.tile.key,v.tile.x,v.tile.y,v.tile.base_height,v.tile.slope,v.tile.tile_class,v.tile.water,v.tile.coast,v.lock);};return fields(*this)==fields(other);
	}
};
/** Exactly the owned fields used by voxel water/bed preparation, including apron. */
inline std::map<std::pair<uint32_t,uint32_t>,WaterSurfaceInput> BuildWaterSurfaceInputs(std::span<const Snapshot::TerrainRecord> terrain,std::span<const Snapshot::StructureRecord> structures) {
	std::set<std::pair<uint32_t,uint32_t>> locks;for(const auto &s:structures)if(s.kind==Snapshot::StructureClass::Lock)locks.emplace(s.x,s.y);
	std::map<std::pair<uint32_t,uint32_t>,WaterSurfaceInput> out;
	for(auto tile:terrain) {
		const bool lock=locks.contains({tile.x,tile.y});
		if(tile.tile_class==Snapshot::TileClass::Trees && tile.tree_ground==Snapshot::TreeGroundClass::Shore){tile.tile_class=Snapshot::TileClass::Water;tile.water=Snapshot::WaterClass::Sea;tile.coast=true;}
		if((tile.tile_class==Snapshot::TileClass::Station || tile.tile_class==Snapshot::TileClass::Industry) && tile.water!=Snapshot::WaterClass::Unknown)tile.tile_class=Snapshot::TileClass::Water;
		if(lock && uint8_t(tile.water)<=uint8_t(Snapshot::WaterClass::River))tile.water=Snapshot::WaterClass::Canal;
		const bool wet=tile.tile_class==Snapshot::TileClass::Water;Snapshot::TerrainRecord relevant{tile.key,tile.x,tile.y};relevant.tile_class=wet?Snapshot::TileClass::Water:tile.tile_class==Snapshot::TileClass::Void?Snapshot::TileClass::Void:Snapshot::TileClass::Clear;
		if(wet){relevant.base_height=tile.base_height;relevant.slope=tile.slope;relevant.water=tile.water;relevant.coast=tile.coast;}out.emplace(std::pair{tile.x,tile.y},WaterSurfaceInput{relevant,wet && lock});
	}return out;
}
}
#endif
