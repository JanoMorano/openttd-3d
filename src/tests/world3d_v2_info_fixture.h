/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_V2_INFO_FIXTURE_H
#define WORLD3D_V2_INFO_FIXTURE_H
#include "../core/backup_type.hpp"
#include "../fileio_func.h"
#include "../strings_func.h"
#include "../settings_func.h"
#include "../base_media_graphics.h"
#include "../base_media_sounds.h"
#include "../base_media_music.h"
#include "../saveload/saveload_func.h"
#include "../video/video_driver.hpp"
#include "../openttd.h"
#include "../world3d/world3d.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "mock_environment.h"
extern EnumIndexArray<std::string, Searchpath, Searchpath::End> _searchpaths;
namespace {
std::vector<uint64_t> InfoMapBytes()
{
	std::vector<uint64_t> out;
	for (auto tile : Map::Iterate()) {
		out.push_back(uint64_t(tile.type()) | uint64_t(tile.height()) << 8 | uint64_t(tile.m1()) << 16 | uint64_t(tile.m2()) << 24 | uint64_t(tile.m3()) << 40 | uint64_t(tile.m4()) << 48 | uint64_t(tile.m5()) << 56);
		out.push_back(uint64_t(tile.m6()) | uint64_t(tile.m7()) << 8 | uint64_t(tile.m8()) << 16);
	}
	return out;
}
struct InfoFixture {
	AutoRestoreBackup<decltype(_searchpaths)> paths{_searchpaths};
	AutoRestoreBackup<decltype(_valid_searchpaths)> valid{_valid_searchpaths};
	AutoRestoreBackup<GameMode> mode{_game_mode, GameMode::Normal};
	InfoFixture() {
		const char *save = std::getenv("WORLD3D_INSPECTION_SAVE"), *binary = std::getenv("WORLD3D_INSPECTION_BINARY_DIR"); REQUIRE(save); REQUIRE(binary);
		_searchpaths = {}; _searchpaths[Searchpath::BinaryDir] = binary; AppendPathSeparator(_searchpaths[Searchpath::BinaryDir]); _valid_searchpaths = {Searchpath::BinaryDir};
		InitializeLanguagePacks(); MockEnvironment::Instance(); LoadFromConfig(false);
		BaseGraphics::FindSets(); REQUIRE(BaseGraphics::SetSetByName("OpenGFX")); BaseSounds::FindSets(); REQUIRE(BaseSounds::SetSetByName("NoSound")); BaseMusic::FindSets(); REQUIRE(BaseMusic::SetSetByName("NoMusic"));
		DriverFactoryBase::SelectDriver("null", Driver::Type::Video); DriverFactoryBase::SelectDriver("null", Driver::Type::Sound); DriverFactoryBase::SelectDriver("null", Driver::Type::Music);
		World3D::Snapshot::StopTickSnapshotSource();
		REQUIRE(SaveOrLoad(save, SaveLoadOperation::Load, DetailedFileType::GameFile, Subdirectory::None, false) == SaveLoadResult::Ok);
		World3D::Invalidate(); REQUIRE(World3D::Snapshot::PublishAfterGameTick());
	}
	~InfoFixture() { World3D::Snapshot::StopTickSnapshotSource(); World3D::Invalidate(); }
};
}
#endif
