/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_CONSTRUCTION_TOOL_STATE_H
#define WORLD3D_CONSTRUCTION_TOOL_STATE_H
#include "../../tilehighlight_type.h"
#include "../../gfx_type.h"
#include <optional>
enum class SpecialMouseMode : uint8_t;
namespace World3D::Construction {
/** Owned observation, never an independent placement authority. */
struct WorldToolState {
	WindowClass owner;
	WindowNumber number;
	HighLightStyle style;
	ViewportPlaceMethod method;
	ViewportDragDropSelectionProcess process;
	SpecialMouseMode drag;
	Point start,end,size;
	std::vector<::CursorSprite> cursor;
	bool control=false,shift=false;
};
/** Original game/UI lock must be held, as for _thd and cursor reads. */
std::optional<WorldToolState> ReadWorldToolState();
}
#endif
