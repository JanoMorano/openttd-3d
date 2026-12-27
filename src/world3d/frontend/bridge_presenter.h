/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_BRIDGE_PRESENTER_H
#define WORLD3D_FRONTEND_BRIDGE_PRESENTER_H
#include "rail_presenter.h"
namespace World3D::Frontend {
enum class BridgeForm:uint8_t { Wood,Slab,Truss,Suspension,Cantilever,Girder,Tube };
struct BridgeAppearance {
	std::array<std::array<std::array<uint8_t,4>,3>,13> colours;
	std::array<BridgeForm,13> forms;
};
Backend::Result<BridgeAppearance> ReadBridgeAppearance(std::string_view);
std::optional<Landscape::TerrainMesh> BuildVoxelStructures(const Landscape::LandscapeChunkInput &,const BridgeAppearance &,const RoadAppearance &,const RailAppearance &);
std::optional<Landscape::TerrainMesh> MaskVoxelTunnelPortals(const Landscape::LandscapeChunkInput &,const Landscape::TerrainMesh &);
}
#endif
