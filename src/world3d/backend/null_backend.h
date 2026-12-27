/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file null_backend.h Headless backend that records what it was asked to do (W04-006). */

#ifndef WORLD3D_BACKEND_NULL_BACKEND_H
#define WORLD3D_BACKEND_NULL_BACKEND_H

#include "backend.h"
#include "config.h"
#include "handles.h"
#include "mesh_resources.h"
#include "material_resources.h"
#include "texture_resources.h"
#include "instance_resources.h"
#include "object_resources.h"
#include "frame_fence.h"

#include "../../core/format.hpp"

#include <string>
#include <vector>

namespace World3D::Backend {

/**
 * A backend that renders nothing. It obeys the whole W04-002 lifecycle,
 * records every call it accepted and hands out resource handles, but it
 * allocates no GPU object, opens no window and touches no display: the only
 * memory it uses is its own record and its handle tables.
 *
 * That makes it the backend for unit tests, for the dedicated build's guard
 * tests (a dedicated server must reach a renderer that cannot touch a GPU),
 * and for reproducing a call sequence without a machine that can present.
 *
 * The record is deterministic: the same sequence of calls produces the same
 * lines, in the same order, in every run and every process, so two runs can be
 * compared byte for byte.
 */
class NullRenderBackend final : public IRenderBackend, public IFrameFence {
public:
	explicit NullRenderBackend(RendererConfig config = {}) : config(std::move(config)), textures(this->guard, this->thread_guard, nullptr, true), meshes(this->guard, this->thread_guard, nullptr, true), materials(this->guard, this->thread_guard, nullptr, true, &this->textures), instances(this->guard, this->thread_guard, this->meshes, this->materials, nullptr, true), objects(this->guard,this->thread_guard,this->meshes,this->materials,nullptr,true) {}

	LifecycleState State() const override { return this->guard.State(); }
	MeshResources *Meshes() override { return &this->meshes; }
	MaterialResources *Materials() override { return &this->materials; }
	TextureResources *Textures() override { return &this->textures; }
	InstanceResources *Instances() override { return &this->instances; }
	ObjectResources *Objects() override { return &this->objects; }
	IFrameFence *Fence() override { return this; }
	Result<FrameProgress> Progress() override
	{
		const auto admitted=this->thread_guard.Admit("null frame progress"); if (!admitted) return admitted.GetError();
		if (this->guard.State()!=LifecycleState::Ready) return Error(ErrorCategory::Internal,"frame progress requires Ready state");
		return FrameProgress{this->frames,this->frames};
	}
	Status WaitIdle() override { const auto progress=this->Progress(); return progress ? Status::Ok() : Status(progress.GetError()); }

	/** The configuration this backend was created with. */
	const RendererConfig &Config() const { return this->config; }

	/** Every accepted call, in order, one line each. */
	const std::vector<std::string> &Record() const { return this->record; }

	/** The record as one string, for comparing two runs byte for byte. */
	std::string RecordText() const
	{
		std::string text;
		for (const std::string &line : this->record) {
			text += line;
			text += '\n';
		}
		return text;
	}

	/** How many frames were closed by EndFrame. */
	uint64_t FrameCount() const { return this->frames; }

	Status Initialize(const SurfaceExtent &extent) override
	{
		const Status admitted = this->guard.Admit(LifecycleCall::Initialize);
		if (!admitted) return admitted;
		const Status valid = this->config.Validate();
		if (!valid) return valid;
		if (!extent.IsValid()) return Failure(ErrorCategory::InvalidData, "surface extent was empty or smaller than its logical size");
		this->extent = extent;
		this->Note(LifecycleCall::Initialize, fmt::format("{}x{} drawable {}x{} api={} vsync={} msaa={} anisotropy={} quality={}", extent.logical_width, extent.logical_height, extent.drawable_width, extent.drawable_height, BackendApiName(this->config.api), VsyncModeName(this->config.vsync), this->config.msaa_samples, this->config.anisotropy, QualityPresetName(this->config.quality)));
		this->guard.Completed(LifecycleCall::Initialize);
		this->thread_guard.Claim();
		return Status::Ok();
	}

