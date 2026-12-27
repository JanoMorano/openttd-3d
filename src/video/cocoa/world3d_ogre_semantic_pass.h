/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_OGRE_SEMANTIC_PASS_H
#define WORLD3D_OGRE_SEMANTIC_PASS_H
#include "../../world3d/scene/semantic_ids.h"
#include "../../world3d/backend/result.h"
namespace Ogre { class Root; class SceneManager; class Camera; class CompositorWorkspace; }
class World3DOgreMeshResources;
struct World3DSemanticDepthCapture { std::vector<float> values; bool reverse_depth=false; };
class World3DOgreSemanticPass {
public:
	World3DOgreSemanticPass(Ogre::Root &,Ogre::SceneManager &,Ogre::Camera &,Ogre::CompositorWorkspace &,World3DOgreMeshResources &,Ogre::CompositorWorkspace *secondary=nullptr);
	~World3DOgreSemanticPass();
	World3D::Backend::Result<World3D::Scene::SemanticCapture> Render(std::span<const World3D::Scene::SemanticPrimitive>,uint32_t width,uint32_t height,uint32_t batch_vertices=0,World3DSemanticDepthCapture *depth=nullptr);
private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};
#endif
