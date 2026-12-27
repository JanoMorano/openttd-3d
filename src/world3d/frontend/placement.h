/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_PLACEMENT_H
#define WORLD3D_FRONTEND_PLACEMENT_H
#include "construction_intent.h"
#include "../ui/input.h"
namespace World3D::Frontend {
enum class LandscapeTool : uint8_t { None, Raise, Lower, Level, Clear, Trees, Canal, River, Sea };
struct PlacementTool {
	LandscapeTool kind = LandscapeTool::None;
	uint8_t tree_type = 255;
	auto operator<=>(const PlacementTool &) const = default;
};
struct PlacementContext {
	uint64_t epoch = 0;
	uint8_t company = 255;
	uint32_t width = 0, height = 0;
	bool freeform_edges = true;
	bool editor = false;
	auto operator<=>(const PlacementContext &) const = default;
};
std::optional<Picking::PickTile> ResolvePlacement(const Picking::PickResult &, PlacementTool, const PlacementContext &);
struct PlacementUpdate {
	std::optional<ConstructionIntent> preview, submission;
	bool estimate_only = false;
};
/** UI-first, owned gesture. Only its caller may query/commit returned intents. */
class PlacementGesture {
public:
	PlacementUpdate Route(const UI::UiInputResult &, const std::optional<Picking::PickResult> &, PlacementTool, const PlacementContext &);
	void Cancel();
	bool Captured() const { return this->start.has_value(); }
private:
	std::optional<Picking::PickTile> start;
	PlacementTool tool;
	PlacementContext context;
};
}
#endif
