/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file backend.h Renderer-neutral lifecycle facade of the World3D backend (W04-002). */

#ifndef WORLD3D_BACKEND_BACKEND_H
#define WORLD3D_BACKEND_BACKEND_H

#include "result.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace World3D::Backend {

/**
 * Where a backend is in its lifecycle. The state is what decides whether a
 * call is legal; a backend never infers it from its own resources.
 *
 * @dot
 * Uninitialised -> Ready        [Initialize]
 * Ready         -> InFrame      [BeginFrame]
 * InFrame       -> InFrame      [Submit, CompositeGui]
 * InFrame       -> Ready        [EndFrame]
 * Ready         -> Ready        [Resize]
 * Ready         -> Suspended    [Suspend]
 * Suspended     -> Suspended    [Resize]
 * Suspended     -> Ready        [Resume]
 * Ready         -> ShutDown     [Shutdown]
 * Suspended     -> ShutDown     [Shutdown]
 * @enddot
 *
 * Every other transition is a defect in the caller, reported as
 * ErrorCategory::Internal. ShutDown is terminal: a backend is never revived,
 * it is destroyed and a new one created.
 */
enum class LifecycleState : uint8_t {
	Uninitialised, ///< Constructed; only Initialize is legal.
	Ready, ///< Initialised and outside a frame.
	InFrame, ///< Between BeginFrame and EndFrame.
	Suspended, ///< Presentation is stopped (minimised, zero drawable, display asleep).
	ShutDown, ///< Terminal; every call is rejected.
};

/** Stable identifier of a state, for logs and error messages. */
constexpr std::string_view LifecycleStateName(LifecycleState state)
{
	switch (state) {
		case LifecycleState::Uninitialised: return "uninitialised";
		case LifecycleState::Ready: return "ready";
		case LifecycleState::InFrame: return "in-frame";
		case LifecycleState::Suspended: return "suspended";
		case LifecycleState::ShutDown: return "shut-down";
	}
	return "uninitialised";
}

/** The nine lifecycle calls, in the order the state machine above names them. */
enum class LifecycleCall : uint8_t {
	Initialize,
	Resize,
	BeginFrame,
	Submit,
	CompositeGui,
	EndFrame,
	Suspend,
	Resume,
	Shutdown,
};

/** Stable identifier of a call, for logs and error messages. */
constexpr std::string_view LifecycleCallName(LifecycleCall call)
{
	switch (call) {
		case LifecycleCall::Initialize: return "Initialize";
		case LifecycleCall::Resize: return "Resize";
		case LifecycleCall::BeginFrame: return "BeginFrame";
		case LifecycleCall::Submit: return "Submit";
		case LifecycleCall::CompositeGui: return "CompositeGui";
		case LifecycleCall::EndFrame: return "EndFrame";
		case LifecycleCall::Suspend: return "Suspend";
		case LifecycleCall::Resume: return "Resume";
		case LifecycleCall::Shutdown: return "Shutdown";
	}
	return "Initialize";
}

/**
 * The size a backend renders at. Logical units are what the windowing system
 * reports; drawable units are physical pixels, so a 2x display doubles them.
 * A zero drawable means there is nothing to present, which is a suspend
 * condition rather than a size.
 */
struct SurfaceExtent {
	uint32_t logical_width = 0;
	uint32_t logical_height = 0;
	uint32_t drawable_width = 0;
	uint32_t drawable_height = 0;

	bool IsValid() const
	{
		return this->logical_width > 0 && this->logical_height > 0 && this->drawable_width >= this->logical_width && this->drawable_height >= this->logical_height;
	}

	bool operator==(const SurfaceExtent &other) const = default;
};

/**
 * The state machine every backend shares, so that "was this call legal here?"
 * has exactly one answer and one error wording. A backend holds one of these,
 * asks it before doing any work, and tells it when the work succeeded.
 *
 * The guard rejects an illegal call with ErrorCategory::Internal: the caller
 * broke the documented order, which is a defect rather than a device or data
 * problem. It never changes state on a rejection.
 */
class LifecycleGuard {
public:
	LifecycleState State() const { return this->state; }

