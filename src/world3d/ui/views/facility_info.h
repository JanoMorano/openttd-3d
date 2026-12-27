/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_FACILITY_INFO_H
#define WORLD3D_UI_FACILITY_INFO_H
#include "land_info.h"
namespace World3D::UI {
struct InfoCargoLink { uint16_t station = UINT16_MAX; uint32_t amount = 0; auto operator<=>(const InfoCargoLink &) const = default; };
struct InfoCargo {
	uint8_t type = 0;
	uint32_t amount = 0;
	uint8_t status = 0, rating = 0;
	uint16_t link_graph = UINT16_MAX, node = UINT16_MAX;
	std::vector<InfoCargoLink> next_hops{};
	auto operator<=>(const InfoCargo &) const = default;
};
struct InfoIndustryLink { uint16_t industry = UINT16_MAX; uint32_t distance = 0; auto operator<=>(const InfoIndustryLink &) const = default; };
enum class FacilityKind { Station, Depot, Hangar };
struct FacilityInfo {
	RenderObjectKey key;
	uint64_t epoch = 0, lifetime = 0;
	Picking::PickTile tile;
	uint32_t native_id = 0;
	FacilityKind kind = FacilityKind::Station;
	uint8_t owner = 0, facilities = 0, vehicle_type = 255;
	std::vector<InfoCargo> cargo;
	std::vector<Picking::PickTile> catchment;
	std::vector<InfoIndustryLink> industries;
};
std::optional<FacilityInfo> ReadFacilityInfo(const NativeInfoQueries &, RenderObjectKey, uint64_t epoch);
}
#endif
