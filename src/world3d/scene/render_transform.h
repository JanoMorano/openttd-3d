/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file render_transform.h Local-to-world TRS and owned transformed box bounds. */

#ifndef WORLD3D_SCENE_RENDER_TRANSFORM_H
#define WORLD3D_SCENE_RENDER_TRANSFORM_H

#include "../math/types.h"
#include <algorithm>
#include <limits>
#include <optional>

namespace World3D::Scene {

struct RenderTransform {
	Vec3 translation;
	Quaternion rotation;
	Vec3 scale{1, 1, 1};
};

struct RenderBounds {
	Bounds3 local;
	Bounds3 world;
	std::optional<Bounds3> pick_shape; ///< World AABB of the optional local pick box.
};

/** Right-handed rotation; positive Y90 maps +X to -Z. Apply local S,then R,then T. */
inline std::optional<Mat4> BuildObjectMatrix(const RenderTransform &transform)
{
	if (!IsFinite(transform.translation) || !IsFinite(transform.rotation) || !IsFinite(transform.scale)) return std::nullopt;
	if (transform.scale.x < 0 || transform.scale.y < 0 || transform.scale.z < 0) return std::nullopt;
	double x = transform.rotation.x, y = transform.rotation.y, z = transform.rotation.z, w = transform.rotation.w;
	const double length = std::sqrt(x * x + y * y + z * z + w * w);
	if (length == 0) return std::nullopt;
	x /= length; y /= length; z /= length; w /= length;
	const double sx = transform.scale.x, sy = transform.scale.y, sz = transform.scale.z;
	Mat4 matrix{{
		static_cast<float>((1 - 2 * (y * y + z * z)) * sx), static_cast<float>(2 * (x * y + z * w) * sx), static_cast<float>(2 * (x * z - y * w) * sx), 0,
		static_cast<float>(2 * (x * y - z * w) * sy), static_cast<float>((1 - 2 * (x * x + z * z)) * sy), static_cast<float>(2 * (y * z + x * w) * sy), 0,
		static_cast<float>(2 * (x * z + y * w) * sz), static_cast<float>(2 * (y * z - x * w) * sz), static_cast<float>((1 - 2 * (x * x + y * y)) * sz), 0,
		transform.translation.x, transform.translation.y, transform.translation.z, 1,
	}};
	if (!IsFinite(matrix)) return std::nullopt;
	return matrix;
}

/** Only affine matrices are accepted; avoid out-of-range double-to-float conversion. */
inline std::optional<Vec3> TransformPoint(const Mat4 &matrix, Vec3 point)
{
	if (!IsFinite(matrix) || !IsFinite(point)) return std::nullopt;
	if (matrix.values[3] != 0 || matrix.values[7] != 0 || matrix.values[11] != 0 || matrix.values[15] != 1) return std::nullopt;
	const std::array<float, 3> input{point.x, point.y, point.z};
	std::array<double, 3> output{};
	for (size_t row = 0; row < 3; ++row) {
		output[row] = matrix.values[12 + row];
		for (size_t column = 0; column < 3; ++column) output[row] += static_cast<double>(matrix.values[column * 4 + row]) * input[column];
		if (!std::isfinite(output[row]) || std::abs(output[row]) > std::numeric_limits<float>::max()) return std::nullopt;
	}
	return Vec3{static_cast<float>(output[0]), static_cast<float>(output[1]), static_cast<float>(output[2])};
}

inline std::optional<RenderBounds> BuildRenderBounds(Bounds3 local, const RenderTransform &transform, std::optional<Bounds3> pick_shape = {})
{
	const auto ordered = [](Bounds3 box) { return IsFinite(box) && box.min.x <= box.max.x && box.min.y <= box.max.y && box.min.z <= box.max.z; };
	if (!ordered(local) || (pick_shape && !ordered(*pick_shape))) return std::nullopt;
	const auto matrix = BuildObjectMatrix(transform);
	if (!matrix) return std::nullopt;
	const auto world_box = [&](Bounds3 box) -> std::optional<Bounds3> {
		Bounds3 result;
		for (unsigned corner = 0; corner < 8; ++corner) {
			const auto point = TransformPoint(*matrix, {(corner & 1) ? box.max.x : box.min.x, (corner & 2) ? box.max.y : box.min.y, (corner & 4) ? box.max.z : box.min.z});
			if (!point) return std::nullopt;
			if (corner == 0) {
				result = {*point, *point};
			} else {
				result.min = {std::min(result.min.x, point->x), std::min(result.min.y, point->y), std::min(result.min.z, point->z)};
				result.max = {std::max(result.max.x, point->x), std::max(result.max.y, point->y), std::max(result.max.z, point->z)};
			}
		}
		return result;
	};
	const auto world = world_box(local);
	if (!world) return std::nullopt;
	RenderBounds result{local, *world, {}};
	if (pick_shape) {
		result.pick_shape = world_box(*pick_shape);
		if (!result.pick_shape) return std::nullopt;
	}
	return result;
}

} // namespace World3D::Scene

#endif /* WORLD3D_SCENE_RENDER_TRANSFORM_H */
