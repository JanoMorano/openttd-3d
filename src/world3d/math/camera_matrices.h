/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file camera_matrices.h Renderer-neutral orbit matrices, with the picture turned to match the game's map. */

#ifndef WORLD3D_MATH_CAMERA_MATRICES_H
#define WORLD3D_MATH_CAMERA_MATRICES_H

#include "camera_state.h"

namespace World3D {

/** Backend depth adjustment only; no reverse-Z. */
enum class ClipDepth { ZeroToOne, MinusOneToOne };

struct CameraMatrices {
	Vec3 position;
	Mat4 view;
	Mat4 projection;
	Mat4 view_projection;
};

/**
 * Yaw 0 faces +X, yaw 90 faces +Z; positive pitch looks down. Camera forward is view -Z.
 * World X, Y (up) and Z hold the map's x, height and y. Seen from above the map's y lies on the other side of x
 * than Z of a right-handed space, so the projection turns the picture left to right. Larger yaw turns left.
 */
inline std::optional<CameraMatrices> BuildCameraMatrices(CameraState state, const CameraDomain &domain, ClipDepth depth = ClipDepth::ZeroToOne)
{
	if (depth != ClipDepth::ZeroToOne && depth != ClipDepth::MinusOneToOne) return std::nullopt;
	if (!ValidateCameraState(state, domain)) return std::nullopt;
	constexpr double radians = 3.14159265358979323846 / 180.0;
	const double yaw = state.yaw * radians;
	const double pitch = state.pitch * radians;
	const double cy = std::cos(yaw), sy = std::sin(yaw);
	const double cp = std::cos(pitch), sp = std::sin(pitch);
	const Vec3 forward{static_cast<float>(cp * cy), static_cast<float>(-sp), static_cast<float>(cp * sy)};
	const Vec3 right{static_cast<float>(-sy), 0, static_cast<float>(cy)};
	const Vec3 up{static_cast<float>(sp * cy), static_cast<float>(cp), static_cast<float>(sp * sy)};
	CameraMatrices result;
	result.position = {
		static_cast<float>(static_cast<double>(state.target.x) - forward.x * state.distance),
		static_cast<float>(static_cast<double>(state.target.y) - forward.y * state.distance),
		static_cast<float>(static_cast<double>(state.target.z) - forward.z * state.distance),
	};
	if (!IsFinite(result.position)) return std::nullopt;
	const auto dot = [](Vec3 a, Vec3 b) {
		return static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y + static_cast<double>(a.z) * b.z;
	};
	result.view.values = {
		right.x, up.x, -forward.x, 0,
		right.y, up.y, -forward.y, 0,
		right.z, up.z, -forward.z, 0,
		static_cast<float>(-dot(right, result.position)), static_cast<float>(-dot(up, result.position)), static_cast<float>(dot(forward, result.position)), 1,
	};
	const double f = 1.0 / std::tan(state.fov * radians * 0.5);
	const double near_plane = state.near_plane, far_plane = state.far_plane;
	const double denominator = near_plane - far_plane;
	// Metal/D3D depth [0,1]; GL depth [-1,1] changes only the projection Z row.
	const double z_scale = (depth == ClipDepth::ZeroToOne ? far_plane : far_plane + near_plane) / denominator;
	const double z_offset = (depth == ClipDepth::ZeroToOne ? 1.0 : 2.0) * far_plane * near_plane / denominator;
	result.projection.values = {
		static_cast<float>(-f / domain.aspect), 0, 0, 0,
		0, static_cast<float>(f), 0, 0,
		0, 0, static_cast<float>(z_scale), -1,
		0, 0, static_cast<float>(z_offset), 0,
	};
	for (int column = 0; column < 4; ++column) {
		for (int row = 0; row < 4; ++row) {
			double value = 0;
			for (int i = 0; i < 4; ++i) value += static_cast<double>(result.projection.values[i * 4 + row]) * result.view.values[column * 4 + i];
			result.view_projection.values[column * 4 + row] = static_cast<float>(value);
		}
	}
	if (!IsFinite(result.view) || !IsFinite(result.projection) || !IsFinite(result.view_projection)) return std::nullopt;
	return result;
}

} // namespace World3D

#endif /* WORLD3D_MATH_CAMERA_MATRICES_H */
