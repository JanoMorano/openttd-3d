/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file rebase.h Render-only chunk-aligned origin; world identity is unchanged. */

#ifndef WORLD3D_MATH_REBASE_H
#define WORLD3D_MATH_REBASE_H

#include "types.h"

namespace World3D {

class WorldRebase {
public:
	static constexpr float CHUNK_SIZE = 16.0f;
	static constexpr float THRESHOLD = 8 * CHUNK_SIZE;

	bool Update(Vec3 camera)
	{
		if (!IsFinite(camera)) return false;
		if (std::abs(camera.x - this->origin.x) < THRESHOLD && std::abs(camera.z - this->origin.z) < THRESHOLD) return false;
		this->origin = {std::floor(camera.x / CHUNK_SIZE) * CHUNK_SIZE, 0, std::floor(camera.z / CHUNK_SIZE) * CHUNK_SIZE};
		return true;
	}

	const Vec3 &Origin() const { return this->origin; }
	Vec3 ToRender(Vec3 world) const { return {world.x - this->origin.x, world.y, world.z - this->origin.z}; }
	Vec3 ToWorld(Vec3 render) const { return {render.x + this->origin.x, render.y, render.z + this->origin.z}; }

private:
	Vec3 origin{};
};

} // namespace World3D

#endif /* WORLD3D_MATH_REBASE_H */
