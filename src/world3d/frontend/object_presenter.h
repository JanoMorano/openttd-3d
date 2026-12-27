/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_OBJECT_PRESENTER_H
#define WORLD3D_FRONTEND_OBJECT_PRESENTER_H
#include "facility_geometry.h"
#include "facility_surface.h"
#include "geometry_detail.h"
#include "../snapshot/snapshot_builder.h"
#include "../backend/result.h"
namespace World3D::Frontend {
struct ObjectDraw {uint16_t ground=0,upper=0;bool ground_recolour=false,upper_recolour=false;};
struct ObjectAppearance {
	std::array<std::array<uint8_t,4>,32> colours{};
	std::array<ObjectDraw,4> objects{};
	std::array<std::array<ObjectDraw,4>,5> headquarters{};
	FacilitySurfaceBindings surfaces;
};
using ObjectPalette=std::array<std::array<float,4>,16>;
bool IsVoxelObject(const Snapshot::StructureRecord &);
Backend::Result<ObjectAppearance> ReadObjectAppearance(std::string_view);
std::optional<std::vector<FacilityModel>> BuildVoxelObjects(const Snapshot::WorldSnapshot &,const ObjectAppearance &,const ObjectPalette &,const GeometryView &view={});
}
#endif
