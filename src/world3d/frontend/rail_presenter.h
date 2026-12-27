/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_RAIL_PRESENTER_H
#define WORLD3D_FRONTEND_RAIL_PRESENTER_H
#include "../landscape/chunk_input.h"
#include "../landscape/terrain_vertex.h"
#include "../backend/result.h"
#include "road_presenter.h"
namespace World3D::Frontend {
/** Top of an ordinary or electric running rail above the ground, where wheels stand. */
inline constexpr float RAIL_HEAD_HEIGHT=.171875f;
struct RailAppearance {
	using Colour=std::array<uint8_t,4>;
	std::array<std::array<Colour,3>,4> colours{}; ///< Native base family: bed, sleeper/guide, running rail.
};
Backend::Result<RailAppearance> ReadRailAppearance(std::string_view);
std::optional<Landscape::TerrainMesh> BuildVoxelRails(const Landscape::LandscapeChunkInput &,const RailAppearance &);
/** Existing Infrastructure GPU component: keep roads/crossings and add native rails. */
std::optional<Landscape::RoadProxy> BuildVoxelInfrastructure(const Landscape::LandscapeChunkInput &,const RoadAppearance &,const RailAppearance &);
}
#endif
