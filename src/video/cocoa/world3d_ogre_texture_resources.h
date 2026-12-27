/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_OGRE_TEXTURE_RESOURCES_H
#define WORLD3D_OGRE_TEXTURE_RESOURCES_H
#include "../../world3d/backend/texture_resources.h"
#include <memory>
namespace Ogre { class Root; class TextureGpu; }

/** Native byte storage. Borrowed lookup requires the caller's C1 material pin. */
class World3DOgreTextureResources final : public World3D::Backend::ITextureStorage {
public:
	explicit World3DOgreTextureResources(Ogre::Root &);
	~World3DOgreTextureResources() override;
	World3D::Backend::Result<uint64_t> CreateNativeTexture(const World3D::Scene::TextureDescriptor &, bool) override;
	World3D::Backend::Status UpdateNativeTexture(uint64_t, const World3D::Scene::TextureDescriptor &) override;
	World3D::Backend::Status DestroyNativeTexture(uint64_t) override;
	Ogre::TextureGpu *FindNativeTexture(uint64_t) const;
	size_t LiveCount() const;
	World3D::Backend::Status Clear();
private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};
#endif /* WORLD3D_OGRE_TEXTURE_RESOURCES_H */
