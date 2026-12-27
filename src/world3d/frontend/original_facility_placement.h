/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_ORIGINAL_FACILITY_PLACEMENT_H
#define WORLD3D_FRONTEND_ORIGINAL_FACILITY_PLACEMENT_H
#include "facility_tools.h"
#include "../../core/geometry_type.hpp"
/** Readonly copies adjacent to the original private native picker state. */
std::optional<World3D::Frontend::FacilityIntent> ReadOriginalRailFacilityPlacement(Point);
std::optional<World3D::Frontend::FacilityIntent> ReadOriginalRoadFacilityPlacement(Point);
std::optional<World3D::Frontend::FacilityIntent> ReadOriginalAirFacilityPlacement(Point);
std::optional<World3D::Frontend::FacilityIntent> ReadOriginalWaterFacilityPlacement(Point);
namespace World3D::Frontend {
void CopyOriginalFacilityCoverage(FacilityIntent &);
}
#endif
