/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_TERRAIN_NORMALS_H
#define WORLD3D_LANDSCAPE_TERRAIN_NORMALS_H
#include "terrain_vertex.h"
#include <map>
#include <bit>
namespace World3D::Landscape {
/** Apron faces must be owned,nonoverlapping with core,and from the same input revision. */
inline std::optional<TerrainMesh> TerrainNormals(const TerrainMesh &mesh,bool smooth=false,const TerrainMesh &apron={})
{
	using Point=std::array<float,3>; using Normal=std::array<double,3>;
	std::map<Point,std::vector<Normal>> contributions; std::vector<Normal> faces;
	const auto collect=[&](const TerrainMesh &input,bool core) {
		if (!input.faces.empty() && input.faces.size()!=input.indices.size()/3) return false;
		if (input.indices.empty()) return input.vertices.empty(); if (input.indices.size()%3) return false;
		for (size_t i=0;i<input.indices.size();i+=3) {
			std::array<Vec3,3> p;
			for (size_t j=0;j<3;++j) { if (input.indices[i+j]>=input.vertices.size()) return false; p[j]=input.vertices[input.indices[i+j]].position; if (!IsFinite(p[j])) return false; }
			const Normal a{double(p[1].x)-p[0].x,double(p[1].y)-p[0].y,double(p[1].z)-p[0].z},b{double(p[2].x)-p[0].x,double(p[2].y)-p[0].y,double(p[2].z)-p[0].z};
			const Normal n{a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
			if (n[1]<0 || std::hypot(n[0],n[1],n[2])==0) return false;
			if (core) faces.push_back(n);
			if (smooth && n[1]>0) for (auto v:p) contributions[{v.x,v.y,v.z}].push_back(n);
		}
		return true;
	};
	if (!collect(mesh,true) || (smooth && !collect(apron,false))) return {};
	const auto pack=[](Normal n) { const double length=std::hypot(n[0],n[1],n[2]); return PackTerrainNormal({float(n[0]/length),float(n[1]/length),float(n[2]/length)}); };
	std::map<Point,uint32_t> averaged;
	for (auto &[p,values]:contributions) { std::sort(values.begin(),values.end()); Normal sum{}; for (const auto &n:values) for (size_t j=0;j<3;++j) sum[j]+=n[j]; const auto encoded=pack(sum); if (!encoded) return {}; averaged.emplace(p,*encoded); }
	TerrainMesh out; out.faces=mesh.faces; std::map<std::array<uint32_t,8>,uint32_t> vertices;
	for (size_t i=0;i<mesh.indices.size();i+=3) {
		const auto face=pack(faces[i/3]); if (!face) return {};
		for (size_t j=0;j<3;++j) {
			auto v=mesh.vertices[mesh.indices[i+j]]; v.normal=(smooth && faces[i/3][1]>0)?averaged.at({v.position.x,v.position.y,v.position.z}):*face;
			const auto [it,inserted]=vertices.emplace(std::bit_cast<std::array<uint32_t,8>>(v),uint32_t(out.vertices.size())); if (inserted) out.vertices.push_back(v); out.indices.push_back(it->second);
		}
	}
	return out;
}
}
#endif
