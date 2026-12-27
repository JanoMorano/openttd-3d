/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_TERRAIN_VERTEX_H
#define WORLD3D_LANDSCAPE_TERRAIN_VERTEX_H
#include "../scene/mesh_descriptor.h"
#include "../snapshot/object_key.h"
#include <optional>
#include <cstddef>
#include <type_traits>
#include <algorithm>
#include <cmath>
namespace World3D::Landscape {
struct TerrainVertex {
	Vec3 position;
	uint32_t normal=511u<<10;
	std::array<float,2> uv{};
	std::array<uint8_t,4> tint{255,255,255,255};
	uint32_t material=0;
};
static_assert(sizeof(TerrainVertex)==32 && alignof(TerrainVertex)==4);
static_assert(offsetof(TerrainVertex,position)==0 && offsetof(TerrainVertex,normal)==12 && offsetof(TerrainVertex,uv)==16 && offsetof(TerrainVertex,tint)==24 && offsetof(TerrainVertex,material)==28);
static_assert(std::is_standard_layout_v<TerrainVertex> && std::is_trivially_copyable_v<TerrainVertex>);
enum class SurfaceRole:uint8_t { Ground,Bridge,Tunnel };
/** Route faces use the canonical native head as owner; x/y retain the actual covered tile. */
struct TerrainFace { RenderObjectKey owner; uint32_t x=0,y=0; bool wall=false; SurfaceRole role=SurfaceRole::Ground; bool operator==(const TerrainFace &) const = default; };
struct TerrainMesh { std::vector<TerrainVertex> vertices; std::vector<uint32_t> indices; std::vector<TerrainFace> faces; };
inline std::optional<uint32_t> PackTerrainNormal(Vec3 normal)
{
	if (!IsFinite(normal)) return {};
	const double length=std::hypot(double(normal.x),double(normal.y),double(normal.z)); if (length==0) return {};
	const double values[]{normal.x/length,normal.y/length,normal.z/length}; uint32_t packed=0;
	for (size_t i=0;i<3;++i) { const auto q=int32_t(std::lround(std::clamp(values[i],-1.0,1.0)*511)); packed|=(uint32_t(q)&1023u)<<(i*10); }
	return packed;
}
inline std::optional<Vec3> UnpackTerrainNormal(uint32_t packed)
{
	if (packed>>30) return {};
	std::array<int32_t,3> q{};
	for (size_t i=0;i<3;++i) { q[i]=int32_t((packed>>(i*10))&1023u); if (q[i]>=512) q[i]-=1024; if (q[i]==-512) return {}; }
	const double length=std::hypot(double(q[0]),double(q[1]),double(q[2])); if (length==0) return {};
	return Vec3{float(q[0]/length),float(q[1]/length),float(q[2]/length)};
}
/** Expand to the current backend layout; material tags remain in the CPU mesh. */
inline std::optional<Scene::MeshDescriptor> TerrainDescriptor(const TerrainMesh &terrain)
{
	if (terrain.vertices.size()<3 || terrain.indices.size()<3 || terrain.indices.size()%3) return {};
	for (uint32_t index:terrain.indices) if (index>=terrain.vertices.size()) return {};
	Scene::MeshDescriptor out; out.indices=terrain.indices;
	out.positions.reserve(terrain.vertices.size()); out.normals.reserve(terrain.vertices.size()); out.uv0.reserve(terrain.vertices.size()); out.colours.reserve(terrain.vertices.size()); out.company_mask.reserve(terrain.vertices.size());
	for (const auto &v:terrain.vertices) {
		const auto normal=UnpackTerrainNormal(v.normal); if (!normal || !IsFinite(v.position) || !std::isfinite(v.uv[0]) || !std::isfinite(v.uv[1])) return {};
		if (out.positions.empty()) out.bounds={v.position,v.position};
		else { out.bounds.min={std::min(out.bounds.min.x,v.position.x),std::min(out.bounds.min.y,v.position.y),std::min(out.bounds.min.z,v.position.z)}; out.bounds.max={std::max(out.bounds.max.x,v.position.x),std::max(out.bounds.max.y,v.position.y),std::max(out.bounds.max.z,v.position.z)}; }
		out.positions.push_back(v.position); out.normals.push_back(*normal); out.uv0.push_back(v.uv); out.colours.push_back({v.tint[0]/255.f,v.tint[1]/255.f,v.tint[2]/255.f,v.tint[3]/255.f}); out.company_mask.push_back(0);
	}
	return out;
}
}
#endif
