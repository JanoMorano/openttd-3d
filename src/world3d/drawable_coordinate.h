/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file drawable_coordinate.h Renderer-neutral logical-to-drawable conversion. */

#ifndef WORLD3D_DRAWABLE_COORDINATE_H
#define WORLD3D_DRAWABLE_COORDINATE_H

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace World3D {

struct DrawableCoordinateExtent {
	uint32_t logical_width;
	uint32_t logical_height;
	uint32_t drawable_width;
	uint32_t drawable_height;
};

struct LogicalCoordinate {
	double x;
	double y;
};

struct DrawableCoordinate {
	uint32_t x;
	uint32_t y;
};

/**
 * Select the nearest drawable pixel. Exact half-pixel ties select the larger
 * coordinate; values outside the logical extent clamp to a drawable edge.
 */
std::optional<DrawableCoordinate> LogicalToDrawable(DrawableCoordinateExtent extent, LogicalCoordinate point);

bool WithinOneDrawablePixel(DrawableCoordinate expected, DrawableCoordinate observed);

/** A marker captured before a drawable resize must not be reused afterward. */
bool IsCurrentDrawableCoordinateGeneration(uint64_t marker_generation, uint64_t drawable_generation);

struct DrawableCoordinateEvidence {
	DrawableCoordinateExtent extent;
	LogicalCoordinate input;
	DrawableCoordinate expected;
	DrawableCoordinate observed;
};

constexpr size_t MAX_DRAWABLE_COORDINATE_EVIDENCE_BYTES = 256;

/**
 * Parses the bounded, single-line evidence format:
 * v1 logical=<width>x<height> drawable=<width>x<height>
 * input=<x>,<y> expected=<x>,<y> observed=<x>,<y>
 */
std::optional<DrawableCoordinateEvidence> ParseDrawableCoordinateEvidence(std::string_view text);

} // namespace World3D

#endif /* WORLD3D_DRAWABLE_COORDINATE_H */
