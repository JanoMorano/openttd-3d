/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_FACILITY_TOOLS_H
#define WORLD3D_FRONTEND_FACILITY_TOOLS_H
#include "../picking/pick_result.h"
#include <optional>
#include <vector>
namespace World3D::Frontend {
enum class FacilityOperation:uint8_t {RailStation,RemoveRailStation,RailWaypoint,RemoveRailWaypoint,RailDepot,RoadStop,RemoveRoadStop,RoadWaypoint,RemoveRoadWaypoint,RoadDepot,Dock,Buoy,ShipDepot,Airport,Lock,Demolish};
/** Original blue-selection offsets/extents, in tile units; not command authority. */
struct FacilityCoverage {
	int32_t left=0,top=0,extra_width=0,extra_height=0;
	auto operator<=>(const FacilityCoverage &) const = default;
};
/** Original command values only; terrain, availability and joining stay native. */
struct FacilityIntent {
	Picking::PickTile start,end;
	FacilityOperation operation=FacilityOperation::RailStation;
	uint8_t type=0,axis=0,direction=0,width=1,height=1,stop_type=0,layout=0;
	uint16_t spec_class=0,spec_index=0,station=UINT16_MAX;
	bool adjacent=false,drive_through=false,keep_rail=false,remove_road=false;
	std::optional<FacilityCoverage> coverage;
	auto operator<=>(const FacilityIntent &) const = default;
};
bool ValidFacilityIntent(const FacilityIntent &);
/** Read occupied native cells on the game owner; invalid shapes retain a bounded head marker. */
std::vector<Picking::PickTile> ReadNativeFacilityFootprint(const FacilityIntent &);
}
#endif
