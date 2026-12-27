/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_STATION_PRESENTER_H
#define WORLD3D_FRONTEND_STATION_PRESENTER_H
#include "../snapshot/snapshot_builder.h"
#include "../scene/mesh_descriptor.h"
#include "../backend/result.h"
#include "facility_geometry.h"
#include "geometry_detail.h"
namespace World3D::Frontend {
struct RailFacilityAppearance { std::array<std::array<uint8_t,4>,9> colours{}; };
using RailFacilityModel=FacilityModel;
bool IsVoxelRailFacility(const Snapshot::StructureRecord &);
Backend::Result<RailFacilityAppearance> ReadRailFacilityAppearance(std::string_view);
std::optional<std::vector<RailFacilityModel>> BuildVoxelRailFacilities(const Snapshot::WorldSnapshot &,const RailFacilityAppearance &,const GeometryView &view={});
}
#endif
