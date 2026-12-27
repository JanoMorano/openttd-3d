/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file ogre_backend.h Engine-backed lifecycle shell behind the World3D facade (W04-008). */

#ifndef WORLD3D_BACKEND_OGRE_BACKEND_H
#define WORLD3D_BACKEND_OGRE_BACKEND_H

#include "backend.h"
#include "config.h"
#include "result.h"
#include "thread_guard.h"
#include "mesh_resources.h"
#include "material_resources.h"
#include "texture_resources.h"
#include "instance_resources.h"
#include "object_resources.h"
#include "frame_fence.h"

#include <array>
#include <memory>
#include <string_view>

namespace World3D::Backend {

/**
 * The engine objects the backend owns, in the order they must be created.
 * Teardown runs the same list backwards, which is the whole reason the stages
 * are an enumeration rather than five unrelated calls.
 */
enum class EngineStage : uint8_t {
	Root, ///< The engine root object.
	RenderSystem, ///< The GPU API render system the root loads.
	Window, ///< The presentation window or layer on the surface.
	SceneManager, ///< The scene manager and its camera.
	Resources, ///< Resource groups, shader media and disk caches.
};

/** All stages, in creation order. Teardown iterates this backwards. */
inline constexpr std::array<EngineStage, 5> ENGINE_STAGES = {EngineStage::Root, EngineStage::RenderSystem, EngineStage::Window, EngineStage::SceneManager, EngineStage::Resources};

/** Stable identifier of a stage, for logs and error messages. */
constexpr std::string_view EngineStageName(EngineStage stage)
{
	switch (stage) {
		case EngineStage::Root: return "root";
		case EngineStage::RenderSystem: return "render-system";
		case EngineStage::Window: return "window";
		case EngineStage::SceneManager: return "scene-manager";
		case EngineStage::Resources: return "resources";
	}
	return "root";
}

/**
 * One engine's objects, behind an interface that names no engine type, so the
 * shell that owns them can live in the neutral layer while the engine itself
 * stays where it is linked.
 *
 * `Create` is called once per stage, in the order of ENGINE_STAGES, and stops
 * at the first failure. `Destroy` is called only for the stages that were
 * created, in the reverse order, and cannot fail: teardown must finish even
 * when the engine is already broken.
 *
 * The version 1.0 implementation is the OGRE-Next/Metal session behind the
 * Cocoa adapter (W04-010); tests supply a scripted one.
 */
class IEngineSession {
public:
	virtual ~IEngineSession() = default;

	IEngineSession(const IEngineSession &) = delete;
	IEngineSession &operator=(const IEngineSession &) = delete;

	/** Creates @p stage; the shell calls the stages in ENGINE_STAGES order. */
	virtual Status Create(EngineStage stage, const RendererConfig &config, const SurfaceExtent &extent) = 0;

	/** Releases @p stage; never fails and is called only for created stages. */
	virtual void Destroy(EngineStage stage) noexcept = 0;

	/** Rebuilds the size-dependent objects of an already-created session. */
	virtual Status Resize(const SurfaceExtent &extent) = 0;

	/** Renders and presents one frame. */
	virtual Status RenderFrame() = 0;

	/** Stops or resumes presentation without destroying anything. */
	virtual Status SetPresenting(bool presenting) = 0;

	/** How many engine objects are alive right now; 0 when nothing is created. */
	virtual uint32_t LiveObjectCount() const = 0;

	virtual IMeshStorage *MeshStorage() { return nullptr; }
	virtual IMaterialStorage *MaterialStorage() { return nullptr; }
	virtual ITextureStorage *TextureStorage() { return nullptr; }
	virtual IInstanceStorage *InstanceStorage() { return nullptr; }
	virtual IObjectStorage *ObjectStorage() { return nullptr; }
	virtual IFrameFence *Fence() { return nullptr; }

protected:
	IEngineSession() = default;
};

/**
 * The lifecycle shell of the version 1.0 renderer: it owns an IEngineSession,
 * drives the W04-002 state machine over it and guarantees that whatever was
 * created is released, in reverse order, on every path out — a failed
 * Initialize, an explicit Shutdown, a lost device, or the destructor.
 *
 * The shell holds no engine type of its own, so a backend that fails halfway
 * through creation leaves nothing behind and the same object can be
 * initialised again.
 */
class OgreRenderBackend final : public IRenderBackend {
public:
	OgreRenderBackend(std::unique_ptr<IEngineSession> session, RendererConfig config);
	~OgreRenderBackend() override;

	LifecycleState State() const override;

	Status Initialize(const SurfaceExtent &extent) override;
	Status Resize(const SurfaceExtent &extent) override;
	Status BeginFrame() override;
	Status Submit() override;
	Status CompositeGui() override;
	Status EndFrame() override;
	Status Suspend() override;
	Status Resume() override;
	Status Shutdown() override;
	MeshResources *Meshes() override { return &this->meshes; }
	MaterialResources *Materials() override { return &this->materials; }
	TextureResources *Textures() override { return &this->textures; }
	InstanceResources *Instances() override { return &this->instances; }
	ObjectResources *Objects() override { return &this->objects; }
	IFrameFence *Fence() override { return this->session ? this->session->Fence() : nullptr; }

	/** The configuration the backend was created with. */
	const RendererConfig &Config() const { return this->config; }

	/** How many engine objects the session reports alive. */
	uint32_t LiveObjectCount() const;

	/** How many frames this backend has presented. */
	uint64_t FrameCount() const { return this->frames; }

	/** Which thread owns this backend, and what it has rejected (W04-009). */
	const RenderThreadGuard &ThreadGuard() const { return this->thread_guard; }

private:
	/** Releases every created stage, in reverse creation order. */
	void TearDown() noexcept;

	std::unique_ptr<IEngineSession> session;
	RendererConfig config;
	RenderThreadGuard thread_guard;
	LifecycleGuard guard;
	TextureResources textures;
	MeshResources meshes;
	MaterialResources materials;
	InstanceResources instances;
	ObjectResources objects;
	SurfaceExtent extent{};
	uint64_t frames = 0;
	size_t created_stages = 0; ///< How far along ENGINE_STAGES creation got.
	bool frame_submitted = false; ///< Whether the open frame has a world pass.
};

}

#endif /* WORLD3D_BACKEND_OGRE_BACKEND_H */
