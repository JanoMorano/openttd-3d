/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_LANDSCAPE_TOOLBAR_H
#define WORLD3D_UI_LANDSCAPE_TOOLBAR_H
#include "../frontend/placement.h"
#include "hover_presenter.h"
namespace World3D::UI {
inline constexpr uint32_t LandscapeToolControl = 8300;
/** Presentation state only: no native windows, map or command ownership. */
class LandscapeToolbar {
public:
	bool Route(const UiInputResult &, bool editor);
	Frontend::PlacementTool Current() const { return this->tool; }
	void Reset() { this->tool = {}; }
private:
	Frontend::PlacementTool tool;
};
Backend::Status AppendLandscapeToolbar(UiScene &, const Content::VoxelPack &, const LandscapeToolbar &,
	std::span<const TextRun>, bool editor, uint8_t scale = 1);
}
#endif
