/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "world3d_ogre_frame_fence.h"
#include "OgreRoot.h"
#include "OgreRenderSystem.h"
#include "Vao/OgreVaoManager.h"
#include <algorithm>
using namespace World3D::Backend;
World3DOgreFrameFence::World3DOgreFrameFence(Ogre::Root &root) : root(root) { this->owner.Claim(); }
Result<FrameProgress> World3DOgreFrameFence::Progress()
{
	const auto admitted=this->owner.Admit("native frame progress"); if (!admitted) return admitted.GetError();
	try {
		auto *vao=this->root.getRenderSystem()->getVaoManager(); const uint32_t current=vao->getFrameCount();
		if (current<this->previous) this->era+=uint64_t{1}<<32;
		this->previous=current; const uint64_t submitted=this->era+current;
		const uint64_t ring=vao->getDynamicBufferMultiplier();
		/* Frame tag n names native frame n-1. Older-than-ring frames are complete. */
		this->completed=std::max(this->completed,submitted>ring?submitted-ring:0);
		for (uint64_t tag=submitted;tag>this->completed;--tag) {
			if (vao->isFrameFinished(static_cast<uint32_t>(tag-1))) { this->completed=tag; break; }
		}
		return FrameProgress{submitted,this->completed};
	} catch (const std::exception &error) { return Error(ErrorCategory::Internal,error.what()); }
}
Status World3DOgreFrameFence::WaitIdle()
{
	const auto admitted=this->owner.Admit("native frame idle wait"); if (!admitted) return admitted;
	try {
		auto *vao=this->root.getRenderSystem()->getVaoManager(); vao->waitForSpecificFrameToFinish(vao->getFrameCount());
		return Status::Ok();
	} catch (const std::exception &error) { return Failure(ErrorCategory::Internal,error.what()); }
}
