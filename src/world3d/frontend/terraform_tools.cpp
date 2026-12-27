/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "terraform_tools.h"
namespace World3D::Frontend {
Backend::Result<TerraformToolUpdate> TerraformTools::Route(const UI::UiInputResult &input, const std::optional<Picking::PickResult> &hit,
	LandscapeTool tool, const PlacementContext &context, SceneStamp stamp, std::span<const PresentedPickTriangle> facets)
{
	if (this->owner != std::this_thread::get_id()) return Backend::Error(Backend::ErrorCategory::Internal,"terrain tools require native owner");
	if (!stamp.surface_generation || !stamp.scene_revision || !context.epoch || stamp.world_epoch != context.epoch || tool > LandscapeTool::Clear) {
		this->gesture.Cancel(); return Backend::Error(Backend::ErrorCategory::InvalidData,"terrain tool or frame rejected");
	}
	const auto update = this->gesture.Route(input,hit,{tool},context);
	TerraformToolUpdate out; out.estimate_only = update.estimate_only;
	if (!update.preview) return out;
	auto preview = this->presenter.Query(*update.preview,stamp,facets);
	if (!preview) { this->gesture.Cancel(); return preview.GetError(); }
	out.preview = std::move(preview.Value());
	if (update.submission && !update.estimate_only) out.commit = this->commands.CommitConstruction(out.preview->intent);
	return out;
}
}
