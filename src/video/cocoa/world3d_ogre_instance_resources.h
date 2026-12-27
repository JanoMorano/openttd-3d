/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_OGRE_INSTANCE_RESOURCES_H
#define WORLD3D_OGRE_INSTANCE_RESOURCES_H
#include "../../world3d/backend/instance_resources.h"
#include "../../world3d/scene/instance_batch.h"
#include "OgrePrerequisites.h"
class World3DOgreMeshResources;
class World3DOgreMaterialResources;
class World3DOgreInstancedHlms;
class World3DOgreInstanceResources final : public World3D::Backend::IInstanceStorage {
public:
	World3DOgreInstanceResources(Ogre::Root &, Ogre::SceneManager &, World3DOgreInstancedHlms &, World3DOgreMeshResources &, World3DOgreMaterialResources &);
	~World3DOgreInstanceResources();
	World3D::Backend::Result<uint64_t> Create(uint64_t mesh, uint64_t material, const World3D::Scene::InstanceBatch &);
	World3D::Backend::Status Update(uint64_t token, const World3D::Scene::InstanceBatch &);
	World3D::Backend::Status Destroy(uint64_t token);
	size_t LiveCount() const;
	World3D::Backend::Result<uint64_t> CreateNativeInstances(uint64_t mesh, uint64_t material, const World3D::Scene::InstanceBatch &batch) override { return this->Create(mesh,material,batch); }
	World3D::Backend::Status UpdateNativeInstances(uint64_t token, const World3D::Scene::InstanceBatch &batch) override { return this->Update(token,batch); }
	World3D::Backend::Status DestroyNativeInstances(uint64_t token) override { return this->Destroy(token); }
private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};
#endif /* WORLD3D_OGRE_INSTANCE_RESOURCES_H */
