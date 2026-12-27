/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_SCENE_COMPACT_OWNED_MESH_H
#define WORLD3D_SCENE_COMPACT_OWNED_MESH_H
#include "mesh_descriptor.h"
#include <algorithm>
#include <bit>
#include <string_view>
#include <unordered_map>
namespace World3D::Scene {
/** Compact an owned copy without changing ordered triangle attributes or bounds. */
inline MeshDescriptor CompactOwnedMesh(MeshDescriptor mesh) {
	auto hash=[](const std::array<uint32_t,17> &key) noexcept {
		const std::string_view bytes{reinterpret_cast<const char *>(key.data()),key.size()*sizeof(key[0])};
		return std::hash<std::string_view>{}(bytes);
	};
	MeshDescriptor out;out.bounds=mesh.bounds;std::unordered_map<std::array<uint32_t,17>,uint32_t,decltype(hash)> vertices(0,hash);
	vertices.reserve(std::min(mesh.positions.size(),mesh.indices.size()));
	out.indices.reserve(mesh.indices.size());
	for(uint32_t index:mesh.indices){
		std::array<uint32_t,17> key{};size_t slot=0;const auto number=[&](float value){key[slot++]=std::bit_cast<uint32_t>(value);};
		for(const auto p:{mesh.positions[index],mesh.normals[index]}){number(p.x);number(p.y);number(p.z);}if(!mesh.tangents.empty())for(float value:mesh.tangents[index])number(value);else slot+=4;for(float value:mesh.uv0[index])number(value);for(float value:mesh.colours[index])number(value);number(mesh.company_mask[index]);
		const auto [vertex,added]=vertices.try_emplace(key,uint32_t(out.positions.size()));
		if(added){out.positions.push_back(mesh.positions[index]);out.normals.push_back(mesh.normals[index]);if(!mesh.tangents.empty())out.tangents.push_back(mesh.tangents[index]);out.uv0.push_back(mesh.uv0[index]);out.colours.push_back(mesh.colours[index]);out.company_mask.push_back(mesh.company_mask[index]);}out.indices.push_back(vertex->second);
	}
	// Valid descriptors can contain a degenerate triangle with fewer than three
	// distinct vertices; retain their supported original storage layout.
	if(out.positions.size()<3)return mesh;
	return out;
}
}
#endif
