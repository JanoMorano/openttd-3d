/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_ROAD_PRESENTER_H
#define WORLD3D_FRONTEND_ROAD_PRESENTER_H
#include "../landscape/road_proxy.h"
#include "../backend/result.h"
namespace World3D::Frontend {
struct RoadAppearance {
	std::array<std::array<uint8_t,4>,3> colours;
	std::array<std::array<uint8_t,4>,5> details{{{158,166,174,255},{74,80,85,255},{224,157,48,255},{231,220,179,255},{204,58,43,255}}};
	bool extended = false;
};
Backend::Result<RoadAppearance> ReadRoadAppearance(std::string_view);
std::optional<Landscape::RoadProxy> BuildVoxelRoads(const Landscape::LandscapeChunkInput &,const RoadAppearance &);
/** Append solid crossing equipment from the native device state. */
bool AppendVoxelCrossings(const Landscape::LandscapeChunkInput &,const RoadAppearance &,Landscape::TerrainMesh &);
}
#endif
