/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file video_driver.cpp Common code between video driver implementations. */

#include "../stdafx.h"
#include "../core/random_func.hpp"
#include "../network/network.h"
#include "../blitter/factory.hpp"
#include "../debug.h"
#include "../driver.h"
#include "../fontcache.h"
#include "../gfx_func.h"
#include "../gfxinit.h"
#include "../progress.h"
#include "../rev.h"
#include "../thread.h"
#include "../window_func.h"
#include "video_driver.hpp"
#include "../core/backup_type.hpp"
#ifdef WITH_WORLD3D
#include "../world3d/frontend/render_guard.h"
#include "../world3d/frontend/native_simulation.h"
#endif

#include "../safeguards.h"

bool _video_hw_accel; ///< Whether to consider hardware accelerated video drivers on startup.
bool _video_vsync; ///< Whether we should use vsync (only if active video driver supports HW acceleration).

void VideoDriver::GameLoop()
{
	this->next_game_tick += this->GetGameInterval();

	/* Avoid next_game_tick getting behind more and more if it cannot keep up. */
	auto now = std::chrono::steady_clock::now();
	if (this->next_game_tick < now - ALLOWED_DRIFT * this->GetGameInterval()) this->next_game_tick = now;

	{
		std::lock_guard<std::mutex> lock(this->game_state_mutex);
		AutoRestoreBackup game_scope(this->inside_game_loop, true);

		::GameLoop();
	}
}

void VideoDriver::GameThread()
{
	while (!_exit_game) {
		this->GameLoop();

		auto now = std::chrono::steady_clock::now();
		if (this->next_game_tick > now) {
			std::this_thread::sleep_for(this->next_game_tick - now);
		} else {
			/* Ensure we yield this thread if drawings wants to take a lock on
			 * the game state. This is mainly because most OSes have an
			 * optimization that if you unlock/lock a mutex in the same thread
			 * quickly, it will never context switch even if there is another
			 * thread waiting to take the lock on the same mutex. */
			std::lock_guard<std::mutex> lock(this->game_thread_wait_mutex);
		}
	}
}

/**
 * Pause the game-loop for a bit, releasing the game-state lock. This allows,
 * if the draw-tick requested this, the drawing to happen.
 */
void VideoDriver::GameLoopPause()
{
#ifdef WITH_WORLD3D
	if (!this->is_game_threaded && this->inside_game_loop && World3D::Frontend::ProcessRenderGuard().VoxelEnabled()) {
		const auto now = std::chrono::steady_clock::now();
		const auto stage = World3D::Frontend::NativeGenerationStage();
		if (now < this->next_draw_tick && stage == this->last_generation_stage) return;
		this->last_generation_stage = stage;
		this->game_state_mutex.unlock();
		struct Relock { std::mutex &mutex; ~Relock() { mutex.lock(); } } relock{this->game_state_mutex};
		if (World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled()) {
			if (!this->LockVideoBuffer()) return;
			this->DrainCommandQueue(); while (this->PollEvent()) {}
			this->InputLoop(); ::InputLoop(); ::UpdateWindows();
			this->UnlockVideoBuffer();
		} else {
			this->DrainCommandQueue(); while (this->PollEvent()) {}
			this->InputLoop();
		}
		this->Paint();
		/* Leave time for generation after expensive drawing, including vsync-paced drivers. */
		this->next_draw_tick = std::chrono::steady_clock::now() + std::max(this->GetDrawInterval(),
			std::chrono::steady_clock::duration(std::chrono::milliseconds(16)));
		return;
	}
#endif
	/* If we are not called from the game-thread, ignore this request. */
	if (std::this_thread::get_id() != this->game_thread.get_id()) return;

	this->game_state_mutex.unlock();

	{
		/* See GameThread() for more details on this lock. */
		std::lock_guard<std::mutex> lock(this->game_thread_wait_mutex);
	}

	this->game_state_mutex.lock();
}

/* static */ void VideoDriver::GameThreadThunk(VideoDriver *drv)
{
	drv->GameThread();
}

