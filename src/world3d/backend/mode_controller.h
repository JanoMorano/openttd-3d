/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file mode_controller.h The World3D mode lifecycle, routed through the facade (W04-019). */

#ifndef WORLD3D_BACKEND_MODE_CONTROLLER_H
#define WORLD3D_BACKEND_MODE_CONTROLLER_H

#include "backend.h"
#include "config.h"
#include "messages.h"
#include "result.h"

#include "../../core/format.hpp"

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace World3D::Backend {

/**
 * Owns the one backend the game's 3D mode runs on, and decides when that mode
 * is active.
 *
 * The rule the whole task exists for: **the mode becomes active only after the
 * backend has reported ready**. A failed creation or a failed Initialize
 * leaves the mode off, so nothing downstream can observe a 3D mode with no
 * renderer behind it. A failure also produces exactly one player message
 * (W04-018), and the game stays in the classic view.
 *
 * The backend is shut down when the mode is left and, if the driver tears down
 * while the mode is still on, exactly once more — never twice, because a
 * second shutdown of an already terminal backend is a defect rather than a
 * tidy-up.
 */
class ModeController {
public:
	/** How a backend is produced; the runtime passes the W04-007 factory. */
	using BackendFactory = std::function<Result<std::unique_ptr<IRenderBackend>>(const RendererConfig &)>;

	ModeController(BackendFactory factory, RendererConfig config) : factory(std::move(factory)), config(std::move(config)) {}

	~ModeController() { this->DriverTeardown(); }

	ModeController(const ModeController &) = delete;
	ModeController &operator=(const ModeController &) = delete;

	/** Whether the 3D mode is on, which means a live backend is behind it. */
	bool IsActive() const { return this->backend != nullptr && this->active; }

	/** The live backend, or nullptr when the mode is off. */
	IRenderBackend *Backend() const { return this->backend.get(); }

	/** What the player has been told, in order. */
	const MessageLog &Messages() const { return this->messages; }

	uint32_t Activations() const { return this->activations; }
	uint32_t Deactivations() const { return this->deactivations; }
	uint32_t Shutdowns() const { return this->shutdowns; }
	uint32_t FailedActivations() const { return this->failed_activations; }

	/** Every step taken, in order, for the lifecycle log. */
	const std::vector<std::string> &Log() const { return this->entries; }

	/**
	 * Turns the mode on for @p extent: creates the backend, initialises it and
	 * only then reports the mode active. Any failure leaves the mode off, with
	 * one message for the player and the reason in the log.
	 */
	Status Activate(const SurfaceExtent &extent)
	{
		if (this->torn_down) return Failure(ErrorCategory::Internal, "the video driver has already torn the renderer down");
		if (this->IsActive()) return Status::Ok();

		Result<std::unique_ptr<IRenderBackend>> created = this->factory(this->config);
		if (!created.IsOk()) return this->Fail(created.GetError(), "creating the backend");
		if (created.Value() == nullptr) return this->Fail(Error(ErrorCategory::Internal, "the factory produced no backend"), "creating the backend");

		std::unique_ptr<IRenderBackend> candidate = std::move(created.Value());
		const Status initialised = candidate->Initialize(extent);
		if (!initialised) {
			/* The half-built backend is dropped here, which runs its own
			 * reverse-order teardown (W04-008); the mode never went on. */
			return this->Fail(initialised.GetError(), "initialising the backend");
		}

		this->backend = std::move(candidate);
		this->active = true;
		++this->activations;
		this->entries.push_back(fmt::format("activated {}x{}", extent.drawable_width, extent.drawable_height));
		return Status::Ok();
	}

	/**
	 * Turns the mode off and shuts the backend down. Leaving a mode that is
	 * already off is not an error: a player pressing the shortcut twice is not
	 * a defect.
	 */
	Status Deactivate()
	{
		if (this->backend == nullptr) {
			this->active = false;
			return Status::Ok();
		}
		const Status shut_down = this->ShutDownBackend("deactivated");
		++this->deactivations;
		return shut_down;
	}

	/**
	 * The video driver is going away. Shuts the backend down if the mode is
	 * still on, and refuses every later activation: the window this renderer
	 * presented to no longer exists.
	 */
	void DriverTeardown()
	{
		if (this->torn_down) return;
		this->torn_down = true;
		if (this->backend != nullptr) this->ShutDownBackend("driver teardown");
		this->entries.emplace_back("driver torn down");
	}

	/** Records that the renderer failed while the mode was on. */
	Status ReportFailure(const Error &error)
	{
		const Status result = this->Fail(error, "the renderer failed");
		if (this->backend != nullptr) this->ShutDownBackend("failure");
		return result;
	}

private:
	Status ShutDownBackend(std::string_view reason)
	{
		Status shut_down = Status::Ok();
		if (this->backend->State() != LifecycleState::ShutDown) {
			shut_down = this->backend->Shutdown();
			++this->shutdowns;
		}
		this->backend.reset();
		this->active = false;
		this->entries.push_back(fmt::format("{}", reason));
		return shut_down;
	}

	Status Fail(const Error &error, std::string_view what)
	{
		++this->failed_activations;
		this->active = false;
		this->messages.ReportFailure(error);
		this->messages.ReportFallbackToClassic();
		this->entries.push_back(fmt::format("{} failed: {}", what, error.DebugMessage()));
		return Status(error);
	}

	BackendFactory factory;
	RendererConfig config;
	std::unique_ptr<IRenderBackend> backend;
	MessageLog messages;
	std::vector<std::string> entries;
	bool active = false;
	bool torn_down = false;
	uint32_t activations = 0;
	uint32_t deactivations = 0;
	uint32_t shutdowns = 0;
	uint32_t failed_activations = 0;
};

}

#endif /* WORLD3D_BACKEND_MODE_CONTROLLER_H */
