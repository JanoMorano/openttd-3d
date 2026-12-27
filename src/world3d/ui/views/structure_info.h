/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_STRUCTURE_INFO_H
#define WORLD3D_UI_STRUCTURE_INFO_H
#include "facility_info.h"
namespace World3D::UI {
enum class StructureInfoKind { Town, Industry, Object, Headquarters };
struct StructureInfo {
	RenderObjectKey key;
	uint64_t epoch = 0;
	Picking::PickTile tile;
	StructureInfoKind kind = StructureInfoKind::Object;
	uint32_t native_id = 0, population = 0, houses = 0;
	uint16_t type = 0;
	uint8_t owner = 0;
	TileDesc description;
	std::vector<InfoCargo> production;
};
std::optional<StructureInfo> ReadStructureInfo(const NativeInfoQueries &, RenderObjectKey, uint64_t epoch);
}
#endif
