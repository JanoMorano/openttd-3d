/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/backend/ogre_backend.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../video/video_driver.hpp"
#include "../base_media_graphics.h"
#include "../base_media_sounds.h"
#include "../base_media_music.h"
#include "../settings_func.h"
#include "../saveload/saveload_func.h"
#include "../strings_func.h"
#include "../fileio_func.h"
#include "../window_func.h"
#include "../viewport_type.h"
#include "../viewport_func.h"
#include "../timer/timer_game_tick.h"
#include "../core/backup_type.hpp"
#include "../company_func.h"
#include "mock_environment.h"
#include <thread>
#ifdef WORLD3D_V2_COCOA_GUARD_TEST
#include "../video/cocoa/world3d_runtime_owner.h"
#endif

using namespace World3D;
using namespace World3D::Frontend;
extern EnumIndexArray<std::string, Searchpath, Searchpath::End> _searchpaths;
extern std::string _config_file;

TEST_CASE("W35-003 absent work is not a native present witness")
{
	ClassicRenderGuard guard; REQUIRE(guard.EnableVoxelMode());
	CHECK_FALSE(guard.ValidateNativeRun()); guard.RecordNativeTick();
	CHECK_FALSE(guard.ValidateNativeRun()); guard.RecordNativePresent();
	CHECK(guard.ValidateNativeRun()); CHECK(guard.Trace().voxel_enabled);
}

TEST_CASE("W39-001 original GUI policy retains GUI work but never admits world raster")
{
	ClassicRenderGuard guard; REQUIRE(guard.EnableVoxelMode(true));
	CHECK(guard.OriginalGuiEnabled()); CHECK_FALSE(guard.VoxelUiEnabled());
	for (const auto work : {ClassicWork::GuiRaster, ClassicWork::GuiUpload, ClassicWork::SystemSprites}) {
		CHECK(guard.RecordClassicWork(work));
		CHECK(guard.Trace().classic[static_cast<size_t>(work)] == 1);
	}
	guard.RecordNativeTick(); guard.RecordNativePresent(); REQUIRE(guard.ValidateNativeRun());
	CHECK_FALSE(guard.RecordClassicWork(ClassicWork::WorldRaster));
	CHECK_FALSE(guard.ValidateNativeRun()); CHECK_FALSE(guard.EnableVoxelMode(true));
	CHECK(guard.Trace().classic[0] == 1);
}

TEST_CASE("W39-001 an active render policy cannot be relaxed or replaced")
{
	ClassicRenderGuard old; REQUIRE(old.EnableVoxelMode());
	CHECK_FALSE(old.EnableVoxelMode(true)); CHECK(old.VoxelUiEnabled());
	CHECK_FALSE(old.OriginalGuiEnabled()); CHECK_FALSE(old.RecordClassicWork(ClassicWork::GuiUpload));
	ClassicRenderGuard gui; REQUIRE(gui.EnableVoxelMode(true));
	CHECK_FALSE(gui.EnableVoxelMode(false)); CHECK(gui.OriginalGuiEnabled());
	CHECK(gui.RecordClassicWork(ClassicWork::GuiRaster));
}

TEST_CASE("W35-003 each forbidden operation poisons native admission permanently")
{
	for (const auto work : {ClassicWork::WorldRaster, ClassicWork::GuiRaster, ClassicWork::GuiUpload, ClassicWork::SystemSprites}) {
		ClassicRenderGuard guard; REQUIRE(guard.EnableVoxelMode());
		guard.RecordNativeTick(); guard.RecordNativePresent(); REQUIRE(guard.ValidateNativeRun());
		CHECK_FALSE(guard.RecordClassicWork(work)); CHECK_FALSE(guard.CheckNoClassicWork());
		CHECK(guard.Trace().classic[static_cast<size_t>(work)] == 1);
		CHECK_FALSE(guard.ValidateNativeRun()); CHECK_FALSE(guard.EnableVoxelMode());
		CHECK(guard.Trace().classic[static_cast<size_t>(work)] == 1);
	}
}

TEST_CASE("W35-003 late selection cannot erase earlier Classic work")
{
	ClassicRenderGuard guard; CHECK(guard.RecordClassicWork(ClassicWork::GuiRaster));
	CHECK_FALSE(guard.EnableVoxelMode()); CHECK(guard.VoxelEnabled());
	CHECK_FALSE(guard.RecordClassicWork(ClassicWork::WorldRaster));
	CHECK_FALSE(guard.ValidateNativeRun());
}

