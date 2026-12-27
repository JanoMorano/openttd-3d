/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_CONSTRUCTION_INTENT_H
#define WORLD3D_FRONTEND_CONSTRUCTION_INTENT_H
#include "../picking/pick_result.h"
#include "road_tools.h"
#include "rail_tools.h"
#include "bridge_tools.h"
#include "facility_tools.h"
#include <variant>
namespace World3D::Frontend {
struct TerraformIntent { Picking::PickTile tile; uint8_t corners = 0; bool raise = true; auto operator<=>(const TerraformIntent &) const = default; };
enum class LevelAction : uint8_t { Level, Lower, Raise };
struct LevelIntent { Picking::PickTile start, end; bool diagonal = false; LevelAction mode = LevelAction::Level; auto operator<=>(const LevelIntent &) const = default; };
struct ClearIntent { Picking::PickTile start, end; bool diagonal = false; auto operator<=>(const ClearIntent &) const = default; };
struct TreeIntent { Picking::PickTile start, end; uint8_t type = 255; bool diagonal = false; auto operator<=>(const TreeIntent &) const = default; };
enum class WaterKind : uint8_t { Sea, Canal, River };
struct WaterIntent { Picking::PickTile start, end; WaterKind kind = WaterKind::Canal; bool diagonal = false; auto operator<=>(const WaterIntent &) const = default; };
using ConstructionAction = std::variant<TerraformIntent, LevelIntent, ClearIntent, TreeIntent, WaterIntent, RoadIntent, RailIntent, BridgeIntent, FacilityIntent>;
/** Owned arguments: a preview never gains authority to mutate native state. */
struct ConstructionIntent {
	uint64_t epoch = 0;
	uint8_t company = 255;
	ConstructionAction action;
	auto operator<=>(const ConstructionIntent &) const = default;
};
}
#endif
