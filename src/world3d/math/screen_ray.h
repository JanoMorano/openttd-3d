/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file screen_ray.h Pixel-centre near-to-far world rays, without native types. */

#ifndef WORLD3D_MATH_SCREEN_RAY_H
#define WORLD3D_MATH_SCREEN_RAY_H

#include "camera_matrices.h"
#include <cstdint>

namespace World3D {

struct Ray3 { Vec3 origin; Vec3 direction; };

/** Continuous viewport coordinates, top-left origin. */
inline std::optional<Ray3> ScreenPositionToRay(const CameraMatrices &matrices, uint32_t width, uint32_t height, double x, double y, ClipDepth depth = ClipDepth::ZeroToOne)
{
	if (width == 0 || height == 0 || !std::isfinite(x) || !std::isfinite(y) || x < 0 || y < 0 || x >= width || y >= height) return std::nullopt;
	if (depth != ClipDepth::ZeroToOne && depth != ClipDepth::MinusOneToOne) return std::nullopt;
	if (!IsFinite(matrices.view) || !IsFinite(matrices.projection)) return std::nullopt;
	const double nx = 2.0 * x / width - 1.0;
	const double ny = 1.0 - 2.0 * y / height;
	// Solve both homogeneous endpoints together, avoiding a rounded float inverse.
	double work[4][6]{};
	for (int row = 0; row < 4; ++row) {
		for (int column = 0; column < 4; ++column) {
			for (int i = 0; i < 4; ++i) work[row][column] += static_cast<double>(matrices.projection.values[i * 4 + row]) * matrices.view.values[column * 4 + i];
		}
	}
	work[0][4] = work[0][5] = nx;
	work[1][4] = work[1][5] = ny;
	work[2][4] = depth == ClipDepth::ZeroToOne ? 0 : -1;
	work[2][5] = 1;
	work[3][4] = work[3][5] = 1;
	for (int column = 0; column < 4; ++column) {
		int pivot = column;
		for (int row = column + 1; row < 4; ++row) if (std::abs(work[row][column]) > std::abs(work[pivot][column])) pivot = row;
		if (work[pivot][column] == 0 || !std::isfinite(work[pivot][column])) return std::nullopt;
		for (int i = 0; i < 6; ++i) std::swap(work[column][i], work[pivot][i]);
		const double divisor = work[column][column];
		for (int i = 0; i < 6; ++i) work[column][i] /= divisor;
		for (int row = 0; row < 4; ++row) {
			if (row == column) continue;
			const double factor = work[row][column];
			for (int i = 0; i < 6; ++i) work[row][i] -= factor * work[column][i];
		}
	}
	if (work[3][4] == 0 || work[3][5] == 0) return std::nullopt;
	double near_point[3], direction[3];
	for (int i = 0; i < 3; ++i) {
		near_point[i] = work[i][4] / work[3][4];
		direction[i] = work[i][5] / work[3][5] - near_point[i];
	}
	const double length = std::hypot(direction[0], direction[1], direction[2]);
	if (!std::isfinite(length) || length == 0) return std::nullopt;
	Ray3 ray{{static_cast<float>(near_point[0]), static_cast<float>(near_point[1]), static_cast<float>(near_point[2])},
		{static_cast<float>(direction[0] / length), static_cast<float>(direction[1] / length), static_cast<float>(direction[2] / length)}};
	if (!IsFinite(ray.origin) || !IsFinite(ray.direction)) return std::nullopt;
	return ray;
}

/** Picking retains the exact centre of the requested drawable pixel. */
inline std::optional<Ray3> ScreenPointToRay(const CameraMatrices &matrices, uint32_t width, uint32_t height, int32_t x, int32_t y, ClipDepth depth = ClipDepth::ZeroToOne)
{
	return ScreenPositionToRay(matrices,width,height,double(x)+.5,double(y)+.5,depth);
}
} // namespace World3D

#endif /* WORLD3D_MATH_SCREEN_RAY_H */
