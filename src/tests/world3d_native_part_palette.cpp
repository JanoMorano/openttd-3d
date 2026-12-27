/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/snapshot/openttd_world_source.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../world3d/backend/result.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../gfxinit.h"
#include "../sprite.h"
#include "../spritecache.h"
#include "../table/sprites.h"
#include "world3d_v2_info_fixture.h"
#include <filesystem>
#include <thread>
#include "../safeguards.h"

extern std::string _config_file;
using namespace World3D;
using namespace World3D::Snapshot;

TEST_CASE("W44-008 native part palette capture owns real recolour tables", "[.native-part-palette]")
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
	const auto config = scratch / "native-part-palette-missing.cfg";
	REQUIRE_FALSE(fs::exists(config));
	AutoRestoreBackup config_restore(_config_file, config.string());
	AutoRestoreBackup game_restore(_settings_game);
	AutoRestoreBackup newgame_restore(_settings_newgame);
	InfoFixture fixture; // SaveOrLoad -> AfterLoadGame -> real GfxLoadSprites; no world draw.
	REQUIRE(VideoDriver::GetInstance()->GetName() == "null");
	const auto root = LatestTickSnapshot(); REQUIRE(root); REQUIRE(root->chunks); REQUIRE_FALSE(root->chunks->empty());
	const auto &terrain = root->chunks->begin()->second.terrain;
	REQUIRE(terrain); REQUIRE_FALSE(terrain->empty());
	const auto key = terrain->front().key; REQUIRE(key.IsValid());
	const auto stamp = CurrentIndexedSourceStamp();
	REQUIRE(stamp.graphics_ready); REQUIRE(stamp.world_epoch); REQUIRE(stamp.graphics_epoch); REQUIRE(stamp.source_epoch);
	REQUIRE(root->indexed_source_epoch == stamp.source_epoch);
	SourceCaptureContext context;
	context.revision = root->source_revision;
	context.generations[{key.category, key.authoritative_id}] = key.generation;
	context.indexed_source_stamp = stamp;
	context.indexed_source_epoch = stamp.source_epoch;
	OpenTTDWorldSource source(context);
	const auto oracle = [](PaletteID palette) {
		REQUIRE(GetSpriteType(palette) == SpriteType::Recolour);
		REQUIRE(GetOriginFile(palette) != nullptr); // Reject mock cache and wrong-type dark-blue substitution.
		std::array<uint8_t, 256> bytes{};
		const auto *native = GetNonSprite(palette, SpriteType::Recolour) + 1;
		std::copy_n(native, bytes.size(), bytes.begin());
		return bytes;
	};
	REQUIRE(Company::GetNumItems());
	const auto *company = *Company::Iterate().begin();
	const std::array<PaletteID, 6> palettes{GetCompanyPalette(company->index), PALETTE_TO_BARE_LAND, PALETTE_TO_STRUCT_BLUE,
		SPR_2CCMAP_BASE + company->GetCompanyRecolourOffset(LiveryScheme::Default, true), GetColourPalette(Colours::Red), GetColourPalette(Colours::Blue)};
	std::vector<PartPaletteContext> owned;
	std::vector<std::array<uint8_t, 256>> expected;
	for (const auto palette : palettes) {
		CAPTURE(palette);
		expected.push_back(oracle(palette));
		const auto captured = source.CapturePartPalette(key, 17, SPR_FLAT_GRASS_TILE, palette, 0);
		REQUIRE(captured);
		const auto &value = captured.Value();
		CHECK(value.key == key); CHECK(value.part_ordinal == 17); CHECK(value.palette_id == palette);
		CHECK(value.draw_mode == IndexedDrawMode::ColourRemap); CHECK(value.source_epoch == stamp.source_epoch); CHECK(value.remap_revision == 0);
		for (size_t i = 0; i < 256; ++i) CHECK(value.remap[i] == expected.back()[i]);
		owned.push_back(value);
	}
	CHECK(owned[4].remap != owned[5].remap);
	const auto normal = source.CapturePartPalette(key, 29, SPR_FLAT_GRASS_TILE, PAL_NONE, 91);
	REQUIRE(normal);
	CHECK(normal.Value().key == key); CHECK(normal.Value().part_ordinal == 29); CHECK(normal.Value().palette_id == PAL_NONE);
	CHECK(normal.Value().draw_mode == IndexedDrawMode::Normal); CHECK(normal.Value().source_epoch == stamp.source_epoch); CHECK(normal.Value().remap_revision == 91);
	for (size_t i = 0; i < 256; ++i) CHECK(normal.Value().remap[i] == i);
	auto independent = owned.front(); independent.remap[198] ^= 255;
	CHECK(independent.remap != owned.front().remap); CHECK(oracle(palettes.front()) == expected.front());
	for (unsigned invalid = 0; invalid < 7; ++invalid) {
		auto changed = context;
		if (invalid == 0) changed.indexed_source_epoch = 0;
		if (invalid == 1) ++changed.indexed_source_epoch;
		if (invalid == 2) changed.indexed_source_stamp.world_epoch = 0;
		if (invalid == 3) changed.indexed_source_stamp.graphics_epoch = 0;
		if (invalid == 4) changed.indexed_source_stamp.graphics_ready = false;
		if (invalid == 5) ++changed.indexed_source_stamp.world_epoch;
		if (invalid == 6) ++changed.indexed_source_stamp.graphics_epoch;
		const auto rejected = OpenTTDWorldSource(changed).CapturePartPalette(key, 0, SPR_FLAT_GRASS_TILE, palettes.front(), 0);
		CAPTURE(invalid); REQUIRE_FALSE(rejected); CHECK(rejected.GetError().Category() == Backend::ErrorCategory::InvalidData);
	}
	for (const auto invalid_key : {RenderObjectKey{}, RenderObjectKey{key.category, key.authoritative_id, key.generation + 1},
		RenderObjectKey{RenderObjectCategory::House, key.authoritative_id, key.generation}}) {
		const auto rejected = source.CapturePartPalette(invalid_key, 0, SPR_FLAT_GRASS_TILE, palettes.front(), 0);
		REQUIRE_FALSE(rejected); CHECK(rejected.GetError().Category() == Backend::ErrorCategory::InvalidData);
	}
	bool thread_rejected = false;
	std::thread worker([&] {
		const auto rejected = source.CapturePartPalette(key, 0, SPR_FLAT_GRASS_TILE, palettes.front(), 0);
		thread_rejected = !rejected && rejected.GetError().Category() == Backend::ErrorCategory::Internal;
	});
	worker.join(); CHECK(thread_rejected);
	for (const auto [image, palette] : std::array<std::pair<uint32_t, uint32_t>, 4>{{
		{SPR_FLAT_GRASS_TILE | (1u << PALETTE_MODIFIER_TRANSPARENT), PALETTE_TO_TRANSPARENT},
		{SPR_FLAT_GRASS_TILE, PALETTE_CRASH}, {SPR_FLAT_GRASS_TILE, PALETTE_ALL_BLACK},
		{SPR_FLAT_GRASS_TILE, 1u << PALETTE_TEXT_RECOLOUR}}}) {
		const auto rejected = source.CapturePartPalette(key, 0, image, palette, 0);
		REQUIRE_FALSE(rejected); CHECK(rejected.GetError().Category() == Backend::ErrorCategory::Unsupported);
	}
	REQUIRE(GetSpriteType(SPR_FLAT_GRASS_TILE) == SpriteType::Normal);
	CHECK_FALSE(source.CapturePartPalette(key, 0, SPR_FLAT_GRASS_TILE, SPR_FLAT_GRASS_TILE, 0));
	const auto map_before = InfoMapBytes();
	GfxLoadSprites();
	const auto reloaded = CurrentIndexedSourceStamp();
	REQUIRE(reloaded.graphics_ready); CHECK(reloaded.graphics_epoch != stamp.graphics_epoch); REQUIRE(reloaded.source_epoch == 0);
	const auto stale = source.CapturePartPalette(key, 0, SPR_FLAT_GRASS_TILE, palettes.front(), 0);
	REQUIRE_FALSE(stale); CHECK(stale.GetError().Category() == Backend::ErrorCategory::InvalidData);
	// Explicit not-yet-active candidate exercises owner capture before publication; no renderer ordinal mapping is inferred.
	auto pending = context; pending.indexed_source_stamp = reloaded; pending.indexed_source_epoch = UINT64_MAX;
	const auto candidate = OpenTTDWorldSource(pending).CapturePartPalette(key, 31, SPR_FLAT_GRASS_TILE, palettes.front(), 92);
	REQUIRE(candidate); CHECK(candidate.Value().source_epoch == UINT64_MAX); CHECK(candidate.Value().remap_revision == 92);
	REQUIRE(PublishAfterGameTick());
	const auto fresh_stamp = CurrentIndexedSourceStamp(); REQUIRE(fresh_stamp.source_epoch); CHECK(fresh_stamp.source_epoch != stamp.source_epoch);
	auto fresh_context = context; fresh_context.indexed_source_stamp = fresh_stamp; fresh_context.indexed_source_epoch = fresh_stamp.source_epoch;
	OpenTTDWorldSource fresh(fresh_context);
	for (size_t n = 0; n < palettes.size(); ++n) {
		const auto native = oracle(palettes[n]);
		const auto captured = fresh.CapturePartPalette(key, 17, SPR_FLAT_GRASS_TILE, palettes[n], 93);
		REQUIRE(captured); CHECK(captured.Value().source_epoch == fresh_stamp.source_epoch); CHECK(captured.Value().remap_revision == 93);
		for (size_t i = 0; i < 256; ++i) { CHECK(captured.Value().remap[i] == native[i]); CHECK(owned[n].remap[i] == expected[n][i]); }
	}
	CHECK(InfoMapBytes() == map_before);
	StopTickSnapshotSource();
	const auto stopped = fresh.CapturePartPalette(key, 0, SPR_FLAT_GRASS_TILE, palettes.front(), 0);
	REQUIRE_FALSE(stopped); CHECK(stopped.GetError().Category() == Backend::ErrorCategory::InvalidData);
}
