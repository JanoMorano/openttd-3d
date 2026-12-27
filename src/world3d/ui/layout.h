/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_LAYOUT_H
#define WORLD3D_UI_LAYOUT_H
#include "../math/types.h"
namespace World3D::UI {
enum class UiAnchor { TopLeft, TopRight, BottomLeft, BottomRight, Centre };
struct UiRect { float x, y, width, height; };
/** Top-left logical units; centre offsets are signed, edge offsets point inward. */
struct UiLayout {
	UiAnchor anchor = UiAnchor::TopLeft;
	float x = 0, y = 0, width = 0, height = 0;
	float depth = 0, thickness = 12; ///< +Z is nearer the viewer; thickness must stay positive.
};
struct UiView {
	Vec3 position, target;
	float vertical_fov = 45, near_plane = 1, far_plane = 65536;
};
}
#endif
