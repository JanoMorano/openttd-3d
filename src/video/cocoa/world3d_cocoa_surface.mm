/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_cocoa_surface.mm Cocoa surface adapter for the World3D backend facade (W04-010). */

#include "../../stdafx.h"

#include "world3d_cocoa_surface.h"

#include "world3d_runtime_owner.h"

#include "../../core/format.hpp"

#import <Cocoa/Cocoa.h>

#include "../../safeguards.h"

using World3D::Backend::EngineStage;
using World3D::Backend::EngineStageName;
using World3D::Backend::ErrorCategory;
using World3D::Backend::Failure;
using World3D::Backend::FrameProgress;
using World3D::Backend::NativeSurface;
using World3D::Backend::RendererConfig;
using World3D::Backend::Result;
using World3D::Backend::Status;
using World3D::Backend::SurfaceExtent;
using World3D::Backend::SurfacePlatform;

namespace {

/** Rounds a Cocoa size to whole pixels the way a drawable is allocated. */
uint32_t WholePixels(double value)
{
	if (!(value > 0.0) || value > 65535.0) return 0;
	return static_cast<uint32_t>(value + 0.5);
}

}

Result<NativeSurface> World3DDescribeCocoaSurface(void *borrowed_view, const World3DCocoaViewMetrics &metrics)
{
	/* AppKit geometry is main-thread only: numbers read anywhere else describe
	 * no moment in particular, so they are refused rather than converted. */
	if (!metrics.on_main_thread) {
		return World3D::Backend::Error(ErrorCategory::Internal, "the Cocoa view was measured off the main thread");
	}
	if (borrowed_view == nullptr) {
		return World3D::Backend::Error(ErrorCategory::InvalidData, "there is no Cocoa view to present to");
	}
	if (!metrics.has_window) {
		return World3D::Backend::Error(ErrorCategory::InvalidData, "the Cocoa view is not in a window");
	}

	NativeSurface surface;
	surface.handle = borrowed_view;
	surface.platform = SurfacePlatform::MacOSMetal;
	surface.scale = static_cast<float>(metrics.backing_scale);
	surface.extent = {WholePixels(metrics.logical_width), WholePixels(metrics.logical_height), WholePixels(metrics.drawable_width), WholePixels(metrics.drawable_height)};

	if (surface.extent.logical_width == 0 || surface.extent.logical_height == 0) {
		return World3D::Backend::Error(ErrorCategory::InvalidData, "the Cocoa view has no area to present to");
	}
	if (!surface.IsValid()) {
		return World3D::Backend::Error(ErrorCategory::InvalidData, fmt::format("the Cocoa view's {}x{} drawable does not follow its {}x{} bounds at scale {}", surface.extent.drawable_width, surface.extent.drawable_height, surface.extent.logical_width, surface.extent.logical_height, static_cast<double>(surface.scale)));
	}
	return surface;
}

World3DCocoaViewMetrics World3DReadCocoaViewMetrics(void *view)
{
	World3DCocoaViewMetrics metrics;
	metrics.on_main_thread = [NSThread isMainThread];
	if (!metrics.on_main_thread || view == nullptr) return metrics;

	NSView *native = (__bridge NSView *)view;
	const NSRect logical = [native bounds];
	/* The drawable size comes from the backing conversion, never from the
	 * logical size multiplied by a remembered scale: only AppKit knows what
	 * the current display actually gives this view. */
	const NSRect drawable = [native convertRectToBacking:logical];
	metrics.logical_width = logical.size.width;
	metrics.logical_height = logical.size.height;
	metrics.drawable_width = drawable.size.width;
	metrics.drawable_height = drawable.size.height;
	metrics.has_window = native.window != nil;
	metrics.backing_scale = native.window != nil ? [native.window backingScaleFactor] : 1.0;
	return metrics;
}

struct World3DCocoaEngineSession::Impl {
	void *borrowed_view = nullptr;
	std::string executable_path;
	std::unique_ptr<World3DRuntimeOwner> owner;
	std::vector<std::string> record;
	SurfaceExtent extent{};
	uint64_t generation = 0;
	bool compositor_live = false;
	bool presenting = false;
	uint32_t live_stages = 0;

	void Note(const char *verb, EngineStage stage)
	{
		this->record.push_back(fmt::format("{} {}", verb, EngineStageName(stage)));
	}
};

World3DCocoaEngineSession::World3DCocoaEngineSession(void *borrowed_view, std::string executable_path) : impl(std::make_unique<Impl>())
{
	this->impl->borrowed_view = borrowed_view;
	this->impl->executable_path = std::move(executable_path);
}