TEST_CASE("W35-003 game and render witnesses retain concurrent increments")
{
	ClassicRenderGuard guard; REQUIRE(guard.EnableVoxelMode());
	std::thread game([&] { for (int n = 0; n < 1000; ++n) guard.RecordNativeTick(); });
	for (int n = 0; n < 1000; ++n) guard.RecordNativePresent(); game.join();
	CHECK(guard.Trace().native_ticks == 1000); CHECK(guard.Trace().native_presents == 1000);
	CHECK(guard.ValidateNativeRun());
}

TEST_CASE("W35-003 native zero-Classic tick and forbidden entry probes", "[.world3d-native]")
{
	auto &guard = ProcessRenderGuard(); REQUIRE(guard.EnableVoxelMode()); REQUIRE(guard.VoxelEnabled());
	const char *binary = std::getenv("WORLD3D_V2_BINARY_DIR"); REQUIRE(binary);
	const char *scratch = std::getenv("TMPDIR"); REQUIRE(scratch);
	AutoRestoreBackup paths(_searchpaths); AutoRestoreBackup valid_paths(_valid_searchpaths);
	AutoRestoreBackup config(_config_file, std::string(scratch) + "/native-guard.cfg");
	_searchpaths = {}; _searchpaths[Searchpath::BinaryDir] = binary;
	AppendPathSeparator(_searchpaths[Searchpath::BinaryDir]); _valid_searchpaths = {Searchpath::BinaryDir};
	InitializeLanguagePacks(); MockEnvironment::Instance(); LoadFromConfig(false);
	BaseGraphics::FindSets(); REQUIRE(BaseGraphics::SetSetByName("OpenGFX"));
	BaseSounds::FindSets(); REQUIRE(BaseSounds::SetSetByName("NoSound"));
	BaseMusic::FindSets(); REQUIRE(BaseMusic::SetSetByName("NoMusic"));
	DriverFactoryBase::SelectDriver("null:ticks=3", Driver::Type::Video);
	DriverFactoryBase::SelectDriver("null", Driver::Type::Sound);
	DriverFactoryBase::SelectDriver("null", Driver::Type::Music);
	struct Cleanup { ~Cleanup() { UnInitWindowSystem(); Snapshot::StopTickSnapshotSource(); } } cleanup;
	REQUIRE(SaveOrLoad("tests/data/world3d/maps/reference-64.sav", SaveLoadOperation::Load,
		DetailedFileType::GameFile, Subdirectory::None, false) == SaveLoadResult::Ok);
	AutoRestoreBackup mode(_game_mode, GameMode::Normal); AutoRestoreBackup pause(_pause_mode);
	_pause_mode = {}; SetLocalCompany(COMPANY_SPECTATOR);
	auto *driver = VideoDriver::GetInstance(); REQUIRE(driver);
	AutoRestoreBackup autosave(_settings_client.gui.autosave_on_exit, false);
	const auto tick = TimerGameTick::counter;
	driver->MainLoop(); // Actual public null-driver loop; no private clock/state access.
	CHECK(TimerGameTick::counter == tick + 3); CHECK(guard.Trace().native_ticks == 3);
	CHECK(guard.CheckNoClassicWork()); CHECK_FALSE(guard.ValidateNativeRun()); // No GPU present claimed.
	DrawDirtyBlocks(); CHECK(guard.Trace().classic[1] == 1);
	DrawPixelInfo empty_dpi{}; AutoRestoreBackup dpi(_cur_dpi, &empty_dpi);
	GfxFillRect(1, 1, 0, 0, PixelColour{0}); // Safe empty bounds even if the guard regresses.
	CHECK(guard.Trace().classic[1] == 2);
	Viewport viewport{}; ViewportDoDraw(viewport, 0, 0, 8, 8); CHECK(guard.Trace().classic[0] == 1);
	Backend::OgreRenderBackend backend({}, {}); CHECK_FALSE(backend.CompositeGui());
	CHECK(guard.Trace().classic[2] == 1); CHECK_FALSE(guard.CheckNoClassicWork());
}

#ifdef WORLD3D_V2_COCOA_GUARD_TEST
TEST_CASE("native W35-003 Cocoa owner rejects Classic GUI upload", "[.world3d-native]")
{
	auto &guard = ProcessRenderGuard(); REQUIRE(guard.EnableVoxelMode());
	World3DRuntimeOwner owner; std::string error;
	CHECK_FALSE(owner.Present(World3DRuntimeOverlay{}, error));
	const auto trace = guard.Trace();
	CHECK(trace.classic[2] == 1); CHECK(trace.classic[0] == 0); CHECK(trace.classic[1] == 0);
	CHECK(error == "Classic GUI framebuffer upload is forbidden in V2");
	CHECK_FALSE(guard.CheckNoClassicWork());
}
#endif