void VideoDriver::StartGameThread()
{
	if (this->is_game_threaded) {
		this->is_game_threaded = StartNewThread(&this->game_thread, "ottd:game", &VideoDriver::GameThreadThunk, this);
	}

	Debug(Facility::Driver, Severity::Error, "using {}thread for game-loop", this->is_game_threaded ? "" : "no ");
}

void VideoDriver::StopGameThread()
{
	if (!this->is_game_threaded) return;

	this->game_thread.join();
}

void VideoDriver::Tick()
{
	if (!this->is_game_threaded && std::chrono::steady_clock::now() >= this->next_game_tick) {
		this->GameLoop();

		/* For things like dedicated server, don't run a separate draw-tick. */
		if (!this->HasGUI()) {
			::InputLoop();
			::UpdateWindows();
			this->next_draw_tick = this->next_game_tick;
		}
#ifdef WITH_WORLD3D
		/* Drawing the voxel world can take longer than a game tick. Catch up on the missed
		 * ticks for a moment, so a slow picture slows down neither the simulation nor fast forward. */
		const auto catch_up_end = std::chrono::steady_clock::now() + std::chrono::milliseconds(30);
		while (this->HasGUI() && !_exit_game && _switch_mode == SwitchMode::None && !HasModalProgress() &&
				std::chrono::steady_clock::now() >= this->next_game_tick && std::chrono::steady_clock::now() < catch_up_end) {
			this->GameLoop();
		}
#endif
	}

	auto now = std::chrono::steady_clock::now();
	if (this->HasGUI() && now >= this->next_draw_tick) {
		this->next_draw_tick += this->GetDrawInterval();
		/* Avoid next_draw_tick getting behind more and more if it cannot keep up. */
		if (this->next_draw_tick < now - ALLOWED_DRIFT * this->GetDrawInterval()) this->next_draw_tick = now;

		/* Locking video buffer can block (especially with vsync enabled), do it before taking game state lock. */
		this->LockVideoBuffer();

		{
			/* Tell the game-thread to stop so we can have a go. */
			std::lock_guard<std::mutex> lock_wait(this->game_thread_wait_mutex);
			std::lock_guard<std::mutex> lock_state(this->game_state_mutex);

			/* Keep the interactive randomizer a bit more random by requesting
			 * new values when-ever we can. */
			InteractiveRandom();

			this->DrainCommandQueue();

			while (this->PollEvent()) {}
			this->InputLoop();

			/* Check if the fast-forward button is still pressed. */
			if (fast_forward_key_pressed && !_networking && _game_mode != GameMode::Menu) {
				ChangeGameSpeed(true);
				this->fast_forward_via_key = true;
			} else if (this->fast_forward_via_key) {
				ChangeGameSpeed(false);
				this->fast_forward_via_key = false;
			}

#ifdef WITH_WORLD3D
			if (!World3D::Frontend::ProcessRenderGuard().VoxelUiEnabled()) ::InputLoop();
#else
			::InputLoop();
#endif

			/* Prevent drawing when switching mode, as windows can be removed when they should still appear. */
			if (_game_mode == GameMode::Bootstrap || _switch_mode == SwitchMode::None || HasModalProgress()) {
				::UpdateWindows();
			}

#ifdef WITH_WORLD3D
			if (!World3D::Frontend::ProcessRenderGuard().VoxelUiEnabled()) this->PopulateSystemSprites();
#else
			this->PopulateSystemSprites();
#endif
		}

		this->CheckPaletteAnim();
		this->Paint();

		this->UnlockVideoBuffer();

		/* Wait till the first successful drawing tick before marking the driver as operational. */
		static bool first_draw_tick = true;
		if (first_draw_tick) {
			first_draw_tick = false;
			DriverFactoryBase::MarkVideoDriverOperational();
		}
	}
}

void VideoDriver::SleepTillNextTick()
{
	auto next_tick = this->next_draw_tick;
	auto now = std::chrono::steady_clock::now();

	if (!this->is_game_threaded) {
		next_tick = min(next_tick, this->next_game_tick);
	}

	if (next_tick > now) {
		std::this_thread::sleep_for(next_tick - now);
	}
}

/**
 * Get the caption to use for the game's title bar.
 * @return The caption.
 */
/* static */ std::string VideoDriver::GetCaption()
{
	return fmt::format("OpenTTD {}", _openttd_revision);
}
