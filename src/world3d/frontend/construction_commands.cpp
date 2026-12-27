/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "construction_commands.h"
#include "../snapshot/openttd_snapshot_runtime.h"
#include "../../command_func.h"
#include "../../terraform_cmd.h"
#include "../../landscape_cmd.h"
#include "../../tree_cmd.h"
#include "../../water_cmd.h"
#include "../../company_func.h"
#include "../../network/network.h"
#include "../../genworld.h"
namespace World3D::Frontend {
ConstructionResult ConstructionCommands::QueryConstruction(const ConstructionIntent &intent) const { return this->Dispatch(intent, true); }
ConstructionResult ConstructionCommands::CommitConstruction(const ConstructionIntent &intent) const { return this->Dispatch(intent, false); }
ConstructionResult ConstructionCommands::Dispatch(const ConstructionIntent &intent, bool estimate) const
{
	const auto reject = [](ConstructionRejection reason) { return ConstructionResult{ConstructionDisposition::Rejected, reason, CMD_ERROR}; };
	if (std::this_thread::get_id() != this->owner) return reject(ConstructionRejection::WrongThread);
	if (!intent.epoch || intent.epoch != Snapshot::CurrentSourceKey(RenderObjectCategory::Tile, 0).generation) return reject(ConstructionRejection::StaleWorld);
	if (intent.company != _local_company.base() || _current_company != _local_company) return reject(ConstructionRejection::WrongCompany);
	const auto valid_tile = [](Picking::PickTile p) { return p.x < Map::SizeX() && p.y < Map::SizeY(); };
	const bool valid = std::visit([&](const auto &action) {
		using T = std::decay_t<decltype(action)>;
		if constexpr (std::is_same_v<T, TerraformIntent>) {
			return valid_tile(action.tile) && action.corners <= 15;
		} else {
			if (!valid_tile(action.start) || !valid_tile(action.end)) return false;
			if constexpr (std::is_same_v<T, LevelIntent>) return action.mode <= LevelAction::Raise;
			if constexpr (std::is_same_v<T, WaterIntent>) return action.kind <= WaterKind::River;
			if constexpr (std::is_same_v<T, RoadIntent>) return ValidRoadIntent(action);
			if constexpr (std::is_same_v<T, RailIntent>) return ValidRailIntent(action);
			if constexpr (std::is_same_v<T, BridgeIntent>) return ValidBridgeIntent(action);
			if constexpr (std::is_same_v<T, FacilityIntent>) return ValidFacilityIntent(action);
			return true;
		}
	}, intent.action);
	if (!valid) return reject(ConstructionRejection::InvalidArguments);
	const bool queued = !estimate && _networking && !_generating_world;
	const auto tile = [](Picking::PickTile p) { return TileXY(p.x, p.y); };
	const auto result = [](auto native) {
		ConstructionResult value;
		value.cost = ExtractCommandCost(native);
		if constexpr (!std::is_same_v<decltype(native), CommandCost>) {
			value.additional_cash = std::get<1>(native);
			if constexpr (std::tuple_size_v<decltype(native)> == 3) {
				const auto location = std::get<2>(native);
				if (location != INVALID_TILE) value.error_tile = Picking::PickTile{TileX(location), TileY(location)};
			}
		}
		return value;
	};
	auto outcome = std::visit([&](const auto &action) -> ConstructionResult {
		using T = std::decay_t<decltype(action)>;
		if constexpr (std::is_same_v<T, TerraformIntent>) {
			return result(Command<Commands::TerraformLand>::PostFromFrontend(estimate, tile(action.tile), static_cast<Slope>(action.corners), action.raise));
		} else if constexpr (std::is_same_v<T, LevelIntent>) {
			return result(Command<Commands::LevelLand>::PostFromFrontend(estimate, tile(action.end), tile(action.start), action.diagonal, static_cast<LevelMode>(action.mode)));
		} else if constexpr (std::is_same_v<T, ClearIntent>) {
			return result(Command<Commands::ClearArea>::PostFromFrontend(estimate, tile(action.end), tile(action.start), action.diagonal));
		} else if constexpr (std::is_same_v<T, TreeIntent>) {
			return result(Command<Commands::PlantTree>::PostFromFrontend(estimate, tile(action.end), tile(action.start), action.type, action.diagonal));
		} else if constexpr (std::is_same_v<T, RoadIntent>) {
			return this->DispatchRoad(action,estimate);
		} else if constexpr (std::is_same_v<T, RailIntent>) {
			return this->DispatchRail(action,estimate);
		} else if constexpr (std::is_same_v<T, BridgeIntent>) {
			return this->DispatchBridge(action,estimate);
		} else if constexpr (std::is_same_v<T, FacilityIntent>) {
			return this->DispatchFacility(action,estimate);
		} else {
			return result(Command<Commands::BuildCanal>::PostFromFrontend(estimate, tile(action.end), tile(action.start), static_cast<WaterClass>(action.kind), action.diagonal));
		}
	}, intent.action);
	outcome.disposition = outcome.cost.Failed() ? ConstructionDisposition::Failed : estimate ? ConstructionDisposition::Estimated : queued ? ConstructionDisposition::Queued : ConstructionDisposition::Executed;
	return outcome;
}
}
