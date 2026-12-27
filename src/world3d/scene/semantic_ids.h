/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_SCENE_SEMANTIC_IDS_H
#define WORLD3D_SCENE_SEMANTIC_IDS_H
#include "instance_batch.h"
#include "mesh_descriptor.h"
#include "material_descriptor.h"
#include "render_transform.h"
#include "indexed_coverage.h"
#include <memory>
#include <algorithm>
namespace World3D::Scene {
struct SemanticKey { RenderObjectKey object; RenderLayer layer=RenderLayer::OpaqueObjects; auto operator<=>(const SemanticKey &) const = default; };
class SemanticIdTable {
public:
	static std::optional<SemanticIdTable> Build(std::span<const SemanticKey> input)
	{
		for (const auto &key:input) if (!key.object.IsValid() || key.layer>RenderLayer::Selection) return {};
		SemanticIdTable result; result.keys.assign(input.begin(),input.end()); std::sort(result.keys.begin(),result.keys.end());
		result.keys.erase(std::unique(result.keys.begin(),result.keys.end()),result.keys.end());
		if (result.keys.size()>0xffffff) return {};
		return result;
	}
	std::optional<uint32_t> Index(SemanticKey key) const
	{
		const auto it=std::lower_bound(this->keys.begin(),this->keys.end(),key);
		if (it==this->keys.end() || *it!=key) return {};
		return static_cast<uint32_t>(it-this->keys.begin()+1);
	}
	std::optional<SemanticKey> Decode(std::array<uint8_t,3> rgb) const
	{
		const uint32_t index=uint32_t(rgb[0])|(uint32_t(rgb[1])<<8)|(uint32_t(rgb[2])<<16);
		return index && index<=this->keys.size() ? std::optional(this->keys[index-1]) : std::nullopt;
	}
	std::span<const SemanticKey> Keys() const { return this->keys; }
private:
	std::vector<SemanticKey> keys;
};
inline std::optional<std::array<uint8_t,3>> EncodeSemanticIndex(uint32_t index)
{
	if (index>0xffffff) return {};
	return std::array<uint8_t,3>{static_cast<uint8_t>(index),static_cast<uint8_t>(index>>8),static_cast<uint8_t>(index>>16)};
}
struct SemanticPrimitive { std::shared_ptr<const MeshDescriptor> mesh; MaterialDescriptor material; InstanceDescriptor instance; RenderLayer layer=RenderLayer::OpaqueObjects; std::shared_ptr<const IndexedCoverage> coverage={}; };
inline std::optional<MeshDescriptor> BuildSemanticMesh(const SemanticPrimitive &input,const SemanticIdTable &table)
{
	if (!input.mesh || !ValidateMeshDescriptor(*input.mesh) || !ValidateMaterialDescriptor(input.material)) return {};
	const bool indexed=input.material.texture && input.material.palette_texture;
	if (input.material.texture || input.material.palette_texture) {
		if (!indexed || !input.coverage || !SampleIndexedAlpha(*input.coverage,{0,0}) ||
			input.coverage->opacity!=input.material.base_colour[3] ||
			input.coverage->alpha_cutoff!=(input.material.mode==MaterialMode::Cutout?input.material.alpha_cutoff:0)) return {};
	}
	const auto index=table.Index({input.instance.object_id,input.layer}); if (!index) return {};
	const auto rgb=EncodeSemanticIndex(*index); if (!rgb) return {};
	for (float v:input.instance.transform) if (!std::isfinite(v)) return {};
	for (const auto &colour:{input.instance.colour,input.instance.company_colour}) for (float v:colour) if (!std::isfinite(v)||v<0||v>1) return {};
	Mat4 matrix{}; matrix.values[15]=1;
	for (size_t row=0;row<3;++row) for (size_t column=0;column<4;++column) matrix.values[column*4+row]=input.instance.transform[row*4+column];
	MeshDescriptor output; const auto &mesh=*input.mesh;
	for (uint32_t source:mesh.indices) {
		const auto position=TransformPoint(matrix,mesh.positions[source]); if (!position) return {};
		if (output.positions.empty()) output.bounds={*position,*position};
		else {
			output.bounds.min={std::min(output.bounds.min.x,position->x),std::min(output.bounds.min.y,position->y),std::min(output.bounds.min.z,position->z)};
			output.bounds.max={std::max(output.bounds.max.x,position->x),std::max(output.bounds.max.y,position->y),std::max(output.bounds.max.z,position->z)};
		}
		const float weight=mesh.company_mask[source];
		const float alpha=indexed?input.material.base_colour[3]:input.material.base_colour[3]*mesh.colours[source][3]*input.instance.colour[3]*(1-weight+weight*input.instance.company_colour[3]);
		output.indices.push_back(static_cast<uint32_t>(output.positions.size())); output.positions.push_back(*position); output.normals.push_back(mesh.normals[source]); output.uv0.push_back(mesh.uv0[source]);
		output.colours.push_back({(*rgb)[0]/255.f,(*rgb)[1]/255.f,(*rgb)[2]/255.f,alpha}); output.company_mask.push_back(0);
	}
	return output;
}
struct SemanticCapture { uint32_t width=0,height=0; SemanticIdTable table; std::vector<uint8_t> rgba; };
}
#endif
