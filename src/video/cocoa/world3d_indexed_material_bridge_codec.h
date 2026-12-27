/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_INDEXED_MATERIAL_BRIDGE_CODEC_H
#define WORLD3D_INDEXED_MATERIAL_BRIDGE_CODEC_H
#include "world3d_candidate_bridge_api.h"
#include "../../world3d/backend/result.h"
#include "../../world3d/scene/material_descriptor.h"

struct World3DIndexedMaterialValue {
	World3D::Scene::MaterialDescriptor descriptor;
	uint64_t index_token, palette_token;
};

struct World3DIndexedCoverageValue {
	uint64_t material,source_epoch,palette_revision,remap_revision;
};
inline W3DBridgeIndexedCoverageDescriptor World3DIndexedCoverageToWire(uint64_t generation,uint64_t material,uint64_t source_epoch,uint64_t palette_revision,uint64_t remap_revision)
{
	return {sizeof(W3DBridgeIndexedCoverageDescriptor),1u,generation,material,source_epoch,palette_revision,remap_revision};
}
inline World3D::Backend::Result<World3DIndexedCoverageValue> World3DCopyIndexedCoverageFromWire(const W3DBridgeIndexedCoverageDescriptor &wire,uint64_t generation)
{
	if (wire.size!=sizeof(wire) || wire.version!=1 || !generation || wire.generation!=generation || !wire.material || !wire.source_epoch)
		return World3D::Backend::Error(World3D::Backend::ErrorCategory::InvalidData,"indexed coverage metadata rejected");
	return World3DIndexedCoverageValue{wire.material,wire.source_epoch,wire.palette_revision,wire.remap_revision};
}

inline W3DBridgeIndexedMaterialDescriptor World3DIndexedMaterialToWire(const World3D::Scene::MaterialDescriptor &d, uint64_t generation, uint64_t index_token, uint64_t palette_token)
{
	return {{sizeof(W3DBridgeIndexedMaterialDescriptor),1u,generation,d.texture.Value(),
		{d.base_colour[0],d.base_colour[1],d.base_colour[2],d.base_colour[3]},d.roughness,d.metalness,d.alpha_cutoff,
		static_cast<uint32_t>(d.mode),(d.double_sided?1u:0u)|(d.cast_shadows?2u:0u)|(d.receive_shadows?4u:0u)|(d.own_light?8u:0u)|(d.sky_cloud?16u:0u)|(d.cloud_shadow?32u:0u)|(d.water_shine?64u:0u),0u},
		d.palette_texture.Value(),index_token,palette_token};
}

inline World3D::Backend::Result<World3DIndexedMaterialValue> World3DCopyIndexedMaterialFromWire(const W3DBridgeIndexedMaterialDescriptor &wire, uint64_t generation)
{
	using namespace World3D;
	const auto &input=wire.material;
	if (input.size!=sizeof(wire) || input.version!=1 || !generation || input.generation!=generation || input.mode>3 || input.flags>127 || input.reserved) {
		return Backend::Error(Backend::ErrorCategory::InvalidData,"indexed material wire header rejected");
	}
	if (!input.texture || !wire.palette_texture || !wire.index_native_token || !wire.palette_native_token) {
		return Backend::Error(Backend::ErrorCategory::InvalidData,"indexed material wire pair rejected");
	}
	Scene::MaterialDescriptor descriptor;
	descriptor.mode=static_cast<Scene::MaterialMode>(input.mode);
	for (size_t i=0;i<4;++i) descriptor.base_colour[i]=input.base_colour[i];
	descriptor.texture=Backend::TextureHandle::FromValue(input.texture);
	descriptor.palette_texture=Backend::TextureHandle::FromValue(wire.palette_texture);
	descriptor.roughness=input.roughness; descriptor.metalness=input.metalness; descriptor.alpha_cutoff=input.alpha_cutoff;
	descriptor.double_sided=(input.flags&1)!=0; descriptor.cast_shadows=(input.flags&2)!=0; descriptor.receive_shadows=(input.flags&4)!=0; descriptor.own_light=(input.flags&8)!=0; descriptor.sky_cloud=(input.flags&16)!=0; descriptor.cloud_shadow=(input.flags&32)!=0; descriptor.water_shine=(input.flags&64)!=0;
	if (!Scene::ValidateMaterialDescriptor(descriptor)) return Backend::Error(Backend::ErrorCategory::InvalidData,"invalid indexed material wire scalars");
	return World3DIndexedMaterialValue{descriptor,wire.index_native_token,wire.palette_native_token};
}
#endif
