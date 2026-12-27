/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_TERRAFORM_TOOLS_H
#define WORLD3D_FRONTEND_TERRAFORM_TOOLS_H
#include "placement.h"
#include "../ui/construction_presenter.h"
namespace World3D::Frontend {
struct TerraformToolUpdate {
	std::optional<UI::ConstructionPreview> preview;
	std::optional<ConstructionResult> commit;
	bool estimate_only = false;
};
/** Original game owner under its normal lock; UI must route input first. */
class TerraformTools {
public:
	void Cancel() { this->gesture.Cancel(); }
	Backend::Result<TerraformToolUpdate> Route(const UI::UiInputResult &, const std::optional<Picking::PickResult> &,
		LandscapeTool, const PlacementContext &, SceneStamp, std::span<const PresentedPickTriangle>);
private:
	PlacementGesture gesture;
	UI::NativeConstructionPresenter presenter;
	ConstructionCommands commands;
	const std::thread::id owner = std::this_thread::get_id();
};
}
#endif
