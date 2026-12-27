/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "nature_tools.h"
namespace World3D::Frontend {
Backend::Result<NatureToolUpdate> NatureTools::Route(const UI::UiInputResult &input, const std::optional<Picking::PickResult> &hit,
	PlacementTool tool, const PlacementContext &context, SceneStamp stamp, std::span<const PresentedPickTriangle> facets)
{
	if (this->owner!=std::this_thread::get_id()) return Backend::Error(Backend::ErrorCategory::Internal,"nature tools require native owner");
	if (!stamp.surface_generation || !stamp.scene_revision || !context.epoch || stamp.world_epoch!=context.epoch ||
		(tool.kind!=LandscapeTool::None && tool.kind!=LandscapeTool::Clear && (tool.kind<LandscapeTool::Trees || tool.kind>LandscapeTool::Sea))) {
		this->gesture.Cancel(); return Backend::Error(Backend::ErrorCategory::InvalidData,"nature tool or frame rejected");
	}
	const auto update=this->gesture.Route(input,hit,tool,context);
	NatureToolUpdate out; out.estimate_only=update.estimate_only;
	if (!update.preview) return out;
	auto preview=this->presenter.Query(*update.preview,stamp,facets);
	if (!preview) { this->gesture.Cancel(); return preview.GetError(); }
	out.preview=std::move(preview.Value());
	if (update.submission && !update.estimate_only) out.commit=this->commands.CommitConstruction(out.preview->intent);
	return out;
}
}
