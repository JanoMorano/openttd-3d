/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file camera.cpp Free-fly camera state and projection. */

#include "../stdafx.h"
#include "camera.h"

#include "chunk_cache.h"
#include "../gfx_type.h"

#include "../safeguards.h"

namespace World3D {

static Vec3 Normalize(Vec3 v)
{
	const float length = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
	return {v.x / length, v.y / length, v.z / length};
}

static Vec3 Cross(Vec3 a, Vec3 b)
{
	return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

static float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

void Camera::Reset(float map_x, float map_z)
{
	this->position = {map_x * 0.5f, 20.0f, map_z * 0.5f + 24.0f};
	this->yaw = -1.57f;
	this->pitch = -0.55f;
}

bool Camera::Move(uint16_t keycode)
{
	const uint16_t key = keycode & ~WKC_SPECIAL_KEYS;
	const float speed = (keycode & WKC_SHIFT) != 0 ? 4.0f : 1.0f;
	const Vec3 forward = Normalize({std::cos(this->pitch) * std::cos(this->yaw), std::sin(this->pitch), std::cos(this->pitch) * std::sin(this->yaw)});
	const Vec3 horizontal = Normalize({forward.x, 0.0f, forward.z});
	const Vec3 right = {-horizontal.z, 0.0f, horizontal.x};
	Vec3 movement{};

	switch (key) {
		case 'W': case 'w': movement = horizontal; break;
		case 'S': case 's': movement = {-horizontal.x, 0.0f, -horizontal.z}; break;
		case 'A': case 'a': movement = {-right.x, 0.0f, -right.z}; break;
		case 'D': case 'd': movement = right; break;
		case 'Q': case 'q': movement.y = -1.0f; break;
		case 'E': case 'e': movement.y = 1.0f; break;
		default: return false;
	}

	this->position.x += movement.x * speed;
	this->position.y += movement.y * speed;
	this->position.z += movement.z * speed;
	return true;
}

void Camera::Look(int delta_x, int delta_y)
{
	this->yaw += delta_x * 0.003f;
	this->pitch = std::clamp(this->pitch - delta_y * 0.003f, -1.45f, 1.45f);
}

std::array<float, 16> Camera::ViewProjection(float aspect) const
{
	const Vec3 forward = Normalize({std::cos(this->pitch) * std::cos(this->yaw), std::sin(this->pitch), std::cos(this->pitch) * std::sin(this->yaw)});
	const Vec3 side = Normalize(Cross(forward, {0.0f, 1.0f, 0.0f}));
	const Vec3 up = Cross(side, forward);
	std::array<float, 16> view = {
		side.x, up.x, -forward.x, 0.0f,
		side.y, up.y, -forward.y, 0.0f,
		side.z, up.z, -forward.z, 0.0f,
		-Dot(side, this->position), -Dot(up, this->position), Dot(forward, this->position), 1.0f,
	};

	const float near_plane = 0.1f;
	const float far_plane = 2048.0f;
	const float f = 1.0f / std::tan(60.0f * 3.14159265358979323846f / 360.0f);
	const std::array<float, 16> projection = {
		f / aspect, 0, 0, 0,
		0, f, 0, 0,
		0, 0, (far_plane + near_plane) / (near_plane - far_plane), -1,
		0, 0, (2 * far_plane * near_plane) / (near_plane - far_plane), 0,
	};

	std::array<float, 16> result{};
	for (int column = 0; column < 4; ++column) {
		for (int row = 0; row < 4; ++row) {
			for (int i = 0; i < 4; ++i) result[column * 4 + row] += projection[i * 4 + row] * view[column * 4 + i];
		}
	}
	return result;
}

ChunkPosition Camera::Chunk() const
{
	return {static_cast<int>(std::floor(this->position.x / ChunkCache::CHUNK_SIZE)), static_cast<int>(std::floor(this->position.z / ChunkCache::CHUNK_SIZE))};
}

} // namespace World3D
