/* OpenTTD-3D, GNU GPL version 2. */
#include "../../stdafx.h"
#include "rail_tools.h"
#include "construction_commands.h"
#include "../../command_func.h"
#include "../../rail_cmd.h"
namespace World3D::Frontend {
bool ValidRailIntent(const RailIntent &a)
{
	const bool no_track=a.track==to_underlying(Track::Invalid) && (a.operation==RailOperation::Signal || a.operation==RailOperation::RemoveSignal);
	if(a.operation>RailOperation::RemoveSignalDrag || (a.track>=6 && !no_track))return false;
	if((a.operation==RailOperation::BuildTile || a.operation==RailOperation::Build || a.operation==RailOperation::Convert) && a.type>=64)return false;
	if((a.operation==RailOperation::Signal || a.operation==RailOperation::SignalDrag) && (a.signal_type>=6 || a.signal_variant>=2 || a.cycle_start>=6 || a.cycle_stop>=6))return false;
	if(a.operation==RailOperation::BuildTile || a.operation==RailOperation::RemoveTile || a.operation==RailOperation::Signal || a.operation==RailOperation::RemoveSignal)return a.start==a.end;
	return true;
}
ConstructionResult ConstructionCommands::DispatchRail(const RailIntent &a,bool estimate) const
{
	const auto start=TileXY(a.start.x,a.start.y),end=TileXY(a.end.x,a.end.y);const auto track=static_cast<Track>(a.track);const auto type=static_cast<RailType>(a.type);
	ConstructionResult out;
	switch(a.operation) {
		case RailOperation::BuildTile:out.cost=Command<Commands::BuildRail>::PostFromFrontend(estimate,end,type,track,a.auto_remove_signals);break;
		case RailOperation::Build:out.cost=Command<Commands::BuildRailLong>::PostFromFrontend(estimate,end,start,type,track,a.auto_remove_signals,a.fail_on_obstacle);break;
		case RailOperation::RemoveTile:out.cost=Command<Commands::RemoveRail>::PostFromFrontend(estimate,end,track);break;
		case RailOperation::Remove:out.cost=Command<Commands::RemoveRailLong>::PostFromFrontend(estimate,end,start,track);break;
		case RailOperation::Convert:out.cost=Command<Commands::ConvertRail>::PostFromFrontend(estimate,end,start,type,a.diagonal);break;
		case RailOperation::Signal:out.cost=Command<Commands::BuildSignal>::PostFromFrontend(estimate,start,track,static_cast<SignalType>(a.signal_type),static_cast<SignalVariant>(a.signal_variant),a.convert_signal,a.skip_existing,a.control,static_cast<SignalType>(a.cycle_start),static_cast<SignalType>(a.cycle_stop),a.direction_cycles,a.signals_copy);break;
		case RailOperation::RemoveSignal:out.cost=Command<Commands::RemoveSignal>::PostFromFrontend(estimate,start,track);break;
		case RailOperation::SignalDrag:out.cost=Command<Commands::BuildSignalLong>::PostFromFrontend(estimate,start,end,track,static_cast<SignalType>(a.signal_type),static_cast<SignalVariant>(a.signal_variant),a.mode,a.autofill,a.minimise_gaps,a.signal_density);break;
		case RailOperation::RemoveSignalDrag:out.cost=Command<Commands::RemoveSignalLong>::PostFromFrontend(estimate,start,end,track,a.autofill);break;
	}
	return out;
}
}
