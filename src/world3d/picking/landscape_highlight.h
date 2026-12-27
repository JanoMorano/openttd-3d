/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_LANDSCAPE_HIGHLIGHT_H
#define WORLD3D_PICKING_LANDSCAPE_HIGHLIGHT_H
#include "hover_highlight.h"
#include "../landscape/terrain_vertex.h"
#include <map>
#include <memory>
namespace World3D::Picking {
/** Bridge preferences alter only displayed triangles; owned source remains intact. */
inline std::shared_ptr<const Scene::MeshDescriptor> PresentBridgeMesh(const Landscape::TerrainMesh &geometry,std::shared_ptr<const Scene::MeshDescriptor> mesh,uint8_t mode) {
	if(!mesh || !mode || std::none_of(geometry.faces.begin(),geometry.faces.end(),[](const auto &face){return face.role==Landscape::SurfaceRole::Bridge;}))return mesh;
	auto out=std::make_shared<Scene::MeshDescriptor>(*mesh);out->indices.clear();
	for(size_t face=0;face<geometry.faces.size();++face) {
		const bool bridge=geometry.faces[face].role==Landscape::SurfaceRole::Bridge;if(bridge && mode==2)continue;
		for(unsigned corner=0;corner<3;++corner) {
			const auto old=mesh->indices[face*3+corner];
			if(!bridge){out->indices.push_back(old);continue;}
			out->indices.push_back(uint32_t(out->positions.size()));out->positions.push_back(mesh->positions[old]);out->normals.push_back(mesh->normals[old]);out->uv0.push_back(mesh->uv0[old]);out->company_mask.push_back(mesh->company_mask[old]);
			auto colour=mesh->colours[old];colour[3]*=.35f;out->colours.push_back(colour);
		}
	}
	return out->indices.empty()?nullptr:out;
}
/** Compensate the known positive landscape material RGB in float vertex colours.
 * Preserve alpha and every unselected vertex; split only selected triangle use. */
inline std::optional<std::shared_ptr<const Scene::MeshDescriptor>> HighlightLandscapeMesh(
	const Landscape::TerrainMesh &geometry,std::shared_ptr<const Scene::MeshDescriptor> mesh,
	const std::optional<HoverRenderItem> &effect,const Scene::MaterialDescriptor &material) {
	if(!effect || !mesh)return mesh;
	if(geometry.faces.size()*3!=geometry.indices.size() || geometry.indices!=mesh->indices || !Scene::ValidateMeshDescriptor(*mesh) || !ApplyHoverTint(*effect,effect->target,material))return {};
	std::shared_ptr<Scene::MeshDescriptor> output;std::map<uint32_t,uint32_t> split;
	for(size_t face=0;face<geometry.faces.size();++face)if(geometry.faces[face].owner==effect->target && (!effect->surface_layer || (geometry.faces[face].role==Landscape::SurfaceRole::Ground)==(*effect->surface_layer==PickLayer::Terrain))) {
		if(!output)output=std::make_shared<Scene::MeshDescriptor>(*mesh);
		for(size_t corner=0;corner<3;++corner) {
			const auto old=mesh->indices[face*3+corner];const auto [at,added]=split.emplace(old,uint32_t(output->positions.size()));
			if(added) {
				output->positions.push_back(mesh->positions[old]);output->normals.push_back(mesh->normals[old]);output->uv0.push_back(mesh->uv0[old]);output->company_mask.push_back(mesh->company_mask[old]);
				auto colour=mesh->colours[old];
				for(size_t c=0;c<3;++c) {if(material.base_colour[c]<=0)return {};colour[c]=colour[c]*.65f+effect->tint[c]*.35f/material.base_colour[c];}
				output->colours.push_back(colour);
			}
			output->indices[face*3+corner]=at->second;
		}
	}
	return output?std::shared_ptr<const Scene::MeshDescriptor>(std::move(output)):mesh;
}
}
#endif
