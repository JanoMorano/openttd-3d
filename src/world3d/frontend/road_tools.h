/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_ROAD_TOOLS_H
#define WORLD3D_FRONTEND_ROAD_TOOLS_H
#include "../picking/pick_result.h"
namespace World3D::Frontend {
enum class RoadOperation : uint8_t { BuildTile, Build, Remove, Convert };
/** Copied original arguments; halves and drag order are not camera directions. */
struct RoadIntent {
	Picking::PickTile start,end;
	RoadOperation operation=RoadOperation::Build;
	uint8_t type=0,axis=0,directions=0,bits=0;
	bool start_half=false,end_half=false,diagonal=false;
	auto operator<=>(const RoadIntent &) const = default;
};
bool ValidRoadIntent(const RoadIntent &);
}
#endif
