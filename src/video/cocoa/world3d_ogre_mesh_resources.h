/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_OGRE_MESH_RESOURCES_H
#define WORLD3D_OGRE_MESH_RESOURCES_H
#include "../../world3d/backend/mesh_resources.h"
#include "OgrePrerequisites.h"
#include <memory>
#include <optional>
#include <array>

/** Engine-library-only storage. Mesh lookup is for scene binding, not ownership. */
class World3DOgreMeshResources final : public World3D::Backend::IMeshStorage {
public:
	explicit World3DOgreMeshResources(Ogre::Root &root);
	~World3DOgreMeshResources() override;
	World3D::Backend::Result<uint64_t> CreateNativeMesh(const World3D::Scene::MeshDescriptor &, bool) override;
	World3D::Backend::Status UpdateNativeMesh(uint64_t, const World3D::Scene::MeshDescriptor &) override;
	World3D::Backend::Status DestroyNativeMesh(uint64_t) override;
	World3D::Backend::Result<World3D::Backend::MeshInfo> NativeMeshInfo(uint64_t) override;
	Ogre::MeshPtr FindNativeMesh(uint64_t token) const;
	/** Borrowed Items must unregister before destruction; instance transforms bake into their culling box. */
	World3D::Backend::Status BindItem(uint64_t token,Ogre::Item *item,std::optional<std::array<float,12>> transform = {});
	void UnbindItem(uint64_t token,Ogre::Item *item);
	size_t LiveCount() const;
	void Clear();
private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};
#endif /* WORLD3D_OGRE_MESH_RESOURCES_H */
