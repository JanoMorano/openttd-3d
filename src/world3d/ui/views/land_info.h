/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_LAND_INFO_H
#define WORLD3D_UI_LAND_INFO_H
#include "../../snapshot/openttd_snapshot_runtime.h"
#include "../../picking/pick_result.h"
#include "../../../tile_cmd.h"
#include <thread>
namespace World3D::UI {
struct LandInfo {
	RenderObjectKey key;
	uint64_t epoch = 0;
	Picking::PickTile tile;
	uint32_t height = 0;
	int elevation = 0;
	TileDesc description;
};
/** Construct/call on original game owner. Returned values never borrow pools. */
class NativeInfoQueries {
public:
	std::optional<LandInfo> ReadLandInfo(RenderObjectKey, uint64_t epoch) const;
	bool IsOwner() const { return std::this_thread::get_id() == this->owner; }
private:
	const std::thread::id owner = std::this_thread::get_id();
};
struct InspectionPresentation {
	std::optional<std::pair<RenderObjectKey,uint64_t>> identity;
	std::string title;
	std::vector<std::string> rows;
};
/** Original query and localized text, shared by the native host and fixture view. */
std::optional<InspectionPresentation> ReadInspectionPresentation(const NativeInfoQueries &,RenderObjectKey,uint64_t epoch);
}
#endif
