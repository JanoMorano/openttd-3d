/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_CAMERA_H
#define WORLD3D_UI_CAMERA_H
#include "layout.h"
#include "../frontend/contracts.h"
namespace World3D::UI {
struct FixedUiCamera { Frontend::CameraFrame frame; UiView view; };
inline std::optional<FixedUiCamera> BuildFixedUiCamera(Backend::SurfaceExtent extent, uint64_t generation)
{
	if (!extent.IsValid() || extent.logical_width > 16384 || extent.logical_height > 16384 || !generation) return {};
	FixedUiCamera out; out.frame.extent = extent; out.frame.surface_generation = generation;
	const float width = extent.logical_width, height = extent.logical_height;
	const float focal = 1 / std::tan(45.0f * 3.14159265358979323846f / 360);
	out.view = {{width / 2, height / 2, height * focal / 2}, {width / 2, height / 2, 0}};
	auto &camera = out.frame.matrices; camera.position = out.view.position;
	camera.view.values = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -width / 2, -height / 2, -camera.position.z, 1};
	const float near = out.view.near_plane, far = out.view.far_plane;
	camera.projection.values = {focal * height / width, 0, 0, 0, 0, focal, 0, 0, 0, 0, far / (near - far), -1, 0, 0, far * near / (near - far), 0};
	for (int column = 0; column < 4; ++column) for (int row = 0; row < 4; ++row) for (int i = 0; i < 4; ++i)
		camera.view_projection.values[column * 4 + row] += camera.projection.values[i * 4 + row] * camera.view.values[column * 4 + i];
	return out;
}
inline bool AdmitFixedUiCamera(const Frontend::CameraFrame &frame, Backend::SurfaceExtent extent, uint64_t generation)
{
	const auto expected = BuildFixedUiCamera(extent, generation);
	return expected && frame.extent == extent && frame.surface_generation == generation &&
		frame.matrices.position.x == expected->frame.matrices.position.x && frame.matrices.position.y == expected->frame.matrices.position.y &&
		frame.matrices.position.z == expected->frame.matrices.position.z && frame.matrices.view.values == expected->frame.matrices.view.values &&
		frame.matrices.projection.values == expected->frame.matrices.projection.values && frame.matrices.view_projection.values == expected->frame.matrices.view_projection.values;
}
}
#endif