	Status Resize(const SurfaceExtent &extent) override
	{
		const Status admitted = this->guard.Admit(LifecycleCall::Resize);
		if (!admitted) return admitted;
		if (!extent.IsValid()) return Failure(ErrorCategory::InvalidData, "surface extent was empty or smaller than its logical size");
		this->extent = extent;
		this->Note(LifecycleCall::Resize, fmt::format("{}x{} drawable {}x{}", extent.logical_width, extent.logical_height, extent.drawable_width, extent.drawable_height));
		this->guard.Completed(LifecycleCall::Resize);
		this->instances.InvalidateForResize();
		this->objects.ReleaseAll();
		this->meshes.InvalidateForResize();
		this->materials.InvalidateForResize();
		const auto released = this->textures.InvalidateForResize();
		if (!released) return released;
		return Status::Ok();
	}

	Status BeginFrame() override { return this->Simple(LifecycleCall::BeginFrame); }
	Status Submit() override { return this->Simple(LifecycleCall::Submit); }
	Status CompositeGui() override { return this->Simple(LifecycleCall::CompositeGui); }

	Status EndFrame() override
	{
		const Status admitted = this->guard.Admit(LifecycleCall::EndFrame);
		if (!admitted) return admitted;
		++this->frames;
		this->Note(LifecycleCall::EndFrame, fmt::format("frame {}", this->frames));
		this->guard.Completed(LifecycleCall::EndFrame);
		return Status::Ok();
	}

	Status Suspend() override { return this->Simple(LifecycleCall::Suspend); }
	Status Resume() override { return this->Simple(LifecycleCall::Resume); }

	Status Shutdown() override
	{
		const Status admitted = this->guard.Admit(LifecycleCall::Shutdown);
		if (!admitted) return admitted;
		this->Note(LifecycleCall::Shutdown, fmt::format("meshes {} materials {} textures {} instances {}", this->meshes.LiveCount(), this->materials.LiveCount(), this->textures.LiveCount(), this->instances.LiveCount()));
		this->instances.ReleaseAll();
		this->objects.ReleaseAll();
		this->meshes.ReleaseAll();
		this->materials.ReleaseAll();
		const auto released = this->textures.ReleaseAll();
		if (!released) return released;
		this->guard.Completed(LifecycleCall::Shutdown);
		return Status::Ok();
	}

	/** Records a named mesh and returns its handle; no GPU buffer is made. */
	Result<MeshHandle> CreateMesh(std::string name)
	{
		const Status admitted = this->AdmitResourceCall(ResourceKind::Mesh, "creating");
		if (!admitted) return admitted.GetError();
		const auto handle = this->meshes.CreateNamed();
		this->record.push_back(fmt::format("Create mesh {} #{}.{}", name, handle.Index(), handle.Generation()));
		return handle;
	}
	Result<MaterialHandle> CreateMaterial(std::string name)
	{
		const auto admitted = this->AdmitResourceCall(ResourceKind::Material, "creating");
		if (!admitted) return admitted.GetError();
		const auto handle = this->materials.CreateNamed();
		this->record.push_back(fmt::format("Create material {} #{}.{}", name, handle.Index(), handle.Generation()));
		return handle;
	}
	Result<TextureHandle> CreateTexture(std::string name)
	{
		const auto admitted = this->AdmitResourceCall(ResourceKind::Texture, "creating");
		if (!admitted) return admitted.GetError();
		auto handle = this->textures.CreateNamed();
		if (!handle) return handle.GetError();
		/* Global ownership generations are not deterministic diagnostic IDs. */
		this->record.push_back(fmt::format("Create texture {} #{}", name, handle.Value().Index()));
		return handle;
	}
	Result<InstanceHandle> CreateInstance(std::string name)
	{
		const auto admitted = this->AdmitResourceCall(ResourceKind::Instance,"creating"); if (!admitted) return admitted.GetError();
		const auto handle = this->instances.CreateNamed();
		this->record.push_back(fmt::format("Create instance {} #{}.{}",name,handle.Index(),handle.Generation())); return handle;
	}

