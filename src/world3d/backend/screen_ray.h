/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file screen_ray.h Existing logical-to-drawable rounding at the camera boundary. */

#ifndef WORLD3D_BACKEND_SCREEN_RAY_H
#define WORLD3D_BACKEND_SCREEN_RAY_H

#include "coordinates.h"
#include "../math/screen_ray.h"
#include <limits>

namespace World3D {

inline std::optional<Ray3> ScreenPointToRay(const CameraMatrices &matrices, Backend::LogicalPoint point, const Backend::SurfaceExtent &extent, ClipDepth depth = ClipDepth::ZeroToOne)
{
	if (!extent.IsValid() || !std::isfinite(point.x) || !std::isfinite(point.y)) return std::nullopt;
	if (extent.drawable_width > static_cast<uint32_t>(std::numeric_limits<int32_t>::max()) || extent.drawable_height > static_cast<uint32_t>(std::numeric_limits<int32_t>::max())) return std::nullopt;
	const auto pixel = Backend::ToDrawable(point, extent);
	return ScreenPointToRay(matrices, extent.drawable_width, extent.drawable_height, pixel.x, pixel.y, depth);
}

} // namespace World3D

#endif /* WORLD3D_BACKEND_SCREEN_RAY_H */
