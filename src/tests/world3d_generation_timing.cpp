/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../core/random_func.hpp"
#include "../genworld.h"
#include "../town.h"
#include "../tile_map.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/snapshot/content_hash.h"
#include "world3d_v2_info_fixture.h"
#include <chrono>
#include <filesystem>

extern std::string _config_file;
extern void MakeNewgameSettingsLive();

namespace {
uint64_t GenerationMapFingerprint()
{
	World3D::Snapshot::ContentHasher hash;
	hash.Add(Map::SizeX()); hash.Add(Map::SizeY());
	for (auto tile : Map::Iterate()) {
		hash.Add(tile.type()); hash.Add(tile.height()); hash.Add(tile.m1()); hash.Add(tile.m2());
		hash.Add(tile.m3()); hash.Add(tile.m4()); hash.Add(tile.m5()); hash.Add(tile.m6());
		hash.Add(tile.m7()); hash.Add(tile.m8());
	}
	return hash.Value();
}
}

TEST_CASE("Native generation timing separates original full game and first snapshot", "[.world3d-generation-timing]")
{
	namespace fs = std::filesystem;
	using Clock = std::chrono::steady_clock;
	using namespace World3D;
	const auto workspace = fs::canonical(fs::path(__FILE__).parent_path().parent_path().parent_path());
	const char *temporary = std::getenv("TMPDIR"), *binary = std::getenv("WORLD3D_INSPECTION_BINARY_DIR");
	const char *save = std::getenv("WORLD3D_INSPECTION_SAVE"), *output = std::getenv("WORLD3D_GENERATION_TIMING_OUTPUT");
	REQUIRE(temporary); REQUIRE(binary); REQUIRE(save); REQUIRE(output);
	const auto inside = [](const fs::path &parent, const fs::path &child) {
		const auto relative = child.lexically_relative(parent);
		return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
	};
	const auto scratch = fs::canonical(temporary);
	REQUIRE(inside(workspace / "build/v2", scratch));
	REQUIRE(inside(workspace, fs::canonical(binary)));
	REQUIRE(inside(workspace, fs::canonical(save)));
	const fs::path report_path(output);
	REQUIRE(report_path.is_absolute());
	REQUIRE(fs::canonical(report_path.parent_path()) == scratch);
	REQUIRE_FALSE(fs::exists(report_path));
	uint8_t bits = 9;
	if (const char *size = std::getenv("WORLD3D_GENERATION_MAP_LOG2")) {
		REQUIRE((std::string_view(size) == "9" || std::string_view(size) == "10" || std::string_view(size) == "11"));
		bits = std::string_view(size) == "9" ? 9 : std::string_view(size) == "10" ? 10 : 11;
	}
	const auto config = scratch / "generation-timing-empty.cfg";
	REQUIRE_FALSE(fs::exists(config));
	AutoRestoreBackup config_restore(_config_file, config.string());
	AutoRestoreBackup save_config(_save_config, false);
	AutoRestoreBackup game(_settings_game), newgame(_settings_newgame);
	AutoRestoreBackup client(_settings_client);
	AutoRestoreBackup switch_mode(_switch_mode);
	AutoRestoreBackup random(_random), interactive(_interactive_random);
	REQUIRE(Frontend::ProcessRenderGuard().EnableVoxelMode(false));
	InfoFixture fixture;
	REQUIRE(VideoDriver::GetInstance()->GetName() == "null");
	Snapshot::StopTickSnapshotSource();
	_settings_newgame.game_creation.world_presentation = WorldPresentation::Classic;
	_settings_newgame.game_creation.map_x = _settings_newgame.game_creation.map_y = bits;
	_settings_newgame.game_creation.generation_seed = 1;
	_settings_newgame.game_creation.landscape = LandscapeType::Temperate;
	_game_mode = GameMode::Menu;
	_switch_mode = SwitchMode::None;
	MakeNewgameSettingsLive();
	const auto original_start = Clock::now();
	SwitchToMode(SwitchMode::NewGame);
	const auto original_end = Clock::now();
	REQUIRE_FALSE(IsGeneratingWorldAborted());
	REQUIRE(_game_mode == GameMode::Normal);
	REQUIRE(Map::SizeX() == (1u << bits)); REQUIRE(Map::SizeY() == (1u << bits));
	Snapshot::StopTickSnapshotSource();
	const auto before = GenerationMapFingerprint();
	const std::array<uint32_t, 2> random_before{_random.state[0], _random.state[1]};
	const auto snapshot_start = Clock::now();
	const auto root = Snapshot::PublishAfterGameTick();
	const auto snapshot_end = Clock::now();
	REQUIRE(root);
	const auto after = GenerationMapFingerprint();
	CHECK(before == after);
	CHECK(random_before == std::array<uint32_t, 2>{_random.state[0], _random.state[1]});
	uint64_t house_tiles = 0, houses = 0;
	for (auto tile : Map::Iterate()) if (IsTileType(tile, TileType::House)) ++house_tiles;
	for (const auto *town : Town::Iterate()) houses += town->cache.num_houses;
	const nlohmann::json report{
		{"original_ms", std::chrono::duration<double, std::milli>(original_end - original_start).count()},
		{"snapshot_ms", std::chrono::duration<double, std::milli>(snapshot_end - snapshot_start).count()},
		{"width", Map::SizeX()}, {"height", Map::SizeY()}, {"seed", 1}, {"climate", 0},
		{"towns", Town::GetNumItems()}, {"houses", houses}, {"house_tiles", house_tiles},
		{"map_hash_before", before}, {"map_hash_after", after}, {"map_unchanged", before == after},
		{"root_hash", Snapshot::HashContent(*root)}, {"rendered", false}};
	const auto bytes = report.dump(2) + "\n";
	std::unique_ptr<FILE, decltype(&std::fclose)> file(std::fopen(report_path.c_str(), "wx"), &std::fclose);
	REQUIRE(file != nullptr);
	REQUIRE(std::fwrite(bytes.data(), 1, bytes.size(), file.get()) == bytes.size());
	REQUIRE(std::fflush(file.get()) == 0);
	std::printf("Generation timing: %s\n", report.dump().c_str());
}
