/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file terrain_mesh.h Terrain mesh generation independent of OpenGL. */

#ifndef WORLD3D_TERRAIN_MESH_H
#define WORLD3D_TERRAIN_MESH_H

#include "model.h"

namespace World3D {
Mesh BuildTileMesh(const TileSample &tile);
std::vector<Instance> BuildTileInstances(const TileSample &tile);
} // namespace World3D

#endif /* WORLD3D_TERRAIN_MESH_H */
