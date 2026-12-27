/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_CONSTRUCTION_COMMANDS_H
#define WORLD3D_FRONTEND_CONSTRUCTION_COMMANDS_H
#include "construction_intent.h"
#include "../../command_type.h"
#include <thread>
#include <optional>
namespace World3D::Frontend {
enum class ConstructionDisposition { Rejected, Failed, Estimated, Executed, Queued };
enum class ConstructionRejection { None, WrongThread, StaleWorld, WrongCompany, InvalidArguments };
struct ConstructionResult {
	ConstructionDisposition disposition = ConstructionDisposition::Rejected;
	ConstructionRejection rejection = ConstructionRejection::None;
	CommandCost cost{INVALID_STRING_ID};
	Money additional_cash{};
	std::optional<Picking::PickTile> error_tile;
	std::optional<Picking::PickTile> route_end; ///< Native tunnel query result, never guessed from terrain.
};
/** Native adapter. Construct and call on the game owner under its normal lock. */
class ConstructionCommands {
public:
	ConstructionResult QueryConstruction(const ConstructionIntent &) const;
	ConstructionResult CommitConstruction(const ConstructionIntent &) const;
private:
	ConstructionResult Dispatch(const ConstructionIntent &, bool estimate) const;
	ConstructionResult DispatchRoad(const RoadIntent &, bool estimate) const;
	ConstructionResult DispatchRail(const RailIntent &, bool estimate) const;
	ConstructionResult DispatchBridge(const BridgeIntent &, bool estimate) const;
	ConstructionResult DispatchFacility(const FacilityIntent &, bool estimate) const;
	const std::thread::id owner = std::this_thread::get_id();
};
}
#endif
