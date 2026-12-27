/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file metrics.h Live resource counts, rebuild and recovery counters (W04-022). */

#ifndef WORLD3D_BACKEND_METRICS_H
#define WORLD3D_BACKEND_METRICS_H

#include "handles.h"
#include "result.h"

#include "../../core/format.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace World3D::Backend {

/**
 * What the renderer currently holds and what has happened to it: one live
 * count per resource family, the rebuild and recovery counters, and the last
 * error.
 *
 * The counters are always on. Each one is a plain integer incremented next to
 * work that already allocates a GPU resource or rebuilds a target, so the cost
 * is an add against operations that cost thousands of times more; there is no
 * Release-only path to go wrong, and no counter that exists only in Debug and
 * therefore only works in Debug.
 *
 * A leak is visible as a live count that does not return to zero after
 * shutdown, which is exactly what the 100-cycle test asserts.
 */
class RendererMetrics {
public:
	/** Records that a resource of @p kind was created. */
	void Created(ResourceKind kind)
	{
		++this->live[static_cast<size_t>(kind)];
		++this->created[static_cast<size_t>(kind)];
	}

	/** Records that a resource of @p kind was destroyed. */
	void Destroyed(ResourceKind kind)
	{
		if (this->live[static_cast<size_t>(kind)] > 0) --this->live[static_cast<size_t>(kind)];
		++this->destroyed[static_cast<size_t>(kind)];
	}

	/** How many resources of @p kind are live right now. */
	uint64_t Live(ResourceKind kind) const { return this->live[static_cast<size_t>(kind)]; }

	/** How many of @p kind have ever been created, and destroyed. */
	uint64_t TotalCreated(ResourceKind kind) const { return this->created[static_cast<size_t>(kind)]; }
	uint64_t TotalDestroyed(ResourceKind kind) const { return this->destroyed[static_cast<size_t>(kind)]; }

	/** Whether every family has returned to zero. */
	bool IsDrained() const
	{
		for (uint64_t count : this->live) {
			if (count != 0) return false;
		}
		return true;
	}

	/** Size-dependent targets rebuilt, e.g. after a resize or a display change. */
	void TargetsRebuilt() { ++this->rebuilds; }
	uint64_t Rebuilds() const { return this->rebuilds; }

	/** Device recreations attempted and the ones that succeeded. */
	void RecoveryAttempted() { ++this->recovery_attempts; }
	void RecoverySucceeded() { ++this->recoveries; }
	uint64_t RecoveryAttempts() const { return this->recovery_attempts; }
	uint64_t Recoveries() const { return this->recoveries; }

	/** Frames presented. */
	void FramePresented() { ++this->frames; }
	uint64_t Frames() const { return this->frames; }

	/** Records the last error; it is kept until another replaces it. */
	void Failed(const Error &error)
	{
		this->last_error = error;
		++this->failures;
	}

	/** The last error, if the renderer has failed at all. */
	const std::optional<Error> &LastError() const { return this->last_error; }
	uint64_t Failures() const { return this->failures; }

	/** One line for a support dump. */
	std::string Describe() const
	{
		return fmt::format("meshes {} materials {} textures {} instances {}, frames {}, rebuilds {}, recoveries {}/{}, failures {}, last error: {}",
			this->Live(ResourceKind::Mesh), this->Live(ResourceKind::Material), this->Live(ResourceKind::Texture), this->Live(ResourceKind::Instance),
			this->frames, this->rebuilds, this->recoveries, this->recovery_attempts, this->failures,
			this->last_error.has_value() ? this->last_error->DebugMessage() : "none");
	}

	/**
	 * Clears the counters, e.g. between two runs of a test. The last error is
	 * deliberately kept: it is what a player's support dump is about, and a
	 * shutdown is usually what happened because of it.
	 */
	void ResetCounters()
	{
		this->live.fill(0);
		this->created.fill(0);
		this->destroyed.fill(0);
		this->frames = 0;
		this->rebuilds = 0;
		this->recovery_attempts = 0;
		this->recoveries = 0;
	}

private:
	static constexpr size_t KINDS = 4;

	std::array<uint64_t, KINDS> live{};
	std::array<uint64_t, KINDS> created{};
	std::array<uint64_t, KINDS> destroyed{};
	uint64_t frames = 0;
	uint64_t rebuilds = 0;
	uint64_t recovery_attempts = 0;
	uint64_t recoveries = 0;
	uint64_t failures = 0;
	std::optional<Error> last_error;
};

}

#endif /* WORLD3D_BACKEND_METRICS_H */