World3DCocoaEngineSession::~World3DCocoaEngineSession() = default;

const std::vector<std::string> &World3DCocoaEngineSession::Record() const
{
	return this->impl->record;
}

bool World3DCocoaEngineSession::HoldsView() const
{
	return this->impl->compositor_live;
}

uint32_t World3DCocoaEngineSession::LiveObjectCount() const
{
	return this->impl->live_stages;
}

Result<uint64_t> World3DCocoaEngineSession::CreateNativeTexture(const World3D::Scene::TextureDescriptor &texture,bool dynamic)
{
	if (![NSThread isMainThread] || this->impl->owner == nullptr) return World3D::Backend::Error(ErrorCategory::Internal,"Cocoa texture storage requires its live main-thread owner");
	return this->impl->owner->CreateNativeTexture(texture,dynamic);
}
Status World3DCocoaEngineSession::UpdateNativeTexture(uint64_t token,const World3D::Scene::TextureDescriptor &texture)
{
	if (![NSThread isMainThread] || this->impl->owner == nullptr) return Failure(ErrorCategory::Internal,"Cocoa texture storage requires its live main-thread owner");
	return this->impl->owner->UpdateNativeTexture(token,texture);
}
Status World3DCocoaEngineSession::DestroyNativeTexture(uint64_t token)
{
	if (![NSThread isMainThread] || this->impl->owner == nullptr) return Failure(ErrorCategory::Internal,"Cocoa texture storage requires its live main-thread owner");
	return this->impl->owner->DestroyNativeTexture(token);
}

Result<uint64_t> World3DCocoaEngineSession::CreateNativeMesh(const World3D::Scene::MeshDescriptor &mesh,bool dynamic)
{
	if (![NSThread isMainThread] || this->impl->owner == nullptr) return World3D::Backend::Error(ErrorCategory::Internal,"Cocoa mesh storage requires its live main-thread owner");
	return this->impl->owner->CreateNativeMesh(mesh,dynamic);
}
Status World3DCocoaEngineSession::UpdateNativeMesh(uint64_t token,const World3D::Scene::MeshDescriptor &mesh)
{
	if (![NSThread isMainThread] || this->impl->owner == nullptr) return Failure(ErrorCategory::Internal,"Cocoa mesh storage requires its live main-thread owner");
	return this->impl->owner->UpdateNativeMesh(token,mesh);
}
Status World3DCocoaEngineSession::DestroyNativeMesh(uint64_t token)
{
	if (![NSThread isMainThread] || this->impl->owner == nullptr) return Failure(ErrorCategory::Internal,"Cocoa mesh storage requires its live main-thread owner");
	return this->impl->owner->DestroyNativeMesh(token);
}
Result<World3D::Backend::MeshInfo> World3DCocoaEngineSession::NativeMeshInfo(uint64_t token)
{
	if (![NSThread isMainThread] || this->impl->owner == nullptr) return World3D::Backend::Error(ErrorCategory::Internal,"Cocoa mesh storage requires its live main-thread owner");
	return this->impl->owner->NativeMeshInfo(token);
}

Result<uint64_t> World3DCocoaEngineSession::CreateNativeMaterial(const World3D::Scene::MaterialDescriptor &material)
{
	if (![NSThread isMainThread] || this->impl->owner == nullptr) return World3D::Backend::Error(ErrorCategory::Internal,"Cocoa material storage requires its live main-thread owner");
	return this->impl->owner->CreateNativeMaterial(material);
}
Status World3DCocoaEngineSession::DestroyNativeMaterial(uint64_t token)
{
	if (![NSThread isMainThread] || this->impl->owner == nullptr) return Failure(ErrorCategory::Internal,"Cocoa material storage requires its live main-thread owner");
	return this->impl->owner->DestroyNativeMaterial(token);
}

Result<FrameProgress> World3DCocoaEngineSession::Progress()
{
	if (![NSThread isMainThread] || !this->impl->owner) return World3D::Backend::Error(ErrorCategory::Internal,"Cocoa frame fence requires live main-thread owner");
	return this->impl->owner->Progress();
}
Status World3DCocoaEngineSession::WaitIdle()
{
	if (![NSThread isMainThread] || !this->impl->owner) return Failure(ErrorCategory::Internal,"Cocoa frame fence requires live main-thread owner");
	return this->impl->owner->WaitIdle();
}

