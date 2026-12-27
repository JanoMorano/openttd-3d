/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ogre_backend.cpp Engine-backed lifecycle shell behind the World3D facade (W04-008). */

#include "../../stdafx.h"

#include "ogre_backend.h"
#include "../frontend/render_guard.h"

#include "../../core/format.hpp"

#include "../../safeguards.h"

namespace World3D::Backend {

OgreRenderBackend::OgreRenderBackend(std::unique_ptr<IEngineSession> session, RendererConfig config) : session(std::move(session)), config(std::move(config)), textures(this->guard, this->thread_guard, this->session == nullptr ? nullptr : this->session->TextureStorage()), meshes(this->guard, this->thread_guard, this->session == nullptr ? nullptr : this->session->MeshStorage()), materials(this->guard, this->thread_guard, this->session == nullptr ? nullptr : this->session->MaterialStorage(), false, &this->textures), instances(this->guard, this->thread_guard, this->meshes, this->materials, this->session == nullptr ? nullptr : this->session->InstanceStorage()), objects(this->guard,this->thread_guard,this->meshes,this->materials,this->session == nullptr ? nullptr : this->session->ObjectStorage())
{
}

OgreRenderBackend::~OgreRenderBackend()
{
	/* A caller that drops the backend without shutting it down still gets the
	 * reverse-order teardown; nothing outlives this object. */
	this->TearDown();
}

LifecycleState OgreRenderBackend::State() const
{
	return this->guard.State();
}

uint32_t OgreRenderBackend::LiveObjectCount() const
{
	return this->session == nullptr ? 0 : this->session->LiveObjectCount();
}

void OgreRenderBackend::TearDown() noexcept
{
	if (this->session == nullptr) return;
	this->objects.ReleaseAll();
	this->instances.ReleaseAll();
	this->meshes.ReleaseAll();
	this->materials.ReleaseAll();
	this->textures.ReleaseAll();
	while (this->created_stages > 0) {
		--this->created_stages;
		this->session->Destroy(ENGINE_STAGES[this->created_stages]);
	}
	this->materials.InvalidateAfterDeviceTeardown();
	this->textures.InvalidateAfterDeviceTeardown();
	this->frame_submitted = false;
}

Status OgreRenderBackend::Initialize(const SurfaceExtent &extent)
{
	const Status on_thread = this->thread_guard.Admit(LifecycleCall::Initialize);
	if (!on_thread) return on_thread;
	const Status admitted = this->guard.Admit(LifecycleCall::Initialize);
	if (!admitted) return admitted;
	if (this->session == nullptr) return Failure(ErrorCategory::Internal, "the backend was created without an engine session");
	const Status valid = this->config.Validate();
	if (!valid) return valid;
	if (!extent.IsValid()) return Failure(ErrorCategory::InvalidData, "surface extent was empty or smaller than its logical size");
	this->objects.ReleaseAll();

	for (size_t index = 0; index < ENGINE_STAGES.size(); ++index) {
		const Status created = this->session->Create(ENGINE_STAGES[index], this->config, extent);
		if (!created) {
			/* Everything that exists is released before the error leaves, so a
			 * failed Initialize costs nothing and may be retried. */
			this->TearDown();
			return Failure(created.GetError().Category(), fmt::format("creating the {} failed", EngineStageName(ENGINE_STAGES[index])), created.GetError());
		}
		this->created_stages = index + 1;
	}

	this->extent = extent;
	/* The driving thread, not the constructing one, owns the device. */
	this->thread_guard.Claim();
	this->guard.Completed(LifecycleCall::Initialize);
	return Status::Ok();
}

Status OgreRenderBackend::Resize(const SurfaceExtent &extent)
{
	const Status on_thread = this->thread_guard.Admit(LifecycleCall::Resize);
	if (!on_thread) return on_thread;
	const Status admitted = this->guard.Admit(LifecycleCall::Resize);
	if (!admitted) return admitted;
	if (!extent.IsValid()) return Failure(ErrorCategory::InvalidData, "surface extent was empty or smaller than its logical size");
	this->instances.ReleaseAll();
	this->objects.ReleaseAll();
	this->meshes.ReleaseAll();
	this->materials.ReleaseAll();
	const Status released = this->textures.ReleaseAll();
	if (!released) return released;
	const Status resized = this->session->Resize(extent);
	if (!resized) {
		if (resized.GetError().Category() == ErrorCategory::DeviceLost) {
			this->TearDown();
			this->guard.Lost();
		}
		return resized;
	}
	this->extent = extent;
	this->guard.Completed(LifecycleCall::Resize);
	return Status::Ok();
}

Status OgreRenderBackend::BeginFrame()
{
	const Status on_thread = this->thread_guard.Admit(LifecycleCall::BeginFrame);
	if (!on_thread) return on_thread;
	const Status admitted = this->guard.Admit(LifecycleCall::BeginFrame);
	if (!admitted) return admitted;
	this->frame_submitted = false;
	this->guard.Completed(LifecycleCall::BeginFrame);
	return Status::Ok();
}

Status OgreRenderBackend::Submit()
{
	const Status on_thread = this->thread_guard.Admit(LifecycleCall::Submit);
	if (!on_thread) return on_thread;
	const Status admitted = this->guard.Admit(LifecycleCall::Submit);
	if (!admitted) return admitted;
	this->frame_submitted = true;
	this->guard.Completed(LifecycleCall::Submit);
	return Status::Ok();
}

Status OgreRenderBackend::CompositeGui()
{
	if (!Frontend::ProcessRenderGuard().RecordClassicWork(Frontend::ClassicWork::GuiUpload)) {
		return Failure(ErrorCategory::Internal, "Classic GUI composition is forbidden in V2");
	}
	const Status on_thread = this->thread_guard.Admit(LifecycleCall::CompositeGui);
	if (!on_thread) return on_thread;
	const Status admitted = this->guard.Admit(LifecycleCall::CompositeGui);
	if (!admitted) return admitted;
	this->guard.Completed(LifecycleCall::CompositeGui);
	return Status::Ok();
}

Status OgreRenderBackend::EndFrame()
{
	const Status on_thread = this->thread_guard.Admit(LifecycleCall::EndFrame);
	if (!on_thread) return on_thread;
	const Status admitted = this->guard.Admit(LifecycleCall::EndFrame);
	if (!admitted) return admitted;
	/* An empty frame still presents: the world pass is optional while the
	 * scene is empty, and the drawable must not be held across frames. */
	const Status rendered = this->session->RenderFrame();
	if (!rendered) {
		if (rendered.GetError().Category() == ErrorCategory::DeviceLost) {
			this->TearDown();
			this->guard.Lost();
		}
		return rendered;
	}
	++this->frames;
	this->frame_submitted = false;
	this->guard.Completed(LifecycleCall::EndFrame);
	return Status::Ok();
}

Status OgreRenderBackend::Suspend()
{
	const Status on_thread = this->thread_guard.Admit(LifecycleCall::Suspend);
	if (!on_thread) return on_thread;
	const Status admitted = this->guard.Admit(LifecycleCall::Suspend);
	if (!admitted) return admitted;
	const Status stopped = this->session->SetPresenting(false);
	if (!stopped) return stopped;
	this->guard.Completed(LifecycleCall::Suspend);
	return Status::Ok();
}

Status OgreRenderBackend::Resume()
{
	const Status on_thread = this->thread_guard.Admit(LifecycleCall::Resume);
	if (!on_thread) return on_thread;
	const Status admitted = this->guard.Admit(LifecycleCall::Resume);
	if (!admitted) return admitted;
	const Status resumed = this->session->SetPresenting(true);
	if (!resumed) {
		if (resumed.GetError().Category() == ErrorCategory::DeviceLost) {
			this->TearDown();
			this->guard.Lost();
		}
		return resumed;
	}
	this->guard.Completed(LifecycleCall::Resume);
	return Status::Ok();
}

Status OgreRenderBackend::Shutdown()
{
	const Status on_thread = this->thread_guard.Admit(LifecycleCall::Shutdown);
	if (!on_thread) return on_thread;
	const Status admitted = this->guard.Admit(LifecycleCall::Shutdown);
	if (!admitted) return admitted;
	this->TearDown();
	this->thread_guard.Release();
	this->guard.Completed(LifecycleCall::Shutdown);
	return Status::Ok();
}

}
