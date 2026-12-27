/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_VISUAL_CAPTURE_H
#define WORLD3D_VISUAL_CAPTURE_H
#include "../../world3d/scene/semantic_ids.h"
#include "../../world3d/backend/object_resources.h"
#include <map>

struct World3DVisualCapture {
	uint64_t generation = 0, present_sequence = 0;
	bool reverse_depth = false;
	World3D::Scene::SemanticCapture ids;
	std::vector<uint8_t> colour;
	std::vector<float> depth;
};

inline bool World3DVisualCaptureAdmitted(bool enabled, uint64_t generation, uint64_t expected,
	uint64_t present, uint32_t width, uint32_t height, bool scene_changed)
{
	return enabled && generation && generation==expected && present && width && height &&
		uint64_t(width)*height<=4u*1024u*1024u && !scene_changed;
}

/** Opt-in owned copies of successful native uploads, keyed by actual native tokens. */
struct World3DVisualScene {
	struct Object { uint64_t mesh, material; World3D::Backend::ObjectDescriptor descriptor; };
	struct Batch { uint64_t mesh, material; World3D::Scene::InstanceBatch descriptor; };
	struct IndexedMaterialBinding {
		uint64_t indices=0,palette=0;
		std::shared_ptr<const World3D::Scene::IndexedCoverage> coverage;
		std::shared_ptr<const World3D::Scene::TextureDescriptor> index_upload,palette_upload;
	};
	std::map<uint64_t,std::shared_ptr<const World3D::Scene::TextureDescriptor>> textures;
	std::map<uint64_t,IndexedMaterialBinding> indexed_materials;
	uint64_t indexed_source_epoch=0,indexed_palette_revision=0;
	bool CanRetainTexture(uint64_t token,uint64_t bytes) const
	{
		constexpr uint64_t limit=128u*1024u*1024u;
		if(bytes>limit || (!this->textures.contains(token) && this->textures.size()>=65535))return false;
		for(const auto &[id,texture]:this->textures)if(id!=token && texture) {
			if(texture->bytes.size()>limit-bytes)return false;bytes+=texture->bytes.size();
		}
		return true;
	}
	World3D::Backend::Status PublishIndexedCoverage(uint64_t material,uint64_t source,uint64_t palette_revision,uint64_t remap_revision)
	{
		using namespace World3D;
		const auto bad=[] {return Backend::Failure(Backend::ErrorCategory::InvalidData,"indexed coverage upload/source rejected");};
		const auto mat=this->materials.find(material);const auto pair=this->indexed_materials.find(material);
		if(!source || source<this->indexed_source_epoch || (source==this->indexed_source_epoch && palette_revision<this->indexed_palette_revision) ||
			mat==this->materials.end() || pair==this->indexed_materials.end() || !mat->second.texture || !mat->second.palette_texture)return bad();
		auto &binding=pair->second;const auto indices=this->textures.find(binding.indices),palette=this->textures.find(binding.palette);
		if(!binding.indices || !binding.palette || indices==this->textures.end() || palette==this->textures.end() || !indices->second || !palette->second)return bad();
		const auto &uploaded=*palette->second;
		if(uploaded.format!=Scene::TextureFormat::RGBA8_sRGB || uploaded.width!=256 || uploaded.height!=1 || !Scene::ValidateTextureDescriptor(uploaded))return bad();
		Scene::IndexedPaletteLut lut;lut.source_epoch=source;lut.palette_revision=palette_revision;lut.remap_revision=remap_revision;
		std::copy_n(uploaded.bytes.begin(),lut.rgba.size(),lut.rgba.begin());
		auto coverage=Scene::CreateIndexedCoverage(*indices->second,lut,mat->second);if(!coverage)return coverage.GetError();
		auto owned=std::make_shared<const Scene::IndexedCoverage>(std::move(coverage.Value()));
		binding.coverage=std::move(owned);binding.index_upload=indices->second;binding.palette_upload=palette->second;
		this->indexed_source_epoch=source;this->indexed_palette_revision=palette_revision;return Backend::Status::Ok();
	}
	std::map<uint64_t, std::shared_ptr<const World3D::Scene::MeshDescriptor>> meshes;
	std::map<uint64_t, World3D::Scene::MaterialDescriptor> materials;
	std::map<uint64_t, Object> objects;
	std::map<uint64_t, Batch> batches;
	bool CanRetainMesh(uint64_t token,uint64_t vertices,uint64_t indices) const
	{
		constexpr uint64_t limit=256u*1024u*1024u;
		if(vertices>limit/80 || indices>limit/4 || this->meshes.size()>=65535) return false;
		uint64_t bytes=vertices*80+indices*4;
		for(const auto &[key,mesh]:this->meshes) if(key!=token && mesh) {
			bytes+=mesh->positions.size()*80+mesh->indices.size()*4;
			if(bytes>limit) return false;
		}
		return bytes<=limit;
	}
	bool CanRetainBatch(uint64_t token,uint64_t count) const
	{
		if(count>1024u*1024u || this->batches.size()>=65535) return false;
		for(const auto &[key,batch]:this->batches) if(key!=token) {
			count+=batch.descriptor.instances.size(); if(count>1024u*1024u) return false;
		}
		return true;
	}
	std::optional<std::vector<World3D::Scene::SemanticPrimitive>> Primitives(std::string *reason=nullptr) const
	{
		using namespace World3D::Scene;
		std::vector<SemanticPrimitive> result;
		const auto append=[&](uint64_t mesh,uint64_t material,const InstanceDescriptor &instance,RenderLayer layer) {
			const auto m=this->meshes.find(mesh); const auto mat=this->materials.find(material);
			if(m==this->meshes.end() || !m->second || mat==this->materials.end()) { if(reason)*reason="live visual resource missing: mesh="+std::to_string(mesh)+" material="+std::to_string(material); return false; }
			if(result.size()>=65535 || m->second->indices.size()>2u*1024u*1024u) { if(reason)*reason="visual per-draw/key capacity exceeded"; return false; }
			std::shared_ptr<const IndexedCoverage> coverage;
			if(mat->second.texture || mat->second.palette_texture) {
				const auto pair=this->indexed_materials.find(material);
				if(!mat->second.texture || !mat->second.palette_texture || pair==this->indexed_materials.end()) {if(reason)*reason="indexed visual binding missing";return false;}
				const auto &binding=pair->second;const auto index=this->textures.find(binding.indices),palette=this->textures.find(binding.palette);
				if(!binding.coverage || index==this->textures.end() || palette==this->textures.end() || !index->second || !palette->second ||
					binding.index_upload!=index->second || binding.palette_upload!=palette->second ||
					binding.coverage->lut.source_epoch!=this->indexed_source_epoch || binding.coverage->lut.palette_revision!=this->indexed_palette_revision) {
					if(reason)*reason="indexed visual coverage is stale or unpublished";return false;
				}
				coverage=binding.coverage;
			}
			result.push_back({m->second,mat->second,instance,layer,std::move(coverage)}); return true;
		};
		for(const auto &[token,object]:this->objects) {
			const auto matrix=BuildObjectMatrix(object.descriptor.transform); if(!matrix) return {};
			InstanceDescriptor instance; instance.object_id=object.descriptor.key;
			for(size_t r=0;r<3;++r) for(size_t c=0;c<4;++c) instance.transform[r*4+c]=matrix->values[c*4+r];
			if(!append(object.mesh,object.material,instance,object.descriptor.layer)) return {};
		}
		for(const auto &[token,batch]:this->batches) for(const auto &packed:batch.descriptor.instances) {
			const auto &key=packed.object_id;
			InstanceDescriptor instance{packed.transform,packed.colour,packed.company_colour,
				{static_cast<World3D::RenderObjectCategory>(key[0]),key[1],uint64_t(key[2])|(uint64_t(key[3])<<32)}};
			if(!append(batch.mesh,batch.material,instance,batch.descriptor.key.layer)) return {};
		}
		std::stable_sort(result.begin(),result.end(),[](const auto &a,const auto &b) {
			return World3D::Scene::SemanticKey{a.instance.object_id,a.layer}<World3D::Scene::SemanticKey{b.instance.object_id,b.layer};
		});
		return result;
	}
};
#endif
