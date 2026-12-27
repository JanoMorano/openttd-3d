/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../core/random_func.hpp"
#include "../genworld.h"
#include "../gui.h"
#include "../gfx_func.h"
#include "../progress.h"
#include "../town.h"
#include "../window_gui.h"
#include "../window_func.h"
#include "../widgets/genworld_widget.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/frontend/generation_readiness.h"
#include "../timer/timer_game_tick.h"
#include "../ai/ai.hpp"
#include "../game/game.hpp"
#include "world3d_v2_info_fixture.h"
#include <filesystem>

extern std::string _config_file;

TEST_CASE("W44-010 original generation keeps loading until its world is presented", "[.world3d-generation-ready]")
{
	namespace fs = std::filesystem;
	using namespace World3D;
	const auto workspace = fs::canonical(fs::path(__FILE__).parent_path().parent_path().parent_path());
	const char *temporary = std::getenv("TMPDIR"), *binary = std::getenv("WORLD3D_INSPECTION_BINARY_DIR"), *save = std::getenv("WORLD3D_INSPECTION_SAVE");
	REQUIRE(temporary); REQUIRE(binary); REQUIRE(save);
	const auto inside = [](const fs::path &parent, const fs::path &child) {
		const auto relative = child.lexically_relative(parent);
		return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
	};
	const auto scratch = fs::canonical(temporary);
	REQUIRE(inside(workspace / "build/v2", scratch));
	REQUIRE(inside(workspace, fs::canonical(binary)));
	REQUIRE(inside(workspace, fs::canonical(save)));
	const auto config = scratch / "generation-ready-missing.cfg";
	REQUIRE_FALSE(fs::exists(config));
	AutoRestoreBackup config_restore(_config_file, config.string());
	AutoRestoreBackup save_config(_save_config, false);
	AutoRestoreBackup game(_settings_game), newgame(_settings_newgame);
	AutoRestoreBackup client(_settings_client);
	AutoRestoreBackup switch_mode(_switch_mode);
	AutoRestoreBackup random(_random), interactive(_interactive_random);
	/* Fresh process: original GUI mode is monotonic, and no renderer is started. */
	REQUIRE(Frontend::ProcessRenderGuard().EnableVoxelMode(true));
	InfoFixture fixture;
	REQUIRE(VideoDriver::GetInstance()->GetName() == "null");
	REQUIRE(Frontend::ProcessRenderGuard().OriginalGuiEnabled());
	REQUIRE_FALSE(HasModalProgress());
	Snapshot::StopTickSnapshotSource();
	const auto previous_epoch = Snapshot::CurrentIndexedSourceStamp().world_epoch;
	const auto presents = Frontend::ProcessRenderGuard().Trace().native_presents;

	/* Real window callbacks only; null-driver mock fonts cannot paint glyphs. */
	std::vector<uint32_t> pixels(800 * 600);
	DrawPixelInfo surface{pixels.data(), 0, 0, 800, 600, 800, ZoomLevel::Normal};
	AutoRestoreBackup screen(_screen, surface);
	AutoRestoreBackup dpi(_cur_dpi, &surface);
	UpdateGUIZoom();
	InitWindowSystem();
	struct Cleanup {
		~Cleanup() { GeneratedWorldReadiness().Cancel(GeneratedWorldReadiness().PendingWorld(Snapshot::CurrentIndexedSourceStamp().world_epoch)); SetModalProgress(false); UnInitWindowSystem(); AI::Uninitialize(false); Game::Uninitialize(false); }
	} cleanup;
	_game_mode = GameMode::Menu;
	_switch_mode = SwitchMode::None;
	_settings_newgame.game_creation.world_presentation = WorldPresentation::Classic;
	_settings_newgame.game_creation.map_x = _settings_newgame.game_creation.map_y = 6;
	_settings_newgame.game_creation.landscape = LandscapeType::Temperate;
	_settings_newgame.difficulty.number_towns = 0;
	_settings_newgame.difficulty.industry_density = IndustryDensity::VeryLow;
	ShowGenerateLandscape();
	_settings_newgame.game_creation.generation_seed = 1; // Opening the actual form chooses a random seed.
	auto *form = FindWindowById(WindowClass::GenerateLandscape, 0);
	REQUIRE(form != nullptr);
	REQUIRE_FALSE(form->IsWidgetDisabled(WID_GL_GENERATE_BUTTON));
	const auto *button = form->GetWidget<NWidgetBase>(WID_GL_GENERATE_BUTTON);
	REQUIRE(button != nullptr); REQUIRE(button->current_x > 0); REQUIRE(button->current_y > 0);
	form->OnClick({}, WID_GL_GENERATE_BUTTON, 1);
	REQUIRE(_switch_mode == SwitchMode::NewGame);
	SwitchToMode(_switch_mode);
	_switch_mode = SwitchMode::None; // The original GameLoop clears this after SwitchToMode returns.

	REQUIRE_FALSE(IsGeneratingWorldAborted());
	REQUIRE_FALSE(_generating_world);
	REQUIRE(_game_mode == GameMode::Normal);
	REQUIRE(Map::SizeX() == 64); REQUIRE(Map::SizeY() == 64);
	REQUIRE(_settings_game.game_creation.generation_seed == 1);
	REQUIRE(Town::GetNumItems() > 0);
	REQUIRE(Snapshot::CurrentIndexedSourceStamp().world_epoch > previous_epoch);
	REQUIRE(Frontend::ProcessRenderGuard().Trace().native_presents == presents);
	/* No Prepare/Commit/Present occurred. Native generation alone must not release play.
	 * Null HasGUI=false does not exercise MakeNewGameDone's desktop company branch. */
	CHECK(HasModalProgress());
	CHECK(FindWindowById(WindowClass::ModalProgress, 0) != nullptr);
	REQUIRE(IsPreparingGeneratedWorld());
	const auto tick = TimerGameTick::counter;
	const auto rng = std::array<uint32_t, 2>{_random.state[0], _random.state[1]};
	StateGameLoop();
	const auto root = Snapshot::LatestTickSnapshot();
	REQUIRE(root);
	CHECK(TimerGameTick::counter == tick);
	CHECK((std::array<uint32_t, 2>{_random.state[0], _random.state[1]} == rng));
	CHECK(HasModalProgress());
	const auto ticket = GeneratedWorldReadiness().PendingWorld(root->world_epoch);
	REQUIRE(ticket != 0);
	const auto frame = GeneratedWorldReadiness().Arm(ticket, root, 1, {});
	REQUIRE(frame != 0);
	/* Native script scanners must be initialized once per process. Run the three
	 * scenarios in separate processes instead of re-entering InfoFixture sections. */
	const char *requested = std::getenv("WORLD3D_READY_SCENARIO");
	const std::string_view scenario = requested ? requested : "success";
	REQUIRE((scenario == "success" || scenario == "cancel" || scenario == "resize"));
	if (scenario == "success") {
		REQUIRE(GeneratedWorldReadiness().Presented(ticket, frame));
		StateGameLoop();
		CHECK_FALSE(HasModalProgress());
		CHECK_FALSE(IsPreparingGeneratedWorld());
		CHECK(FindWindowById(WindowClass::ModalProgress, 0) == nullptr);
		CHECK(TimerGameTick::counter == tick);
		CHECK_FALSE(GeneratedWorldReadiness().Presented(ticket, frame));
	}
	if (scenario == "cancel") {
		REQUIRE(GeneratedWorldReadiness().Presented(ticket, frame));
		AbortGeneratingWorld();
		StateGameLoop();
		CHECK_FALSE(HasModalProgress());
		CHECK_FALSE(IsPreparingGeneratedWorld());
		CHECK(_switch_mode == SwitchMode::Menu);
		CHECK(TimerGameTick::counter == tick);
	}
	if (scenario == "resize") {
		REQUIRE(GeneratedWorldReadiness().Presented(ticket, frame));
		REQUIRE(GeneratedWorldReadiness().InvalidatePresentation(ticket));
		StateGameLoop();
		CHECK(HasModalProgress());
		CHECK(IsPreparingGeneratedWorld());
		CHECK_FALSE(GeneratedWorldReadiness().Presented(ticket, frame));
	}
}
