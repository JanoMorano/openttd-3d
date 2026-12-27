/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file types.h Renderer-neutral float math data, without engine dependencies. */

#ifndef WORLD3D_MATH_TYPES_H
#define WORLD3D_MATH_TYPES_H

#include <array>
#include <cmath>

namespace World3D {

struct Vec3 { float x = 0; float y = 0; float z = 0; };

/** Column-major storage, element (row, column) at column * 4 + row. */
struct Mat4 { std::array<float, 16> values{}; };
struct Quaternion { float x = 0; float y = 0; float z = 0; float w = 1; };
struct Bounds3 { Vec3 min; Vec3 max; };

inline bool IsFinite(Vec3 value)
{
	return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
}

inline bool IsFinite(const Mat4 &value)
{
	for (float component : value.values) if (!std::isfinite(component)) return false;
	return true;
}

inline bool IsFinite(Quaternion value)
{
	return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z) && std::isfinite(value.w);
}

inline bool IsFinite(Bounds3 value)
{
	return IsFinite(value.min) && IsFinite(value.max);
}

} // namespace World3D

#endif /* WORLD3D_MATH_TYPES_H */
