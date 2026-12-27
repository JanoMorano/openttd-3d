/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file voxel_pack.h Value contract for the W36 offline compiled M1 pack. */
#ifndef WORLD3D_CONTENT_VOXEL_PACK_H
#define WORLD3D_CONTENT_VOXEL_PACK_H

#include "../math/types.h"
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace World3D::Content {

/** Schema1 JSON is offline-authored geometry; these are owned values, not disk ABI. */
struct VoxelPaletteEntry {
	std::string id;
	std::array<uint8_t, 4> srgb; ///< Opaque source bytes; material adapter converts to linear.
};
struct VoxelVertex {
	Vec3 position, normal;
	uint8_t material; ///< Index into pack palette; no external material/path reference.
};
struct VoxelModel {
	std::string id;
	Bounds3 bounds;
	std::map<std::string, Vec3> anchors;
	std::vector<VoxelVertex> vertices;
	std::vector<uint32_t> indices; ///< Outward CCW triangles, internal voxel faces removed.
};
struct VoxelPack {
	std::string canonical_source_sha256;
	std::vector<VoxelPaletteEntry> palette;
	std::vector<VoxelModel> models;
};

} // namespace World3D::Content
#endif // WORLD3D_CONTENT_VOXEL_PACK_H
