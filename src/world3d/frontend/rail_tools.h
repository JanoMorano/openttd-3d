/* OpenTTD-3D, GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_RAIL_TOOLS_H
#define WORLD3D_FRONTEND_RAIL_TOOLS_H
#include "../picking/pick_result.h"
namespace World3D::Frontend {
enum class RailOperation:uint8_t {BuildTile,Build,RemoveTile,Remove,Convert,Signal,RemoveSignal,SignalDrag,RemoveSignalDrag};
/** Original snapped track/drag and signal arguments, not camera directions. */
struct RailIntent {
	Picking::PickTile start,end;
	RailOperation operation=RailOperation::BuildTile;
	uint8_t type=0,track=0,signal_type=0,signal_variant=0,cycle_start=0,cycle_stop=3,direction_cycles=0,signals_copy=0,signal_density=2;
	bool auto_remove_signals=false,fail_on_obstacle=false,diagonal=false,convert_signal=false,skip_existing=false,control=false,mode=false,autofill=false,minimise_gaps=false;
	auto operator<=>(const RailIntent &) const = default;
};
bool ValidRailIntent(const RailIntent &);
}
#endif
