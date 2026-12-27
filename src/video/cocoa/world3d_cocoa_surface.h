/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_cocoa_surface.h Cocoa surface adapter for the World3D backend facade (W04-010). */

#ifndef WORLD3D_COCOA_SURFACE_H
#define WORLD3D_COCOA_SURFACE_H

#include "../../world3d/backend/native_surface.h"
#include "../../world3d/backend/ogre_backend.h"
#include "../../world3d/backend/result.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

/**
 * The sizes a Cocoa view reports, read on the main thread and passed to the
 * neutral layer as plain numbers. Keeping the read separate from the
 * conversion is what lets the conversion be tested without AppKit.
 */
struct World3DCocoaViewMetrics {
	double logical_width = 0.0;
	double logical_height = 0.0;
	double drawable_width = 0.0;
	double drawable_height = 0.0;
	double backing_scale = 1.0;
	bool has_window = false;
	bool on_main_thread = false;
};

/**
 * Turns what a Cocoa view reported into a NativeSurface, or says why it
 * cannot. Pure: it touches no AppKit type, so the rules below are unit-tested
 * without a window.
 *
 * Rejected, each as its own category:
 * - a read that did not happen on the main thread (internal: AppKit geometry
 *   is main-thread only, so the numbers would be meaningless);
 * - a view with no window, a zero size, or a drawable that does not follow
 *   the backing scale (invalid-data).
 */
World3D::Backend::Result<World3D::Backend::NativeSurface> World3DDescribeCocoaSurface(void *borrowed_view, const World3DCocoaViewMetrics &metrics);

/** Reads @p view's metrics; must be called on the main thread. */
World3DCocoaViewMetrics World3DReadCocoaViewMetrics(void *view);

/**
 * The engine session behind the Cocoa adapter: it owns the bridge runtime for
 * one borrowed view and maps the shell's stages (W04-008) onto it.
 *
 * The bridge creates several engine objects in one call, so the stages are
 * ownership checkpoints rather than one object each:
 *
 * | Stage | What it owns |
 * | --- | --- |
 * | Root | the loaded bridge runtime owner |
 * | RenderSystem | the resolved packaged executable the bridge validates against |
 * | Window | the compositor on the borrowed view: root, render system, window and scene manager |
 * | SceneManager | the verified object counts of that compositor |
 * | Resources | presentation enabled, with the packaged media and disk caches |
 *
 * Teardown runs backwards, so presentation stops, the compositor shuts down
 * and only then is the runtime released — always before the caller releases
 * the native view, which the adapter checks.
 */
class World3DCocoaEngineSession final : public World3D::Backend::IEngineSession, public World3D::Backend::IMeshStorage, public World3D::Backend::IMaterialStorage, public World3D::Backend::ITextureStorage, public World3D::Backend::IInstanceStorage, public World3D::Backend::IObjectStorage, public World3D::Backend::IFrameFence {
public:
	World3DCocoaEngineSession(void *borrowed_view, std::string executable_path);
	~World3DCocoaEngineSession() override;

	World3D::Backend::Status Create(World3D::Backend::EngineStage stage, const World3D::Backend::RendererConfig &config, const World3D::Backend::SurfaceExtent &extent) override;
	void Destroy(World3D::Backend::EngineStage stage) noexcept override;
	World3D::Backend::Status Resize(const World3D::Backend::SurfaceExtent &extent) override;
	World3D::Backend::Status RenderFrame() override;
	World3D::Backend::Status SetPresenting(bool presenting) override;
	uint32_t LiveObjectCount() const override;
	World3D::Backend::IMeshStorage *MeshStorage() override { return this; }
	World3D::Backend::IMaterialStorage *MaterialStorage() override { return this; }
	World3D::Backend::ITextureStorage *TextureStorage() override { return this; }
	World3D::Backend::Result<uint64_t> CreateNativeTexture(const World3D::Scene::TextureDescriptor &, bool) override;
	World3D::Backend::Status UpdateNativeTexture(uint64_t, const World3D::Scene::TextureDescriptor &) override;
	World3D::Backend::Status DestroyNativeTexture(uint64_t) override;
	World3D::Backend::IInstanceStorage *InstanceStorage() override { return this; }
	World3D::Backend::Result<uint64_t> CreateNativeInstances(uint64_t, uint64_t, const World3D::Scene::InstanceBatch &) override;
	World3D::Backend::Status UpdateNativeInstances(uint64_t, const World3D::Scene::InstanceBatch &) override;
	World3D::Backend::Status DestroyNativeInstances(uint64_t) override;
	World3D::Backend::IObjectStorage *ObjectStorage() override { return this; }
	World3D::Backend::Result<uint64_t> CreateNativeObject(uint64_t, uint64_t, const World3D::Backend::ObjectDescriptor &) override;
	World3D::Backend::Status UpdateNativeObject(uint64_t, const World3D::Backend::ObjectDescriptor &) override;
	World3D::Backend::Status DestroyNativeObject(uint64_t) override;
	World3D::Backend::IFrameFence *Fence() override { return this; }
	World3D::Backend::Result<World3D::Backend::FrameProgress> Progress() override;
	World3D::Backend::Status WaitIdle() override;
	World3D::Backend::Result<uint64_t> CreateNativeMaterial(const World3D::Scene::MaterialDescriptor &) override;
	World3D::Backend::Status DestroyNativeMaterial(uint64_t) override;
	World3D::Backend::Result<uint64_t> CreateNativeMesh(const World3D::Scene::MeshDescriptor &, bool) override;
	World3D::Backend::Status UpdateNativeMesh(uint64_t, const World3D::Scene::MeshDescriptor &) override;
	World3D::Backend::Status DestroyNativeMesh(uint64_t) override;
	World3D::Backend::Result<World3D::Backend::MeshInfo> NativeMeshInfo(uint64_t) override;

	/** Every stage the session created or destroyed, in order, for evidence. */
	const std::vector<std::string> &Record() const;

	/** Whether the borrowed view is still needed by this session. */
	bool HoldsView() const;

private:
	struct Impl;
	std::unique_ptr<Impl> impl;
};

#endif /* WORLD3D_COCOA_SURFACE_H */