Result<uint64_t> World3DCocoaEngineSession::CreateNativeObject(uint64_t mesh,uint64_t material,const World3D::Backend::ObjectDescriptor &batch)
{
	if (![NSThread isMainThread] || !this->impl->owner) return World3D::Backend::Error(ErrorCategory::Internal,"Cocoa objects require live main-thread owner");
	return this->impl->owner->CreateNativeObject(mesh,material,batch);
}
Status World3DCocoaEngineSession::UpdateNativeObject(uint64_t token,const World3D::Backend::ObjectDescriptor &batch)
{
	if (![NSThread isMainThread] || !this->impl->owner) return Failure(ErrorCategory::Internal,"Cocoa objects require live main-thread owner");
	return this->impl->owner->UpdateNativeObject(token,batch);
}
Status World3DCocoaEngineSession::DestroyNativeObject(uint64_t token)
{
	if (![NSThread isMainThread] || !this->impl->owner) return Failure(ErrorCategory::Internal,"Cocoa objects require live main-thread owner");
	return this->impl->owner->DestroyNativeObject(token);
}

Result<uint64_t> World3DCocoaEngineSession::CreateNativeInstances(uint64_t mesh,uint64_t material,const World3D::Scene::InstanceBatch &batch)
{
	if (![NSThread isMainThread] || !this->impl->owner) return World3D::Backend::Error(ErrorCategory::Internal,"Cocoa instances require live main-thread owner");
	return this->impl->owner->CreateNativeInstances(mesh,material,batch);
}
Status World3DCocoaEngineSession::UpdateNativeInstances(uint64_t token,const World3D::Scene::InstanceBatch &batch)
{
	if (![NSThread isMainThread] || !this->impl->owner) return Failure(ErrorCategory::Internal,"Cocoa instances require live main-thread owner");
	return this->impl->owner->UpdateNativeInstances(token,batch);
}
Status World3DCocoaEngineSession::DestroyNativeInstances(uint64_t token)
{
	if (![NSThread isMainThread] || !this->impl->owner) return Failure(ErrorCategory::Internal,"Cocoa instances require live main-thread owner");
	return this->impl->owner->DestroyNativeInstances(token);
}

Status World3DCocoaEngineSession::Create(EngineStage stage, const RendererConfig &, const SurfaceExtent &extent)
{
	if (![NSThread isMainThread]) return Failure(ErrorCategory::Internal, "the Cocoa engine session must be created on the main thread");
	std::string error;
	switch (stage) {
		case EngineStage::Root:
			/* Loading the bridge runtime: the only object that exists before a
			 * device does. */
			this->impl->owner = std::make_unique<World3DRuntimeOwner>();
			break;

		case EngineStage::RenderSystem:
			/* The packaged executable the bridge validates its closure against. */
			if (this->impl->executable_path.empty()) return Failure(ErrorCategory::MissingResource, "the packaged executable path is unknown");
			break;

		case EngineStage::Window: {
			if (this->impl->borrowed_view == nullptr) return Failure(ErrorCategory::InvalidData, "there is no Cocoa view to present to");
			++this->impl->generation;
			const World3DRuntimeExtent logical{extent.logical_width, extent.logical_height};
			const World3DRuntimeExtent drawable{extent.drawable_width, extent.drawable_height};
			if (!this->impl->owner->Initialise(this->impl->executable_path.c_str(), reinterpret_cast<uintptr_t>(this->impl->borrowed_view), logical, drawable, this->impl->generation, error)) {
				return Failure(ErrorCategory::Unavailable, error.empty() ? "the Metal compositor could not be created" : error);
			}
			this->impl->compositor_live = true;
			this->impl->extent = extent;
			break;
		}

		case EngineStage::SceneManager: {
			World3DRuntimeCounts counts{};
			if (!this->impl->owner->GetCounts(counts, error)) {
				return Failure(ErrorCategory::Unavailable, error.empty() ? "the compositor did not report its objects" : error);
			}
			if (counts.engine != 1 || counts.render_system != 1 || counts.workspace == 0 || counts.native_windows != 1) {
				return Failure(ErrorCategory::Internal, fmt::format("the compositor reported engine={} render_system={} workspace={} native_windows={}", counts.engine, counts.render_system, counts.workspace, counts.native_windows));
			}
			break;
		}

		case EngineStage::Resources:
			if (!this->impl->owner->SetActive(true, error)) {
				return Failure(ErrorCategory::Unavailable, error.empty() ? "presentation could not be enabled" : error);
			}
			this->impl->presenting = true;
			break;
	}
	this->impl->Note("create", stage);
	++this->impl->live_stages;
	return Status::Ok();
}