	/** Whether the call is legal in the current state. */
	bool Allows(LifecycleCall call) const
	{
		switch (call) {
			case LifecycleCall::Initialize: return this->state == LifecycleState::Uninitialised;
			case LifecycleCall::Resize: return this->state == LifecycleState::Ready || this->state == LifecycleState::Suspended;
			case LifecycleCall::BeginFrame: return this->state == LifecycleState::Ready;
			case LifecycleCall::Submit:
			case LifecycleCall::CompositeGui:
			case LifecycleCall::EndFrame: return this->state == LifecycleState::InFrame;
			case LifecycleCall::Suspend: return this->state == LifecycleState::Ready;
			case LifecycleCall::Resume: return this->state == LifecycleState::Suspended;
			case LifecycleCall::Shutdown: return this->state == LifecycleState::Ready || this->state == LifecycleState::Suspended;
		}
		return false;
	}

	/**
	 * Admits one call: Ok() when it is legal, otherwise an internal error that
	 * names the call and the state that rejected it.
	 */
	Status Admit(LifecycleCall call) const
	{
		if (this->Allows(call)) return Status::Ok();
		std::string message(LifecycleCallName(call));
		message += " is not legal while the backend is ";
		message += LifecycleStateName(this->state);
		return Failure(ErrorCategory::Internal, std::move(message));
	}

	/** Records that an admitted call succeeded, moving to its next state. */
	void Completed(LifecycleCall call)
	{
		switch (call) {
			case LifecycleCall::Initialize: this->state = LifecycleState::Ready; break;
			case LifecycleCall::BeginFrame: this->state = LifecycleState::InFrame; break;
			case LifecycleCall::EndFrame: this->state = LifecycleState::Ready; break;
			case LifecycleCall::Suspend: this->state = LifecycleState::Suspended; break;
			case LifecycleCall::Resume: this->state = LifecycleState::Ready; break;
			case LifecycleCall::Shutdown: this->state = LifecycleState::ShutDown; break;
			/* Resize, Submit and CompositeGui stay where they are. */
			case LifecycleCall::Resize:
			case LifecycleCall::Submit:
			case LifecycleCall::CompositeGui: break;
		}
	}

	/**
	 * Records that an admitted call failed in a way that cost the backend its
	 * device. The backend is left shut down, because a lost device cannot be
	 * used again through this instance.
	 */
	void Lost() { this->state = LifecycleState::ShutDown; }

private:
	LifecycleState state = LifecycleState::Uninitialised;
};

/**
 * What the World3D runtime requires of a render backend, with no type of any
 * GPU API, windowing system or engine in the signature. One instance owns one
 * presentation surface and is used from one thread (W04-009).
 *
 * Every call returns a Status; a failure carries the category the caller acts
 * on. Calls made out of the documented order are rejected as Internal without
 * touching the device.
 *
 * The scene payload of Submit and the GUI payload of CompositeGui arrive with
 * the draw-list and overlay tasks; this task fixes the order, not the data.
 */
class MeshResources;
class MaterialResources;
class TextureResources;
class InstanceResources;
class ObjectResources;
class IFrameFence;

class IRenderBackend {
public:
	virtual ~IRenderBackend() = default;

	IRenderBackend(const IRenderBackend &) = delete;
	IRenderBackend &operator=(const IRenderBackend &) = delete;

	/** Where the backend is in the lifecycle above. */
	virtual LifecycleState State() const = 0;

	/** Creates the device and its presentation resources for @p extent. */
	virtual Status Initialize(const SurfaceExtent &extent) = 0;

	/** Rebuilds the size-dependent resources for a new drawable size. */
	virtual Status Resize(const SurfaceExtent &extent) = 0;

	/** Opens a frame; acquires the drawable the frame will present to. */
	virtual Status BeginFrame() = 0;

	/** Records the world pass of the open frame. */
	virtual Status Submit() = 0;

	/** Records the GUI overlay pass of the open frame, above the world. */
	virtual Status CompositeGui() = 0;

	/** Closes and presents the open frame. */
	virtual Status EndFrame() = 0;

	/** Stops presenting: minimised, zero drawable or display asleep. */
	virtual Status Suspend() = 0;

	/** Resumes presenting, recreating whatever the suspension invalidated. */
	virtual Status Resume() = 0;

	/** Releases everything, in reverse order of creation. Terminal. */
	virtual Status Shutdown() = 0;

	/** Resource extension; older/scripted adapters may not provide it. */
	virtual MeshResources *Meshes() { return nullptr; }
	virtual MaterialResources *Materials() { return nullptr; }
	virtual TextureResources *Textures() { return nullptr; }
	virtual InstanceResources *Instances() { return nullptr; }
	virtual ObjectResources *Objects() { return nullptr; }
	virtual IFrameFence *Fence() { return nullptr; }

protected:
	IRenderBackend() = default;
};

}

#endif /* WORLD3D_BACKEND_BACKEND_H */
