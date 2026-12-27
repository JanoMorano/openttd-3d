/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file camera.h Free-fly camera state and projection. */

#ifndef WORLD3D_CAMERA_H
#define WORLD3D_CAMERA_H

#include "model.h"

namespace World3D {

class Camera {
public:
	void Reset(float map_x, float map_z);
	bool Move(uint16_t keycode);
	void Look(int delta_x, int delta_y);
	std::array<float, 16> ViewProjection(float aspect) const;
	ChunkPosition Chunk() const;
	const Vec3 &Position() const { return this->position; }
	float Yaw() const { return this->yaw; }
	float Pitch() const { return this->pitch; }

private:
	Vec3 position{};
	float yaw = -2.35f;
	float pitch = -0.45f;
};

} // namespace World3D

#endif /* WORLD3D_CAMERA_H */
