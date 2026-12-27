/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file coordinate.cpp The single OpenTTD-to-3D coordinate conversion. */

#include "../stdafx.h"
#include "coordinate.h"

#include "../gfx_type.h"
#include "../landscape.h"
#include "../tile_type.h"
#include "../safeguards.h"

namespace World3D::Coordinate {

static uint8_t CornerHeight(uint8_t slope, uint8_t corner)
{
	return GetSlopeZInCorner(static_cast<Slope>(slope & 0x1F), static_cast<Corner>(corner));
}

Vec3 TileCorner(uint32_t tile_x, uint32_t tile_y, uint8_t base_height, uint8_t slope, uint8_t corner)
{
	static constexpr std::array<std::pair<float, float>, 4> offsets = {{
		{1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}, {0.0f, 0.0f},
	}};
	assert(corner < offsets.size());
	return {
		(tile_x + offsets[corner].first) * TILE_SCALE,
		(base_height + CornerHeight(slope, corner)) * HEIGHT_SCALE,
		(tile_y + offsets[corner].second) * TILE_SCALE,
	};
}

Vec3 TileCentre(uint32_t tile_x, uint32_t tile_y, float height)
{
	return {(tile_x + 0.5f) * TILE_SCALE, height * HEIGHT_SCALE, (tile_y + 0.5f) * TILE_SCALE};
}

Vec3 WorldPosition(int32_t x, int32_t y, int32_t z)
{
	return WorldTransform::FromOpenTTD({static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)});
}

} // namespace World3D::Coordinate

namespace World3D::WorldTransform {

Vec3 FromOpenTTD(OpenTTDPosition position)
{
	return {
		position.x / TILE_SIZE * Coordinate::TILE_SCALE,
		position.z / TILE_HEIGHT * Coordinate::HEIGHT_SCALE,
		position.y / TILE_SIZE * Coordinate::TILE_SCALE,
	};
}

OpenTTDPosition ToOpenTTD(Vec3 position)
{
	return {
		position.x / Coordinate::TILE_SCALE * TILE_SIZE,
		position.z / Coordinate::TILE_SCALE * TILE_SIZE,
		position.y / Coordinate::HEIGHT_SCALE * TILE_HEIGHT,
	};
}

std::optional<TileCoordinate> TileAt(Vec3 position)
{
	if (!IsFinite(position)) return std::nullopt;
	const double x = std::floor(static_cast<double>(position.x) / Coordinate::TILE_SCALE);
	const double y = std::floor(static_cast<double>(position.z) / Coordinate::TILE_SCALE);
	if (x < INT32_MIN || x > INT32_MAX || y < INT32_MIN || y > INT32_MAX) return std::nullopt;
	return TileCoordinate{static_cast<int32_t>(x), static_cast<int32_t>(y)};
}

} // namespace World3D::WorldTransform
