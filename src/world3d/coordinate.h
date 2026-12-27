/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file coordinate.h The single OpenTTD-to-3D coordinate conversion. */

#ifndef WORLD3D_COORDINATE_H
#define WORLD3D_COORDINATE_H

#include "math/types.h"
#include <cstdint>
#include <optional>

namespace World3D::Coordinate {

static constexpr float TILE_SCALE = 1.0f;
static constexpr float HEIGHT_SCALE = 0.25f * TILE_SCALE; ///< One height level; the catalog pictures are drawn with the same step.

// Two-level steep corners plus the existing authored-object height allowance.
static constexpr float MAX_WORLD_HEIGHT = (UINT8_MAX + 2) * HEIGHT_SCALE + 2.25f;

Vec3 TileCorner(uint32_t tile_x, uint32_t tile_y, uint8_t base_height, uint8_t slope, uint8_t corner);
Vec3 TileCentre(uint32_t tile_x, uint32_t tile_y, float height);
Vec3 WorldPosition(int32_t x, int32_t y, int32_t z);

} // namespace World3D::Coordinate

namespace World3D {

/** Source pixel/sub-pixel coordinates: OpenTTD x/y horizontal, z vertical. */
struct OpenTTDPosition { float x; float y; float z; };
/** Signed tile-space location; not a map TileIndex or proof of map membership. */
struct TileCoordinate { int32_t x; int32_t y; };

namespace WorldTransform {

using Coordinate::TileCorner;
using Coordinate::TileCentre;
Vec3 FromOpenTTD(OpenTTDPosition position);
OpenTTDPosition ToOpenTTD(Vec3 position);
/** Floor x/z to tile coordinates, including negative camera/apron space. */
std::optional<TileCoordinate> TileAt(Vec3 position);

} // namespace WorldTransform
} // namespace World3D

#endif /* WORLD3D_COORDINATE_H */
