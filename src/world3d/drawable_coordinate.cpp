/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file drawable_coordinate.cpp Renderer-neutral logical-to-drawable conversion. */

#include "drawable_coordinate.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <string>

namespace World3D {

namespace {

bool ParseUnsigned(std::string_view &text, uint32_t &value)
{
	const char *begin = text.data();
	const char *end = begin + text.size();
	auto [next, error] = std::from_chars(begin, end, value);
	if (error != std::errc{} || next == begin) return false;
	text.remove_prefix(static_cast<size_t>(next - begin));
	return true;
}

bool ParseFiniteNumber(std::string_view &text, double &value)
{
	const size_t length = text.find_first_of(", ");
	if (length == 0 || length == std::string_view::npos || length > 32) return false;
	const std::string number{text.substr(0, length)};
	char *end = nullptr;
	value = std::strtod(number.c_str(), &end);
	if (end != number.c_str() + number.size() || !std::isfinite(value)) return false;
	text.remove_prefix(length);
	return true;
}

bool Consume(std::string_view &text, std::string_view token)
{
	if (!text.starts_with(token)) return false;
	text.remove_prefix(token.size());
	return true;
}

bool ParseExtent(std::string_view &text, uint32_t &width, uint32_t &height)
{
	return ParseUnsigned(text, width) && Consume(text, "x") && ParseUnsigned(text, height) && width != 0 && height != 0;
}

bool ParsePoint(std::string_view &text, uint32_t &x, uint32_t &y)
{
	return ParseUnsigned(text, x) && Consume(text, ",") && ParseUnsigned(text, y);
}

uint32_t RoundAndClamp(double coordinate, uint32_t logical_extent, uint32_t drawable_extent)
{
	if (coordinate <= 0.0) return 0;
	if (coordinate >= logical_extent) return drawable_extent - 1;
	const double scaled = coordinate * drawable_extent / logical_extent;
	const auto rounded = static_cast<uint64_t>(std::floor(scaled + 0.5));
	return static_cast<uint32_t>(std::min<uint64_t>(rounded, drawable_extent - 1));
}

} // namespace

std::optional<DrawableCoordinate> LogicalToDrawable(DrawableCoordinateExtent extent, LogicalCoordinate point)
{
	if (extent.logical_width == 0 || extent.logical_height == 0 || extent.drawable_width == 0 || extent.drawable_height == 0 || !std::isfinite(point.x) || !std::isfinite(point.y)) return std::nullopt;
	return DrawableCoordinate{
		RoundAndClamp(point.x, extent.logical_width, extent.drawable_width),
		RoundAndClamp(point.y, extent.logical_height, extent.drawable_height),
	};
}

bool WithinOneDrawablePixel(DrawableCoordinate expected, DrawableCoordinate observed)
{
	return std::abs(static_cast<int64_t>(expected.x) - observed.x) <= 1 &&
		std::abs(static_cast<int64_t>(expected.y) - observed.y) <= 1;
}

bool IsCurrentDrawableCoordinateGeneration(uint64_t marker_generation, uint64_t drawable_generation)
{
	return marker_generation == drawable_generation;
}

std::optional<DrawableCoordinateEvidence> ParseDrawableCoordinateEvidence(std::string_view text)
{
	if (text.size() > MAX_DRAWABLE_COORDINATE_EVIDENCE_BYTES || !Consume(text, "v1 logical=")) return std::nullopt;

	DrawableCoordinateEvidence evidence{};
	if (!ParseExtent(text, evidence.extent.logical_width, evidence.extent.logical_height) ||
		!Consume(text, " drawable=") ||
		!ParseExtent(text, evidence.extent.drawable_width, evidence.extent.drawable_height) ||
		!Consume(text, " input=") ||
		!ParseFiniteNumber(text, evidence.input.x) || !Consume(text, ",") ||
		!ParseFiniteNumber(text, evidence.input.y) || !Consume(text, " expected=") ||
		!ParsePoint(text, evidence.expected.x, evidence.expected.y) || !Consume(text, " observed=") ||
		!ParsePoint(text, evidence.observed.x, evidence.observed.y) || !text.empty()) return std::nullopt;

	const auto expected = LogicalToDrawable(evidence.extent, evidence.input);
	if (!expected || expected->x != evidence.expected.x || expected->y != evidence.expected.y ||
		evidence.observed.x >= evidence.extent.drawable_width || evidence.observed.y >= evidence.extent.drawable_height) return std::nullopt;
	return evidence;
}

} // namespace World3D