	Status DestroyMesh(MeshHandle handle)
	{
		const Status admitted = this->AdmitResourceCall(ResourceKind::Mesh, "destroying");
		if (!admitted) return admitted;
		const Status destroyed = this->meshes.DestroyNamed(handle);
		if (!destroyed) return destroyed;
		this->record.push_back(fmt::format("Destroy mesh #{}.{}", handle.Index(), handle.Generation()));
		return Status::Ok();
	}
	Status DestroyMaterial(MaterialHandle handle)
	{
		const auto admitted = this->AdmitResourceCall(ResourceKind::Material, "destroying");
		if (!admitted) return admitted;
		const auto destroyed = this->materials.DestroyNamed(handle);
		if (!destroyed) return destroyed;
		this->record.push_back(fmt::format("Destroy material #{}.{}", handle.Index(), handle.Generation()));
		return Status::Ok();
	}
	Status DestroyTexture(TextureHandle handle)
	{
		const auto admitted = this->AdmitResourceCall(ResourceKind::Texture, "destroying");
		if (!admitted) return admitted;
		const auto destroyed = this->textures.DestroyNamed(handle);
		if (!destroyed) return destroyed;
		this->record.push_back(fmt::format("Destroy texture #{}", handle.Index()));
		return Status::Ok();
	}
	Status DestroyInstance(InstanceHandle handle)
	{
		const auto admitted = this->AdmitResourceCall(ResourceKind::Instance,"destroying"); if (!admitted) return admitted;
		const auto destroyed = this->instances.DestroyNamed(handle); if (!destroyed) return destroyed;
		this->record.push_back(fmt::format("Destroy instance #{}.{}",handle.Index(),handle.Generation())); return Status::Ok();
	}

	/** How many resources of each family are live; for tests and diagnostics. */
	size_t LiveMeshes() const { return this->meshes.LiveCount(); }
	size_t LiveMaterials() const { return this->materials.LiveCount(); }
	size_t LiveTextures() const { return this->textures.LiveCount(); }
	size_t LiveInstances() const { return this->instances.LiveCount(); }

private:
	RendererConfig config;
	LifecycleGuard guard;
	RenderThreadGuard thread_guard;
	SurfaceExtent extent{};
	uint64_t frames = 0;
	std::vector<std::string> record;
	TextureResources textures;
	MeshResources meshes;
	MaterialResources materials;
	InstanceResources instances;
	ObjectResources objects;

	void Note(LifecycleCall call, const std::string &detail)
	{
		this->record.push_back(detail.empty() ? std::string(LifecycleCallName(call)) : fmt::format("{} {}", LifecycleCallName(call), detail));
	}

	/** A lifecycle call with nothing of its own to record. */
	Status Simple(LifecycleCall call)
	{
		const Status admitted = this->guard.Admit(call);
		if (!admitted) return admitted;
		this->Note(call, "");
		this->guard.Completed(call);
		return Status::Ok();
	}

	/** Resources may only be created while the backend holds a device. */
	Status AdmitResourceCall(ResourceKind kind, std::string_view verb) const
	{
		const LifecycleState state = this->guard.State();
		if (state == LifecycleState::Ready || state == LifecycleState::InFrame || state == LifecycleState::Suspended) return Status::Ok();
		return Failure(ErrorCategory::Internal, fmt::format("{} a {} is not legal while the backend is {}", verb, ResourceKindName(kind), LifecycleStateName(state)));
	}

};

}

#endif /* WORLD3D_BACKEND_NULL_BACKEND_H */
