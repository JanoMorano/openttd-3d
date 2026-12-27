/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file thread_guard.h Render-thread affinity for the World3D backend (W04-009). */

#ifndef WORLD3D_BACKEND_THREAD_GUARD_H
#define WORLD3D_BACKEND_THREAD_GUARD_H

#include "backend.h"
#include "result.h"

#include "../../core/format.hpp"

#include <atomic>
#include <sstream>
#include <string>
#include <thread>

namespace World3D::Backend {

/** A thread identity that can be compared, stored and printed. */
inline std::string DescribeThread(std::thread::id id)
{
	std::ostringstream text;
	text << id;
	return text.str();
}

/**
 * Which thread a backend belongs to. A GPU API is not thread-safe in the way
 * a caller would need here: the device, its queue and its drawable belong to
 * the thread that created them, and a call from another thread is undefined
 * behaviour rather than a slow path. This guard turns that into a rejected
 * call with a diagnosable message, before the backend API is touched.
 *
 * The owning thread is captured at Initialize, not at construction: a backend
 * is often created on one thread and driven on another, and it is the driving
 * thread that matters.
 *
 * The guard is itself safe to call from any thread: the owner is an atomic,
 * and reading it is what a wrong-thread call does.
 */
class RenderThreadGuard {
public:
	/** Claims the calling thread as the owner. */
	void Claim()
	{
		this->owner.store(std::this_thread::get_id(), std::memory_order_relaxed);
		this->claimed.store(true, std::memory_order_release);
	}

	/** Forgets the owner, so the next Claim() may come from another thread. */
	void Release()
	{
		this->claimed.store(false, std::memory_order_release);
		this->owner.store(std::thread::id{}, std::memory_order_relaxed);
		this->rejections.store(0, std::memory_order_relaxed);
	}

	/** Whether a thread has claimed this guard. */
	bool IsClaimed() const { return this->claimed.load(std::memory_order_acquire); }

	/** The claiming thread; a default id when unclaimed. */
	std::thread::id Owner() const { return this->owner.load(std::memory_order_relaxed); }

	/** Whether the calling thread owns the backend. */
	bool IsOwningThread() const
	{
		return !this->IsClaimed() || this->owner.load(std::memory_order_relaxed) == std::this_thread::get_id();
	}

	/** How many calls this guard has rejected since it was claimed. */
	uint64_t RejectionCount() const { return this->rejections.load(std::memory_order_relaxed); }

	/**
	 * Admits @p call from the calling thread. A call from another thread is an
	 * `internal` error naming the call, the thread that owns the backend and
	 * the thread that made the call, so the record identifies both sides.
	 */
	Status Admit(LifecycleCall call) const
	{
		if (this->IsOwningThread()) return Status::Ok();
		this->rejections.fetch_add(1, std::memory_order_relaxed);
		return Failure(ErrorCategory::Internal, fmt::format("{} was called on thread {}, but the backend belongs to thread {}", LifecycleCallName(call), DescribeThread(std::this_thread::get_id()), DescribeThread(this->owner.load(std::memory_order_relaxed))));
	}

	/** The same admission for a call that is not part of the lifecycle. */
	Status Admit(std::string_view what) const
	{
		if (this->IsOwningThread()) return Status::Ok();
		this->rejections.fetch_add(1, std::memory_order_relaxed);
		return Failure(ErrorCategory::Internal, fmt::format("{} was called on thread {}, but the backend belongs to thread {}", what, DescribeThread(std::this_thread::get_id()), DescribeThread(this->owner.load(std::memory_order_relaxed))));
	}

private:
	std::atomic<std::thread::id> owner{};
	std::atomic<bool> claimed{false};
	mutable std::atomic<uint64_t> rejections{0};
};

}

#endif /* WORLD3D_BACKEND_THREAD_GUARD_H */
