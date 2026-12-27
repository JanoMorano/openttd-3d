/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_BRIDGE_TOOLS_H
#define WORLD3D_FRONTEND_BRIDGE_TOOLS_H
#include "../picking/pick_result.h"
#include <optional>
namespace World3D::Frontend {
enum class BridgeOperation:uint8_t { Build,Tunnel,Remove };
struct BridgeIntent {
	Picking::PickTile start,end;
	BridgeOperation operation=BridgeOperation::Build;
	uint8_t transport=0,type=0,rail_type=0,road_type=63;
	auto operator<=>(const BridgeIntent &) const = default;
};
bool ValidBridgeIntent(const BridgeIntent &);
/** Original sorted/scrolled row under the GUI cursor, no new selection state. */
std::optional<BridgeIntent> ReadOriginalBridgeSelection();
uint8_t LastOriginalBridgeType(uint8_t transport);
}
#endif
