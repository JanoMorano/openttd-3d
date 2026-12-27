/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_WATER_AIR_FACILITY_PRESENTER_H
#define WORLD3D_FRONTEND_WATER_AIR_FACILITY_PRESENTER_H
#include "facility_geometry.h"
#include "geometry_detail.h"
#include "../snapshot/snapshot_builder.h"
#include "../backend/result.h"
namespace World3D::Frontend {
struct WaterAirFacilityAppearance {std::array<std::array<uint8_t,4>,10> colours{};};
bool IsVoxelWaterAirFacility(const Snapshot::StructureRecord &);
Backend::Result<WaterAirFacilityAppearance> ReadWaterAirFacilityAppearance(std::string_view);
std::optional<std::vector<FacilityModel>> BuildVoxelWaterAirFacilities(const Snapshot::WorldSnapshot &,const WaterAirFacilityAppearance &,const GeometryView &view={});
}
#endif
