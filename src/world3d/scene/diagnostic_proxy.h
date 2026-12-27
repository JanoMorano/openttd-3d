/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_SCENE_DIAGNOSTIC_PROXY_H
#define WORLD3D_SCENE_DIAGNOSTIC_PROXY_H
#include "mesh_descriptor.h"
#include "material_descriptor.h"
#include <string>
#include <optional>
namespace World3D::Scene {
enum class ProxyClass : uint8_t { TerrainDetail, Structure, Rail, Road, Station, Vehicle, Effect };
struct DiagnosticProxy { MeshDescriptor mesh; MaterialDescriptor material; Bounds3 pick_shape; std::string legend; char icon=0; };
inline std::optional<DiagnosticProxy> BuildDiagnosticProxy(ProxyClass kind)
{
	DiagnosticProxy proxy; proxy.material.mode=MaterialMode::Emissive;
	const auto box=[&](Bounds3 b) {
		auto &mesh=proxy.mesh;
		if (mesh.positions.empty()) mesh.bounds=b;
		else {
			mesh.bounds.min={std::min(mesh.bounds.min.x,b.min.x),std::min(mesh.bounds.min.y,b.min.y),std::min(mesh.bounds.min.z,b.min.z)};
			mesh.bounds.max={std::max(mesh.bounds.max.x,b.max.x),std::max(mesh.bounds.max.y,b.max.y),std::max(mesh.bounds.max.z,b.max.z)};
		}
		const std::array<Vec3,8> p{{{b.min.x,b.min.y,b.min.z},{b.max.x,b.min.y,b.min.z},{b.max.x,b.max.y,b.min.z},{b.min.x,b.max.y,b.min.z},
			{b.min.x,b.min.y,b.max.z},{b.max.x,b.min.y,b.max.z},{b.max.x,b.max.y,b.max.z},{b.min.x,b.max.y,b.max.z}}};
		constexpr unsigned faces[6][4]{{1,2,6,5},{4,7,3,0},{7,6,2,3},{0,1,5,4},{5,6,7,4},{0,3,2,1}};
		constexpr Vec3 normals[6]{{1,0,0},{-1,0,0},{0,1,0},{0,-1,0},{0,0,1},{0,0,-1}};
		for (unsigned face=0;face<6;++face) {
			const auto base=static_cast<uint32_t>(mesh.positions.size());
			for (unsigned corner:faces[face]) { mesh.positions.push_back(p[corner]); mesh.normals.push_back(normals[face]); mesh.uv0.push_back({0,0}); mesh.colours.push_back({1,1,1,1}); mesh.company_mask.push_back(0); }
			for (unsigned index:{0u,1u,2u,0u,2u,3u}) mesh.indices.push_back(base+index);
		}
	};
	switch (kind) {
		case ProxyClass::TerrainDetail:
			proxy.legend="Missing terrain detail"; proxy.icon='T'; proxy.material.base_colour={.3f,.8f,.2f,1}; box({{-.5f,0,-.5f},{.5f,.12f,.5f}}); break;
		case ProxyClass::Structure:
			proxy.legend="Missing structure"; proxy.icon='B'; proxy.material.base_colour={.8f,.2f,.8f,1}; box({{-.2f,0,-.2f},{.2f,1.4f,.2f}}); box({{-.3f,1.1f,-.3f},{.3f,1.4f,.3f}}); break;
		case ProxyClass::Rail:
			proxy.legend="Missing rail"; proxy.icon='R'; proxy.material.base_colour={.25f,.5f,1,1}; box({{-.4f,0,-.5f},{-.25f,.12f,.5f}}); box({{.25f,0,-.5f},{.4f,.12f,.5f}}); break;
		case ProxyClass::Road:
			proxy.legend="Missing road"; proxy.icon='D'; proxy.material.base_colour={.5f,.5f,.5f,1}; box({{-.5f,0,-.5f},{.5f,.06f,.5f}}); break;
		case ProxyClass::Station:
			proxy.legend="Missing station"; proxy.icon='S'; proxy.material.base_colour={1,.5f,.15f,1}; box({{-.6f,0,-.4f},{.6f,.15f,.4f}}); box({{-.6f,.8f,-.4f},{.6f,1,.4f}}); break;
		case ProxyClass::Vehicle:
			proxy.legend="Missing vehicle"; proxy.icon='V'; proxy.material.base_colour={.15f,.85f,.85f,1}; box({{-.4f,.15f,-.6f},{.4f,.5f,.6f}}); box({{-.45f,0,-.45f},{.45f,.2f,-.25f}}); box({{-.45f,0,.25f},{.45f,.2f,.45f}}); break;
		case ProxyClass::Effect:
			proxy.legend="Missing effect"; proxy.icon='E'; proxy.material.base_colour={1,.9f,.15f,1}; box({{-.4f,.3f,-.1f},{.4f,.5f,.1f}}); box({{-.1f,0,-.1f},{.1f,.8f,.1f}}); box({{-.1f,.3f,-.4f},{.1f,.5f,.4f}}); break;
		default: return std::nullopt;
	}
	proxy.pick_shape=proxy.mesh.bounds; return proxy;
}
}
#endif
