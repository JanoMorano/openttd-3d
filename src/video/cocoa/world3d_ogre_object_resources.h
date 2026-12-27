/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_OGRE_OBJECT_RESOURCES_H
#define WORLD3D_OGRE_OBJECT_RESOURCES_H
#include "../../world3d/backend/object_resources.h"
namespace Ogre { class Root; class SceneManager; }
class World3DOgreMeshResources;
class World3DOgreMaterialResources;
class World3DOgreObjectResources final : public World3D::Backend::IObjectStorage {
public:
	World3DOgreObjectResources(Ogre::Root &, Ogre::SceneManager &, World3DOgreMeshResources &, World3DOgreMaterialResources &);
	~World3DOgreObjectResources() override;
	World3D::Backend::Result<uint64_t> CreateNativeObject(uint64_t, uint64_t, const World3D::Backend::ObjectDescriptor &) override;
	World3D::Backend::Status UpdateNativeObject(uint64_t, const World3D::Backend::ObjectDescriptor &) override;
	World3D::Backend::Status DestroyNativeObject(uint64_t) override;
	size_t LiveCount() const;
private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};
#endif
