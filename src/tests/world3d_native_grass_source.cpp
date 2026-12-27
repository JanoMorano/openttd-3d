/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/snapshot/openttd_world_source.h"
#include "../clear_map.h"
#include "../spritecache.h"
#include "../spriteloader/sprite_file_type.hpp"
#include "../gfxinit.h"
#include "../table/sprites.h"
#include "world3d_v2_info_fixture.h"
#include <filesystem>
#include <thread>
#include "../safeguards.h"

extern std::string _config_file;
using namespace World3D;
using namespace World3D::Snapshot;

TEST_CASE("W44-008 native flat grass capture retains actual sprite origin", "[.native-grass-source]")
{
	namespace fs = std::filesystem;
	const auto workspace = fs::canonical(fs::path(__FILE__).parent_path().parent_path().parent_path());
	const char *temporary = std::getenv("TMPDIR"), *binary = std::getenv("WORLD3D_INSPECTION_BINARY_DIR"), *save = std::getenv("WORLD3D_INSPECTION_SAVE");
	REQUIRE(temporary); REQUIRE(binary); REQUIRE(save);
	const auto inside = [](const fs::path &parent, const fs::path &child) {
		const auto relative = child.lexically_relative(parent);
		return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
	};
	const auto scratch = fs::canonical(temporary);
	REQUIRE(inside(workspace / "build/v2", scratch));
	REQUIRE(inside(workspace, fs::canonical(binary))); REQUIRE(inside(workspace, fs::canonical(save)));
	const auto config = scratch / "native-grass-missing.cfg"; REQUIRE_FALSE(fs::exists(config));
	AutoRestoreBackup config_restore(_config_file, config.string());
	AutoRestoreBackup game_restore(_settings_game); AutoRestoreBackup newgame_restore(_settings_newgame);
	InfoFixture fixture;
	const auto root = LatestTickSnapshot(); REQUIRE(root); REQUIRE(root->chunks);
	REQUIRE(root->grass_source);
	REQUIRE(root->grass_source->origin_bytes);
	CHECK(root->grass_source->source_epoch == root->indexed_source_epoch);
	CHECK(root->grass_source->graphics_epoch == CurrentIndexedSourceStamp().graphics_epoch);
	SourceCaptureContext context; context.revision = root->source_revision;
	context.indexed_source_stamp = CurrentIndexedSourceStamp(); context.indexed_source_epoch = root->indexed_source_epoch;
	RenderObjectKey grass, other;
	for (const auto &[address, chunk] : *root->chunks) for (const auto &tile : *chunk.terrain) {
		context.generations[{tile.key.category, tile.key.authoritative_id}] = tile.key.generation;
		if (tile.tile_class == TileClass::Clear && tile.ground == GroundClass::Grass && tile.density == 3 && !tile.snow && !tile.slope) grass = tile.key;
		else other = tile.key;
	}
	REQUIRE(grass.IsValid()); REQUIRE(other.IsValid());
	const auto map_before = InfoMapBytes();
	OpenTTDWorldSource source(context);
	REQUIRE(source.ReadGrassSpriteSource());
	CHECK(*source.ReadGrassSpriteSource() == *root->grass_source);
	auto cached_context = context; cached_context.cached_grass_source = root->grass_source;
	const auto cached = OpenTTDWorldSource(cached_context).ReadGrassSpriteSource(); REQUIRE(cached);
	CHECK(cached->origin_bytes == root->grass_source->origin_bytes);
	const auto captured = source.CaptureFlatGrassSource(grass); REQUIRE(captured);
	const auto &value = captured.Value();
	CHECK(value.palette.key == grass); CHECK(value.palette.part_ordinal == 0); CHECK(value.palette.palette_id == PAL_NONE);
	CHECK(value.palette.draw_mode == IndexedDrawMode::Normal); CHECK(value.palette.source_epoch == root->indexed_source_epoch);
	for (size_t i = 0; i < 256; ++i) CHECK(value.palette.remap[i] == i);
	REQUIRE(GetSpriteType(SPR_FLAT_GRASS_TILE) == SpriteType::Normal);
	const auto *origin = GetOriginFile(SPR_FLAT_GRASS_TILE); REQUIRE(origin);
	const auto origin_name = origin->GetFilename();
	CHECK(value.image == SPR_FLAT_GRASS_TILE); CHECK(value.local_id == GetSpriteLocalID(SPR_FLAT_GRASS_TILE));
	CHECK(value.origin_file == origin->GetFilename()); CHECK(value.palette_remap == origin->NeedsPaletteRemap());
	CHECK(value.climate == to_underlying(_settings_game.game_creation.landscape));
	CHECK(root->grass_source->origin_file == value.origin_file);
	CHECK(root->grass_source->image == value.image);
	CHECK(root->grass_source->local_id == value.local_id);
	CHECK(root->grass_source->climate == value.climate);
	const std::array<const char *, 4> files{"ogfx1_base.grf", "ogfxc_arctic.grf", "ogfxh_tropical.grf", "ogfxt_toyland.grf"};
	const std::array<uint32_t, 4> local{3981, 38, 38, 57}; REQUIRE(value.climate < 4);
	CHECK(fs::path(value.origin_file).filename() == files[value.climate]); CHECK(value.local_id == local[value.climate]);
	CHECK_FALSE(source.CaptureFlatGrassSource(other)); CHECK_FALSE(source.CaptureFlatGrassSource({}));
	CHECK_FALSE(source.CaptureFlatGrassSource({RenderObjectCategory::House, grass.authoritative_id, grass.generation}));
	CHECK_FALSE(source.CaptureFlatGrassSource({grass.category, grass.authoritative_id, grass.generation + 1}));
	bool rejected = false;
	std::thread worker([&] { rejected = !source.CaptureFlatGrassSource(grass) && !source.ReadGrassSpriteSource(); }); worker.join(); CHECK(rejected);
	auto unavailable = context; unavailable.indexed_source_stamp.graphics_ready = false;
	CHECK_FALSE(OpenTTDWorldSource(unavailable).ReadGrassSpriteSource());
	unavailable = context;
	++unavailable.indexed_source_epoch;
	CHECK_FALSE(OpenTTDWorldSource(unavailable).ReadGrassSpriteSource());
	GfxLoadSprites(); CHECK_FALSE(source.CaptureFlatGrassSource(grass));
	CHECK_FALSE(source.ReadGrassSpriteSource());
	CHECK(value.origin_file == origin_name); // Captured string remains owned through reload.
	for (uint8_t climate = 0; climate < 4; ++climate) {
		_settings_game.game_creation.landscape = static_cast<LandscapeType>(climate);
		GfxLoadSprites();
		auto pending = context; pending.indexed_source_stamp = CurrentIndexedSourceStamp();
		REQUIRE(pending.indexed_source_stamp.graphics_ready); REQUIRE(pending.indexed_source_stamp.source_epoch == 0);
		pending.indexed_source_epoch = UINT64_MAX; // Capture phase before snapshot publication, as in C8.
		const auto global = OpenTTDWorldSource(pending).ReadGrassSpriteSource(); REQUIRE(global);
		CHECK(global->source_epoch == UINT64_MAX); CHECK(global->climate == climate);
		CHECK(global->local_id == local[climate]); CHECK(global->draw_mode == IndexedDrawMode::Normal);
		const auto selected = OpenTTDWorldSource(pending).CaptureFlatGrassSource(grass); REQUIRE(selected);
		CHECK(selected.Value().climate == climate); CHECK(selected.Value().local_id == local[climate]);
		CHECK(fs::path(selected.Value().origin_file).filename() == files[climate]);
		CHECK(selected.Value().palette.source_epoch == UINT64_MAX);
		const auto published = PublishAfterGameTick(); REQUIRE(published); REQUIRE(published->grass_source);
		CHECK(published->grass_source->source_epoch == published->indexed_source_epoch);
		CHECK(published->grass_source->graphics_epoch == CurrentIndexedSourceStamp().graphics_epoch);
		CHECK(published->grass_source->climate == climate);
		CHECK(published->grass_source->local_id == local[climate]);
		REQUIRE(published->grass_source->origin_bytes);
		CHECK(published->grass_source->origin_bytes != root->grass_source->origin_bytes);
		CHECK(root->grass_source->origin_file == origin_name);
	}
	CHECK(InfoMapBytes() == map_before);
}
