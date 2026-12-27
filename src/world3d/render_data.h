/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file render_data.h Immutable hand-off from the world controller to the renderer. */

#ifndef WORLD3D_RENDER_DATA_H
#define WORLD3D_RENDER_DATA_H

#include "model.h"

namespace World3D {

struct RenderFrame {
	std::shared_ptr<const SceneSnapshot> scene;
	std::array<float, 16> view_projection{};
	std::vector<Instance> moving_instances;
};

RenderFrame GetRenderFrame(float aspect);
std::vector<MovingObjectSample> InterpolateMovingObjects(std::span<const MovingObjectSample> previous, std::span<const MovingObjectSample> current, float alpha);

} // namespace World3D

#endif /* WORLD3D_RENDER_DATA_H */
