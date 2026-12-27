/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_LIFECYCLE_H
#define WORLD3D_FRONTEND_LIFECYCLE_H
#include "contracts.h"

namespace World3D::Frontend {
enum class SurfaceState { Unbound, Ready, Suspended, Failed, Stopped };

/** Render-owner values only. Worker queues carry copies of stamps, never OS pointers. */
class FrontendLifecycle {
public:
	Backend::Status Attach(uint64_t generation, Backend::SurfaceExtent extent);
	Backend::Status SurfaceChanged(Backend::SurfaceExtent extent);
	Backend::Status PublishScene(uint64_t revision, uint64_t world_epoch);
	Backend::Status Admit(SceneStamp frame) const;
	void SetFocused(bool focused);
	void Fail();
	void Stop();
	SceneStamp Stamp() const { return this->stamp; }
	Backend::SurfaceExtent Extent() const { return this->extent; }
	SurfaceState State() const { return this->state; }
	bool CaptureAllowed() const { return this->state == SurfaceState::Ready && this->focused; }
private:
	SceneStamp stamp{};
	Backend::SurfaceExtent extent{};
	SurfaceState state = SurfaceState::Unbound;
	bool focused = false;
};
}
#endif
