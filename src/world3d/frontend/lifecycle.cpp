/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "lifecycle.h"
namespace World3D::Frontend {
Backend::Status FrontendLifecycle::Attach(uint64_t generation, Backend::SurfaceExtent extent)
{
	if (this->state != SurfaceState::Unbound || generation == 0 || !extent.IsValid())
		return Backend::Failure(Backend::ErrorCategory::InvalidData, "surface attach requires fresh valid extent/generation");
	this->stamp = {generation, 1, 0}; this->extent = extent; this->state = SurfaceState::Ready;
	return Backend::Status::Ok();
}

Backend::Status FrontendLifecycle::SurfaceChanged(Backend::SurfaceExtent extent)
{
	if (this->state != SurfaceState::Ready && this->state != SurfaceState::Suspended)
		return Backend::Failure(Backend::ErrorCategory::Unavailable, "surface change requires a live frontend");
	const bool zero = extent.logical_width == 0 || extent.logical_height == 0 || extent.drawable_width == 0 || extent.drawable_height == 0;
	if (!zero && !extent.IsValid()) return Backend::Failure(Backend::ErrorCategory::InvalidData, "surface extent rejected");
	const auto next = zero ? SurfaceState::Suspended : SurfaceState::Ready;
	if (extent == this->extent && next == this->state) return Backend::Status::Ok();
	++this->stamp.surface_generation; this->extent = extent; this->state = next; this->focused = false;
	return Backend::Status::Ok();
}

Backend::Status FrontendLifecycle::PublishScene(uint64_t revision, uint64_t world_epoch)
{
	if ((this->state != SurfaceState::Ready && this->state != SurfaceState::Suspended) || revision <= this->stamp.scene_revision)
		return Backend::Failure(Backend::ErrorCategory::InvalidData, "scene revision is not newer in a live frontend");
	this->stamp.scene_revision = revision; this->stamp.world_epoch = world_epoch;
	return Backend::Status::Ok();
}

Backend::Status FrontendLifecycle::Admit(SceneStamp frame) const
{
	if (this->state != SurfaceState::Ready) return Backend::Failure(Backend::ErrorCategory::Unavailable, "surface is not presenting");
	if (frame.surface_generation != this->stamp.surface_generation || frame.scene_revision != this->stamp.scene_revision || frame.world_epoch != this->stamp.world_epoch)
		return Backend::Failure(Backend::ErrorCategory::InvalidData, "stale surface/scene/world frame");
	return Backend::Status::Ok();
}

void FrontendLifecycle::SetFocused(bool focused) { this->focused = focused && this->state == SurfaceState::Ready; }
void FrontendLifecycle::Fail()
{
	if (this->state == SurfaceState::Stopped || this->state == SurfaceState::Failed) return;
	++this->stamp.surface_generation; this->state = SurfaceState::Failed; this->focused = false;
}
void FrontendLifecycle::Stop()
{
	if (this->state == SurfaceState::Stopped) return;
	++this->stamp.surface_generation; this->state = SurfaceState::Stopped; this->focused = false;
}
}
