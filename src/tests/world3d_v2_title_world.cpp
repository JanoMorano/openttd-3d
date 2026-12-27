/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../core/format.hpp"
#include "../openttd.h"
#include "../timer/timer_game_tick.h"
#include "../vehicle_base.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/frontend/launch_profile.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "world3d_v2_info_fixture.h"
#include "../safeguards.h"
using namespace World3D;

// W44-011 groundwork. This asserts only the part that is actually proven: under the
// original 2D GUI the title game is admitted, so W35-006's refusal binds the voxel UI
// path alone. Whether the menu then publishes and presents a world is NOT covered here
// and stays unverified; see docs/architecture/evidence/v2/tasks/W44-011.md.
// Hidden so the standing full suites keep a clean regression signal.
TEST_CASE("W44-011 original GUI admits the title game while the voxel UI refuses it","[.world3d-title-world]") {
	// The refusal is a property of the render guard, so drive the guard directly.
	REQUIRE(Frontend::ProcessRenderGuard().EnableVoxelMode(true));
	REQUIRE(Frontend::ProcessRenderGuard().OriginalGuiEnabled());
	CHECK_FALSE(Frontend::ProcessRenderGuard().VoxelUiEnabled());
	const auto before=Frontend::ClassicIntroPresentations();
	// AdmitClassicIntro is what LoadIntroGame consults before loading the title savegame.
	CHECK(Frontend::AdmitClassicIntro());
	CHECK(Frontend::ClassicIntroPresentations()==before+1);
	CHECK_FALSE(Frontend::LaunchFailed());
	fmt::print("W44-011 original_gui_admits_title=1 voxel_ui={} presentations={}\n",
		unsigned(Frontend::ProcessRenderGuard().VoxelUiEnabled()),Frontend::ClassicIntroPresentations());std::fflush(stdout);
}

// W44-011 RED: the title game must run under the main menu, as it does in OpenTTD.
// `StateGameLoop` currently returns early for the original GUI in GameMode::Menu with
// the comment "Original menu over disposable voxel terrain, not the animated title
// game", so the world is published but never ticked and nothing moves.
TEST_CASE("W44-011 the title game ticks under the main menu","[.world3d-title-world]") {
	InfoFixture fixture;
	REQUIRE(Frontend::ProcessRenderGuard().EnableVoxelMode(true));
	REQUIRE(Frontend::ProcessRenderGuard().OriginalGuiEnabled());
	REQUIRE(Map::Size());
	size_t vehicles=0;for(const Vehicle *v:Vehicle::Iterate()){(void)v;++vehicles;}

	_game_mode=GameMode::Menu;
	const auto first_tick=TimerGameTick::counter;
	for(unsigned step=0;step<8;++step)StateGameLoop();
	const auto ticked=TimerGameTick::counter-first_tick;

	// Publication under the menu already works; StateGameLoop calls it on this path.
	CHECK(bool(Snapshot::LatestTickSnapshot()));
	fmt::print("W44-011 menu_steps=8 ticks_advanced={} vehicles={}\n",uint64_t(ticked),vehicles);std::fflush(stdout);
	// Acceptance needs a running title world, so eight menu steps must advance the game.
	CHECK(ticked>0);
}
