/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_OGRE_FRAME_FENCE_H
#define WORLD3D_OGRE_FRAME_FENCE_H
#include "../../world3d/backend/frame_fence.h"
#include "../../world3d/backend/thread_guard.h"
namespace Ogre { class Root; }
class World3DOgreFrameFence final : public World3D::Backend::IFrameFence {
public:
	explicit World3DOgreFrameFence(Ogre::Root &);
	World3D::Backend::Result<World3D::Backend::FrameProgress> Progress() override;
	World3D::Backend::Status WaitIdle() override;
private:
	Ogre::Root &root;
	World3D::Backend::RenderThreadGuard owner;
	uint32_t previous=0;
	uint64_t era=0,completed=0;
};
#endif
