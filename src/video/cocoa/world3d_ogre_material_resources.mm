/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "world3d_ogre_material_resources.h"
#include "world3d_ogre_texture_resources.h"
#include "world3d_ogre_instanced_hlms.h"
#include "OgreRoot.h"
#include "OgreHlmsManager.h"
#include "OgreHlmsPbs.h"
#include "OgreHlmsPbsDatablock.h"
#include "OgreRenderSystem.h"
#include "OgreTextureGpu.h"
#include "Vao/OgreVaoManager.h"
using namespace World3D::Backend;
struct World3DOgreMaterialResources::Impl {
	Ogre::Root &root;
	World3DOgreTextureResources *textures;
	RenderThreadGuard thread;
	ResourceTable<ResourceKind::Material, Ogre::HlmsDatablock *> table;
	std::vector<MaterialHandle> live;
	uint64_t serial = 0;
	Impl(Ogre::Root &root, World3DOgreTextureResources *textures) : root(root), textures(textures) { thread.Claim(); }
};
World3DOgreMaterialResources::World3DOgreMaterialResources(Ogre::Root &root, World3DOgreTextureResources *textures) : impl(std::make_unique<Impl>(root, textures)) {}
World3DOgreMaterialResources::~World3DOgreMaterialResources() { this->Clear(); }
Result<uint64_t> World3DOgreMaterialResources::CreateNativeMaterial(const World3D::Scene::MaterialDescriptor &d)
{
	const auto admitted = this->impl->thread.Admit("native material create");
	if (!admitted) return admitted.GetError();
	if (!World3D::Scene::ValidateMaterialDescriptor(d) || d.texture) return Error(ErrorCategory::InvalidData, "invalid material or unresolved texture");
	auto *hlms = this->impl->root.getHlmsManager()->getHlms(Ogre::HLMS_PBS);
	if (!hlms) return Error(ErrorCategory::MissingResource, "PBS HLMS unavailable");
	Ogre::HlmsDatablock *block = nullptr;
	try {
		Ogre::HlmsMacroblock macro;
		macro.mCullMode = d.double_sided ? Ogre::CULL_NONE : Ogre::CULL_CLOCKWISE;
		macro.mDepthWrite = d.mode != World3D::Scene::MaterialMode::Transparent || d.own_light; // Clouds, smoke and fire have flat solid faces.
		const auto name = "World3DMaterial" + std::to_string(++this->impl->serial);
		block = hlms->createDatablock(name, name, macro, Ogre::HlmsBlendblock(), Ogre::HlmsParamVec());
		auto *pbs = static_cast<Ogre::HlmsPbsDatablock *>(block);
		pbs->setWorkflow(Ogre::HlmsPbsDatablock::MetallicWorkflow);
		pbs->setRoughness(d.roughness); pbs->setMetalness(d.metalness);
		pbs->setTwoSidedLighting(d.double_sided); pbs->setReceiveShadows(d.receive_shadows);
		const Ogre::Vector3 colour(d.base_colour[0], d.base_colour[1], d.base_colour[2]);
		pbs->setBackgroundDiffuse(Ogre::ColourValue(1, 1, 1, d.base_colour[3]));
		pbs->setDiffuse(d.mode == World3D::Scene::MaterialMode::Emissive || d.own_light ? Ogre::Vector3::ZERO : colour);
		if (d.mode == World3D::Scene::MaterialMode::Emissive || d.own_light) {
			pbs->setEmissive(colour);
			pbs->setSpecular(Ogre::Vector3::ZERO); // Its own colour only: the sun must not add a highlight.
		}
		if (d.mode == World3D::Scene::MaterialMode::Cutout) {
			/* PBS discards when threshold CMP alpha, so equality must survive. */
			pbs->setAlphaTest(Ogre::CMPF_GREATER, false, true);
			pbs->setAlphaTestThreshold(d.alpha_cutoff);
		}
		if (d.mode == World3D::Scene::MaterialMode::Transparent) pbs->setTransparency(d.base_colour[3], Ogre::HlmsPbsDatablock::Fade, false);
		if (d.sky_cloud || d.cloud_shadow || d.water_shine) {
			if (auto *sky = dynamic_cast<World3DOgreInstancedHlms *>(hlms)) sky->SetSky(block, {d.sky_cloud, d.cloud_shadow, d.water_shine});
		}
		const auto handle = this->impl->table.Create(block); this->impl->live.push_back(handle);
		return handle.Value();
	} catch (const std::exception &e) {
		if (block) hlms->destroyDatablock(block->getName());
		return Error(ErrorCategory::Internal, e.what());
	}
}
Result<uint64_t> World3DOgreMaterialResources::CreateNativeIndexedMaterial(const World3D::Scene::MaterialDescriptor &d, uint64_t index_token, uint64_t palette_token)
{
	const auto admitted = this->impl->thread.Admit("native indexed material create");
	if (!admitted) return admitted.GetError();
	if (!World3D::Scene::ValidateMaterialDescriptor(d) || !d.texture || !d.palette_texture) return Error(ErrorCategory::InvalidData, "indexed material requires a complete core texture pair");
	if (!this->impl->textures) return Error(ErrorCategory::Unsupported, "native indexed texture provider unavailable");
	auto *index = this->impl->textures->FindNativeTexture(index_token);
	auto *palette = this->impl->textures->FindNativeTexture(palette_token);
	if (!index || !palette || (index->getPixelFormat() != Ogre::PFG_R8_UNORM && index->getPixelFormat() != Ogre::PFG_BC3_UNORM_SRGB) || palette->getPixelFormat() != Ogre::PFG_RGBA8_UNORM_SRGB || palette->getWidth() != 256 || palette->getHeight() != 1) return Error(ErrorCategory::InvalidData, "invalid native index/palette texture pair");
	auto *hlms = dynamic_cast<World3DOgreInstancedHlms *>(this->impl->root.getHlmsManager()->getHlms(Ogre::HLMS_PBS));
	if (!hlms) return Error(ErrorCategory::Unsupported, "indexed material requires World3D PBS HLMS");
	auto plain = d; plain.texture = {}; plain.palette_texture = {};
	const auto created = this->CreateNativeMaterial(plain);
	if (!created) return created.GetError();
	try {
		auto *block = static_cast<Ogre::HlmsPbsDatablock *>(this->FindNativeMaterial(created.Value()));
		block->setAlphaTest(Ogre::CMPF_GREATER, false, true);
		block->setAlphaTestThreshold(d.mode == World3D::Scene::MaterialMode::Cutout ? d.alpha_cutoff : 0.0f);
		hlms->BindIndexedMaterial(block, index, palette);
		return created.Value();
	} catch (const std::exception &e) {
		this->DestroyNativeMaterial(created.Value());
		return Error(ErrorCategory::Internal, e.what());
	}
}
Status World3DOgreMaterialResources::DestroyNativeMaterial(uint64_t token)
{
	const auto admitted = this->impl->thread.Admit("native material destroy");
	if (!admitted) return admitted;
	const auto handle = MaterialHandle::FromValue(token);
	auto *entry = this->impl->table.Get(handle);
	if (!entry) return Failure(ErrorCategory::InvalidData, "stale native material");
	if (!(*entry)->getLinkedRenderables().empty()) return Failure(ErrorCategory::InvalidData, "material is still bound to scene objects");
	try {
		this->impl->root.getRenderSystem()->getVaoManager()->waitForTailFrameToFinish();
		auto *block = *entry;
		auto *creator = block->getCreator();
		auto *indexed = dynamic_cast<World3DOgreInstancedHlms *>(creator);
		creator->destroyDatablock(block->getName());
		if (indexed) { indexed->UnbindIndexedMaterial(block); indexed->SetSky(block, {}); }
		this->impl->table.Destroy(handle); std::erase(this->impl->live, handle);
		return Status::Ok();
	} catch (const std::exception &e) { return Failure(ErrorCategory::Internal, e.what()); }
}
Ogre::HlmsDatablock *World3DOgreMaterialResources::FindNativeMaterial(uint64_t token) const
{
	if (!this->impl->thread.Admit("native material lookup")) return nullptr;
	auto *entry = this->impl->table.Get(MaterialHandle::FromValue(token));
	return entry ? *entry : nullptr;
}
size_t World3DOgreMaterialResources::LiveCount() const { return this->impl->table.LiveCount(); }
void World3DOgreMaterialResources::Clear()
{
	if (!this->impl->thread.Admit("clear native materials")) return;
	const auto live = this->impl->live;
	for (auto handle : live) this->DestroyNativeMaterial(handle.Value());
}
