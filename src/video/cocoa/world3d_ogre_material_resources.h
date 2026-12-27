/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_OGRE_MATERIAL_RESOURCES_H
#define WORLD3D_OGRE_MATERIAL_RESOURCES_H
#include "../../world3d/backend/material_resources.h"
namespace Ogre { class Root; class HlmsDatablock; }
class World3DOgreTextureResources;
class World3DOgreMaterialResources final : public World3D::Backend::IMaterialStorage {
public:
	explicit World3DOgreMaterialResources(Ogre::Root &, World3DOgreTextureResources * = nullptr);
	~World3DOgreMaterialResources() override;
	World3D::Backend::Result<uint64_t> CreateNativeMaterial(const World3D::Scene::MaterialDescriptor &) override;
	World3D::Backend::Result<uint64_t> CreateNativeIndexedMaterial(const World3D::Scene::MaterialDescriptor &, uint64_t, uint64_t) override;
	World3D::Backend::Status DestroyNativeMaterial(uint64_t) override;
	Ogre::HlmsDatablock *FindNativeMaterial(uint64_t) const;
	size_t LiveCount() const;
	void Clear();
private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};
#endif /* WORLD3D_OGRE_MATERIAL_RESOURCES_H */
