/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file mesh_descriptor.h Owned renderer-neutral local mesh streams. */

#ifndef WORLD3D_SCENE_MESH_DESCRIPTOR_H
#define WORLD3D_SCENE_MESH_DESCRIPTOR_H

#include "../math/types.h"
#include <array>
#include <cstdint>
#include <vector>

namespace World3D::Scene {

enum class IndexWidth : uint8_t { Bits16, Bits32 };

/** Canonical indices are uint32; the backend packs to the derived index width. */
struct MeshDescriptor {
	std::vector<Vec3> positions;
	std::vector<Vec3> normals;
	std::vector<std::array<float, 4>> tangents;
	std::vector<std::array<float, 2>> uv0;
	std::vector<std::array<float, 4>> colours; ///< Linear RGBA,not sRGB bytes.
	std::vector<float> company_mask; ///< Normalized company-colour blend weight.
	std::vector<uint32_t> indices;
	Bounds3 bounds; ///< Local coordinates,before the object transform.
};

inline IndexWidth GetIndexWidth(const MeshDescriptor &mesh)
{
	return mesh.positions.size() <= 65536 ? IndexWidth::Bits16 : IndexWidth::Bits32;
}

inline bool ValidateMeshDescriptor(const MeshDescriptor &mesh)
{
	const size_t count = mesh.positions.size();
	if (count < 3 || mesh.indices.size() < 3 || mesh.indices.size() % 3 != 0) return false;
	if (mesh.normals.size() != count || mesh.uv0.size() != count || mesh.colours.size() != count || mesh.company_mask.size() != count) return false;
	if (!mesh.tangents.empty() && mesh.tangents.size() != count) return false;
	if (!IsFinite(mesh.bounds) || mesh.bounds.min.x > mesh.bounds.max.x || mesh.bounds.min.y > mesh.bounds.max.y || mesh.bounds.min.z > mesh.bounds.max.z) return false;
	const auto finite = [](const auto &values) {
		for (float value : values) if (!std::isfinite(value)) return false;
		return true;
	};
	for (size_t i = 0; i < count; ++i) {
		if (!IsFinite(mesh.positions[i]) || !IsFinite(mesh.normals[i])) return false;
		if (!finite(mesh.uv0[i]) || !finite(mesh.colours[i])) return false;
		if (!mesh.tangents.empty() && !finite(mesh.tangents[i])) return false;
		if (!std::isfinite(mesh.company_mask[i]) || mesh.company_mask[i] < 0 || mesh.company_mask[i] > 1) return false;
	}
	for (uint32_t index : mesh.indices) if (index >= count) return false;
	return true;
}

} // namespace World3D::Scene

#endif /* WORLD3D_SCENE_MESH_DESCRIPTOR_H */