void World3DCocoaEngineSession::Destroy(EngineStage stage) noexcept
{
	std::string error;
	switch (stage) {
		case EngineStage::Resources:
			if (this->impl->owner != nullptr && this->impl->presenting) this->impl->owner->SetActive(false, error);
			this->impl->presenting = false;
			break;

		case EngineStage::SceneManager:
			/* Verification owns nothing of its own. */
			break;

		case EngineStage::Window:
			if (this->impl->owner != nullptr && this->impl->compositor_live) this->impl->owner->Shutdown(this->impl->generation, error);
			/* The borrowed view is free from here on: the compositor no longer
			 * holds it, which is what lets the caller release the view. */
			this->impl->compositor_live = false;
			break;

		case EngineStage::RenderSystem:
			break;

		case EngineStage::Root:
			this->impl->owner.reset();
			break;
	}
	this->impl->Note("destroy", stage);
	if (this->impl->live_stages > 0) --this->impl->live_stages;
}

Status World3DCocoaEngineSession::Resize(const SurfaceExtent &extent)
{
	if (![NSThread isMainThread]) return Failure(ErrorCategory::Internal, "the Cocoa engine session must be resized on the main thread");
	/* The compositor is bound to one drawable size, so a new size is a new
	 * generation of the same borrowed view: shut the old one down first and
	 * build the new one, which keeps the teardown order intact. */
	std::string error;
	if (this->impl->compositor_live && !this->impl->owner->Shutdown(this->impl->generation, error)) {
		return Failure(ErrorCategory::Unavailable, error.empty() ? "the compositor could not be shut down for a resize" : error);
	}
	this->impl->compositor_live = false;
	this->impl->presenting = false;
	++this->impl->generation;
	const World3DRuntimeExtent logical{extent.logical_width, extent.logical_height};
	const World3DRuntimeExtent drawable{extent.drawable_width, extent.drawable_height};
	if (!this->impl->owner->Initialise(this->impl->executable_path.c_str(), reinterpret_cast<uintptr_t>(this->impl->borrowed_view), logical, drawable, this->impl->generation, error)) {
		return Failure(ErrorCategory::DeviceLost, error.empty() ? "the compositor could not be recreated at the new size" : error);
	}
	this->impl->compositor_live = true;
	if (!this->impl->owner->SetActive(true, error)) {
		return Failure(ErrorCategory::Unavailable, error.empty() ? "presentation could not be re-enabled" : error);
	}
	this->impl->presenting = true;
	this->impl->extent = extent;
	this->impl->record.emplace_back("resize");
	return Status::Ok();
}

Status World3DCocoaEngineSession::RenderFrame()
{
	if (![NSThread isMainThread]) return Failure(ErrorCategory::Internal, "the Cocoa engine session must present on the main thread");
	if (!this->impl->compositor_live) return Failure(ErrorCategory::Internal, "there is no compositor to present with");

	/* One opaque overlay row per pixel is what the W02 runtime expects; the
	 * GUI overlay itself arrives with W05, so this presents the world pass
	 * under a fully transparent overlay. */
	const size_t pixels = static_cast<size_t>(this->impl->extent.drawable_width) * this->impl->extent.drawable_height;
	std::vector<uint8_t> transparent(pixels * 4u, 0);
	World3DRuntimeOverlay overlay{};
	overlay.premultiplied_rgba8 = transparent.data();
	overlay.pitch_pixels = this->impl->extent.drawable_width;
	overlay.height_pixels = this->impl->extent.drawable_height;
	overlay.dirty = {0, 0, this->impl->extent.drawable_width, this->impl->extent.drawable_height};
	overlay.generation = this->impl->generation;

	std::string error;
	if (!this->impl->owner->Present(overlay, error)) {
		return Failure(ErrorCategory::DeviceLost, error.empty() ? "the frame could not be presented" : error);
	}
	this->impl->record.emplace_back("frame");
	return Status::Ok();
}

Status World3DCocoaEngineSession::SetPresenting(bool presenting)
{
	if (![NSThread isMainThread]) return Failure(ErrorCategory::Internal, "the Cocoa engine session must change presentation on the main thread");
	std::string error;
	if (this->impl->owner == nullptr) return Failure(ErrorCategory::Internal, "there is no runtime to suspend or resume");
	if (!this->impl->owner->SetActive(presenting, error)) {
		return Failure(presenting ? ErrorCategory::DeviceLost : ErrorCategory::Unavailable, error.empty() ? "presentation could not be changed" : error);
	}
	this->impl->presenting = presenting;
	this->impl->record.push_back(presenting ? "resume" : "suspend");
	return Status::Ok();
}
