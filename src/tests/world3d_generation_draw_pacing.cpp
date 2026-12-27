/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../core/backup_type.hpp"
#include "../video/null_v.h"
#include "../world3d/frontend/render_guard.h"
#include <chrono>
#include <thread>

namespace {
class SlowGenerationVideoDriver final : public VideoDriver_Null {
public:
	SlowGenerationVideoDriver() : VideoDriver_Null(true)
	{
		this->is_game_threaded = false;
		this->inside_game_loop = true;
	}

	std::array<unsigned, 2> PauseTwice()
	{
		/* GameLoopPause releases and reacquires the caller's game-state lock. */
		std::lock_guard<std::mutex> lock(this->game_state_mutex);
		this->GameLoopPause();
		const auto first = this->paints;
		this->GameLoopPause();
		return {first, this->paints};
	}

protected:
	void Paint() override
	{
		++this->paints;
		/* Deliberately exceed the real 60 Hz draw interval, as matte collection can. */
		std::this_thread::sleep_for(std::chrono::milliseconds(30));
	}

private:
	unsigned paints = 0;
};
}

TEST_CASE("Generation progress leaves a draw interval after expensive paint", "[.world3d-generation-draw-pacing]")
{
	/* Fresh process: the render guard is monotonic. No window or GUI raster is needed. */
	REQUIRE(World3D::Frontend::ProcessRenderGuard().EnableVoxelMode(false));
	REQUIRE_FALSE(World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled());
	AutoRestoreBackup refresh_rate(_settings_client.gui.refresh_rate);
	AutoRestoreBackup vsync(_video_vsync, false);
	_settings_client.gui.refresh_rate = 60;
	for (bool synchronised : {false, true}) {
		_video_vsync = synchronised;
		SlowGenerationVideoDriver driver;
		const auto paints = driver.PauseTwice();
		CHECK(paints[0] == 1);
		CHECK(paints[1] == 1);
	}
}
