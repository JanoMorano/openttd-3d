/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "placement.h"
#include "../coordinate.h"
namespace World3D::Frontend {
std::optional<Picking::PickTile> ResolvePlacement(const Picking::PickResult &hit, PlacementTool tool, const PlacementContext &context)
{
	if (!context.epoch || context.width < 2 || context.height < 2 || tool.kind == LandscapeTool::None || tool.kind > LandscapeTool::Sea ||
		!Picking::ValidPick(hit) || (hit.key.category == RenderObjectCategory::Tile && hit.key.generation != context.epoch)) return {};
	const double x = double(hit.point.x) / Coordinate::TILE_SCALE, y = double(hit.point.z) / Coordinate::TILE_SCALE;
	if (x < 0 || y < 0 || x >= context.width || y >= context.height) return {};
	const double offset = tool.kind <= LandscapeTool::Level ? .5 : 0;
	const double tx = std::floor(x + offset), ty = std::floor(y + offset);
	if (tx >= context.width || ty >= context.height) return {};
	return Picking::PickTile{uint32_t(tx), uint32_t(ty)};
}
void PlacementGesture::Cancel() { this->start.reset(); }
PlacementUpdate PlacementGesture::Route(const UI::UiInputResult &route, const std::optional<Picking::PickResult> &hit, PlacementTool tool, const PlacementContext &context)
{
	if (route.consumed || route.cancel_world || route.pointer_over_ui || route.action || !route.world || tool.kind == LandscapeTool::None ||
		(this->start && (this->tool != tool || this->context != context))) { this->Cancel(); return {}; }
	const auto &event = *route.world;
	if (event.kind == UI::UiEventKind::FocusLost || (event.kind == UI::UiEventKind::KeyDown && event.key == UI::UiKey::Escape) ||
		(event.kind == UI::UiEventKind::Down && event.button != UI::UiButton::Left)) { this->Cancel(); return {}; }
	if (event.kind != UI::UiEventKind::Move && event.kind != UI::UiEventKind::Down && event.kind != UI::UiEventKind::Up) return {};
	if (event.kind == UI::UiEventKind::Up && (event.button != UI::UiButton::Left || !this->start)) return {};
	const auto end_hit = hit ? ResolvePlacement(*hit, tool, context) : std::nullopt;
	if (!end_hit) { if (event.kind == UI::UiEventKind::Up) this->Cancel(); return {}; }
	if (event.kind == UI::UiEventKind::Down) {
		if (this->start) return {}; // Never replace the origin on a duplicate down.
		this->start = *end_hit; this->tool = tool; this->context = context;
	}
	const auto start = this->start.value_or(*end_hit);
	auto end = *end_hit;
	// Original GUIPlaceProcDragXY makes the far border error location visible.
	if (!context.freeform_edges && tool.kind <= LandscapeTool::Clear) {
		if (end.x == context.width - 1) --end.x;
		if (end.y == context.height - 1) --end.y;
	}
	ConstructionIntent intent{context.epoch, context.company, TerraformIntent{}};
	switch (tool.kind) {
		case LandscapeTool::Raise: intent.action = LevelIntent{start, end, event.control, LevelAction::Raise}; break;
		case LandscapeTool::Lower: intent.action = LevelIntent{start, end, event.control, LevelAction::Lower}; break;
		case LandscapeTool::Level: intent.action = LevelIntent{start, end, event.control, LevelAction::Level}; break;
		case LandscapeTool::Clear: intent.action = ClearIntent{start, end, event.control}; break;
		case LandscapeTool::Trees: intent.action = TreeIntent{start, end, tool.tree_type, event.control}; break;
		case LandscapeTool::Canal: intent.action = WaterIntent{start, end, context.editor && event.control ? WaterKind::Sea : WaterKind::Canal, !context.editor && event.control}; break;
		case LandscapeTool::River: intent.action = WaterIntent{start, end, WaterKind::River, event.control}; break;
		case LandscapeTool::Sea: intent.action = WaterIntent{start, end, WaterKind::Sea, event.control}; break;
		default: this->Cancel(); return {};
	}
	PlacementUpdate update{intent, {}, event.shift};
	if (event.kind == UI::UiEventKind::Up) { update.submission = intent; this->Cancel(); }
	return update;
}
}
