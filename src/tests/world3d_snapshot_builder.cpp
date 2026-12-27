/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_snapshot_builder.cpp Complete tick publication and native map lifetimes. */

#include "../world3d/snapshot/snapshot_builder.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../world3d/snapshot/content_hash.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../clear_map.h"
#include "../void_map.h"
#include "../road.h"
#include "../town.h"
#include "../town_map.h"
#include "../newgrf_house.h"
#include "../viewport_func.h"
#include "../settings_type.h"
#include "../company_type.h"
#include "../openttd.h"
#include "../world3d/world3d.h"

extern TileIndex _cur_tileloop_tile;

using namespace World3D::Snapshot;
using World3D::RenderObjectCategory;
using World3D::RenderObjectKey;

namespace {
class TickFixture final : public WorldSource {
public:
	uint32_t Width() const override { return 32; }
	uint32_t Height() const override { return 16; }
	uint64_t Revision() const override { return this->revision; }
	ChunkSnapshot ReadChunk(ChunkAddress address) const override { ++this->reads; return this->chunks.at(address); }
	EntitySnapshot ReadEntities() const override { return this->entities; }
	std::optional<GrassSpriteSource> ReadGrassSpriteSource() const override { return this->grass_source; }
	uint64_t revision = 5;
	mutable size_t reads = 0;
	std::map<ChunkAddress, ChunkSnapshot> chunks;
	EntitySnapshot entities;
	std::optional<GrassSpriteSource> grass_source;
};

TickFixture Fixture()
{
	TickFixture source;
	for (uint32_t x : {0, 1}) {
		auto &c = source.chunks[{x, 0}];
		const RenderObjectKey key{RenderObjectCategory::Tile, x * 16, 1};
		c.terrain.push_back({key, x * 16, 0});
		c.infrastructure.push_back({key, x * 16, 0});
		c.structures.push_back({{RenderObjectCategory::House, x * 16, 1}, x * 16, 0, StructureClass::House, 2});
		c.vegetation.push_back({key, x * 16, 0, 1, 3, 4});
		c.devices.push_back({key, x * 16, 0});
	}
	source.entities.vehicles.push_back({{RenderObjectCategory::Vehicle, 0, 1}, VehicleClass::Train, 0, {16, 32, 0}});
	EffectRecord effect;
	effect.key = {RenderObjectCategory::Effect, 1, 1}; effect.kind = EffectClass::Bubble;
	source.entities.effects.push_back(effect);
	return source;
}

struct NativeTickCleanup {
	GameMode mode = _game_mode;
	PauseModes pause = _pause_mode;
	LandscapeType climate = _settings_game.game_creation.landscape;
	TileIndex tileloop = _cur_tileloop_tile;
	~NativeTickCleanup() {
		StopTickSnapshotSource(); World3D::Invalidate();
		_town_pool.CleanPool(); _game_mode = this->mode; _pause_mode = this->pause;
		_settings_game.game_creation.landscape = this->climate;
		_cur_tileloop_tile = this->tileloop;
	}
};

void NativeMap()
{
	Map::Allocate(64, 64); ResetRoadTypes();
	_cur_tileloop_tile = TileIndex{1};
	for (auto tile : Map::Iterate()) {
		if (IsInnerTile(tile)) MakeClear(tile, ClearGround::Grass, 3); else MakeVoid(tile);
		SetTileHeight(tile, 0);
	}
}

const TerrainRecord &TerrainAt(const WorldSnapshot &snapshot, uint32_t x, uint32_t y)
{
	const auto &records = *snapshot.chunks->at({x / 16, y / 16}).terrain;
	const auto found = std::ranges::find_if(records, [=](const auto &r) { return r.x == x && r.y == y; });
	REQUIRE(found != records.end());
	return *found;
}
} // namespace

TEST_CASE("W44-008 snapshot retains shared grass selection across dirty tiles and reloads")
{
	auto source = Fixture();
	source.grass_source = GrassSpriteSource{31, 9, 3981, 3981, 0, 0, IndexedDrawMode::Normal, "ogfx1_base.grf", false};
	source.grass_source->origin_bytes = std::make_shared<const std::vector<uint8_t>>(std::vector<uint8_t>{1, 2, 3});
	SnapshotBuilder builder;
	const auto first = builder.BuildAfterTick(source, {}, {}, {}, 7, {}, 31);
	REQUIRE(first); REQUIRE(first->grass_source);
	CHECK(first->grass_source->origin_file == "ogfx1_base.grf");
	CHECK_FALSE(builder.BuildAfterTick(source, {}, {}, {}, 7, {}, 31));
	source.grass_source->origin_bytes = std::make_shared<const std::vector<uint8_t>>(std::vector<uint8_t>{1, 2, 3});
	CHECK_FALSE(builder.BuildAfterTick(source, {}, {}, {}, 7, {}, 31));
	source.chunks[{0, 0}].terrain[0].density = 3;
	const WorldDirtyEvent dirty[] = {{DirtyCategory::Terrain, TileDirtyRectangle{0, 0, 16, 16}}};
	const auto changed = builder.BuildAfterTick(source, dirty, {}, {}, 7, {}, 31);
	REQUIRE(changed); CHECK(changed->grass_source == first->grass_source);
	CHECK(first->chunks->at({0, 0}).terrain->at(0).density == 0);
	source.grass_source->source_epoch = 32; source.grass_source->graphics_epoch = 10;
	source.grass_source->origin_file = "replacement.grf";
	const auto reloaded = builder.BuildAfterTick(source, {}, {}, {}, 7, {}, 32);
	REQUIRE(reloaded); REQUIRE(reloaded->grass_source);
	CHECK(reloaded->grass_source != first->grass_source);
	CHECK(reloaded->grass_source->origin_file == "replacement.grf");
	CHECK(first->grass_source->source_epoch == 31);
	CHECK(first->grass_source->origin_file == "ogfx1_base.grf");
	source.grass_source.reset();
	const auto absent = builder.BuildAfterTick(source, {}, {}, {}, 7, {}, 32);
	REQUIRE(absent); CHECK_FALSE(absent->grass_source);
	source.grass_source = *reloaded->grass_source;
	const auto returned = builder.BuildAfterTick(source, {}, {}, {}, 7, {}, 32);
	REQUIRE(returned); REQUIRE(returned->grass_source);
	CHECK(*returned->grass_source == *reloaded->grass_source);
	source.grass_source->source_epoch = 31;
	const auto stale = builder.BuildAfterTick(source, {}, {}, {}, 7, {}, 32);
	REQUIRE(stale); CHECK_FALSE(stale->grass_source);
}

TEST_CASE("W44-008 snapshot grass provenance participates in reuse and content hash")
{
	auto source = Fixture();
	source.grass_source = GrassSpriteSource{31, 9, 3981, 3981, 0, 0, IndexedDrawMode::Normal, "ogfx1_base.grf", false};
	source.grass_source->origin_bytes = std::make_shared<const std::vector<uint8_t>>(std::vector<uint8_t>{1, 2, 3});
	SnapshotBuilder builder;
	const auto first = builder.BuildAfterTick(source, {}, {}, {}, 7, {}, 31);
	REQUIRE(first); REQUIRE(first->grass_source);
	const auto initial_hash = HashContent(*first);
	SECTION("origin") { source.grass_source->origin_file = "other.grf"; }
	SECTION("local id") { ++source.grass_source->local_id; }
	SECTION("image") { ++source.grass_source->image; }
	SECTION("palette") { ++source.grass_source->palette_id; }
	SECTION("normalization") { source.grass_source->palette_remap = true; }
	SECTION("mode") { source.grass_source->draw_mode = IndexedDrawMode::ColourRemap; }
	SECTION("graphics lifetime") { ++source.grass_source->graphics_epoch; }
	SECTION("wrong climate") { source.grass_source->climate = 1; }
	SECTION("missing graphics lifetime") { source.grass_source->graphics_epoch = 0; }
	SECTION("missing owned source bytes") { source.grass_source->origin_bytes.reset(); }
	SECTION("same length changed source bytes") { source.grass_source->origin_bytes = std::make_shared<const std::vector<uint8_t>>(std::vector<uint8_t>{1, 4, 3}); }
	const auto changed = builder.BuildAfterTick(source, {}, {}, {}, 7, {}, 31);
	REQUIRE(changed); CHECK(HashContent(*changed) != initial_hash);
	CHECK(changed->chunks == first->chunks); CHECK(changed->vehicles == first->vehicles);
	CHECK(HashContent(*first) == initial_hash);
	if (source.grass_source->climate != 0 || source.grass_source->graphics_epoch == 0) CHECK_FALSE(changed->grass_source);
	else { REQUIRE(changed->grass_source); CHECK(*changed->grass_source == *source.grass_source); }
}

TEST_CASE("W07-010 publishes once and reuses exactly the unchanged domains")
{
	SnapshotBuilder builder;
	auto source = Fixture();
	PresentationState settings;
	const auto first = builder.BuildAfterTick(source, {}, {}, settings, 7);
	REQUIRE(first); CHECK(first->revision == 1); CHECK(first->source_revision == 5);
	CHECK(first->world_epoch == 7); CHECK(first->schema_version == 1);
	REQUIRE(first->chunks->size() == 2); CHECK(source.reads == 2);
	CHECK(first->chunks->begin()->first == ChunkAddress{0, 0});
	CHECK_FALSE(builder.BuildAfterTick(source, {}, {}, settings, 7));
	CHECK(source.reads == 2);
	const WorldDirtyEvent dirty[] = {{DirtyCategory::Terrain, TileDirtyRectangle{0, 0, 16, 16}}};
	CHECK_FALSE(builder.BuildAfterTick(source, dirty, {}, settings, 7));
	CHECK(source.reads == 3);
	source.chunks[{0, 0}].terrain[0].base_height = 3;
	source.revision = 6;
	const auto changed = builder.BuildAfterTick(source, dirty, {}, settings, 7);
	REQUIRE(changed); CHECK(changed->revision == 2); CHECK(changed->source_revision == 6);
	const auto &a = first->chunks->at({0, 0}); const auto &b = changed->chunks->at({0, 0});
	CHECK(a.terrain != b.terrain); CHECK(a.infrastructure == b.infrastructure);
	CHECK(a.structures == b.structures); CHECK(a.vegetation == b.vegetation); CHECK(a.devices == b.devices);
	CHECK(first->chunks->at({1, 0}) == changed->chunks->at({1, 0}));
	CHECK(first->vehicles == changed->vehicles); CHECK(first->effects == changed->effects);
	CHECK(first->presentation == changed->presentation);
	CHECK(a.terrain->at(0).base_height == 0); CHECK(b.terrain->at(0).base_height == 3);
	source.entities.vehicles[0].position.x = 48;
	const auto moving = builder.BuildAfterTick(source, {}, {}, settings, 7);
	REQUIRE(moving); CHECK(moving->revision == 3);
	CHECK(moving->chunks == changed->chunks); CHECK(moving->vehicles != changed->vehicles);
	CHECK(moving->effects == changed->effects); CHECK(changed->vehicles->at(0).position.x == 16);
	settings.transparency = 2;
	const auto material = builder.BuildAfterTick(source, {}, {}, settings, 7);
	REQUIRE(material); CHECK(material->revision == 4);
	CHECK(material->chunks == moving->chunks); CHECK(material->vehicles == moving->vehicles);
	CHECK(material->presentation != moving->presentation);
	CHECK(moving->presentation->transparency == 0); CHECK(material->presentation->transparency == 2);
}

TEST_CASE("W07-010 held complete snapshots never expose staged source edits")
{
	SnapshotBuilder builder;
	auto source = Fixture();
	const auto before = builder.BuildAfterTick(source, {}, {}, {}, 1);
	REQUIRE(before);
	source.chunks[{0, 0}].structures[0].construction_state = 2;
	CHECK(before->chunks->at({0, 0}).structures->at(0).construction_state == 0);
	source.chunks[{0, 0}].terrain[0].base_height = 8;
	CHECK(before->chunks->at({0, 0}).terrain->at(0).base_height == 0);
	const WorldDirtyEvent dirty[] = {{DirtyCategory::Structure, TileDirtyRectangle{0, 0, 16, 16}}};
	const auto after = builder.BuildAfterTick(source, dirty, {}, {}, 1);
	REQUIRE(after);
	CHECK(after->chunks->at({0, 0}).structures->at(0).construction_state == 2);
	CHECK(after->chunks->at({0, 0}).terrain->at(0).base_height == 8);
	CHECK(before->chunks->at({0, 0}).structures->at(0).construction_state == 0);
	const auto replacement = builder.BuildAfterTick(source, {}, {}, {}, 2);
	REQUIRE(replacement); CHECK(replacement->revision == 3); CHECK(replacement->world_epoch == 2);
	CHECK(replacement->chunks != after->chunks);
}

TEST_CASE("W07-010 entity footprint events schedule static reads and preserve explicit lifetimes")
{
	SnapshotBuilder builder;
	auto source = Fixture();
	const auto before = builder.BuildAfterTick(source, {}, {}, {}, 1);
	const auto key = source.chunks[{1, 0}].structures[0].key;
	source.chunks[{1, 0}].structures[0].type_id = 7;
	const EntityDirtyEvent changes[] = {{EntityEventKind::Changed, key, TileDirtyRectangle{16, 0, 1, 1}, TileDirtyRectangle{16, 0, 1, 1}}};
	const auto after = builder.BuildAfterTick(source, {}, changes, {}, 1);
	REQUIRE(after); CHECK(after->entity_events.size() == 1);
	CHECK(after->chunks->at({1, 0}).structures->at(0).type_id == 7);
	CHECK(before->chunks->at({1, 0}).structures->at(0).type_id == 2);
	CHECK(after->chunks->at({0, 0}) == before->chunks->at({0, 0}));
}

TEST_CASE("W07-010 rejects worker builder capture before source reads")
{
	SnapshotBuilder builder;
	auto source = Fixture();
	std::shared_ptr<const WorldSnapshot> result;
	std::thread worker([&] { result = builder.BuildAfterTick(source, {}, {}, {}, 1); });
	worker.join(); CHECK_FALSE(result); CHECK(source.reads == 0);
}

TEST_CASE("W07-010 native post-tick publication follows actual dirty and map allocation lifetimes")
{
	NativeTickCleanup cleanup;
	NativeMap(); _game_mode = GameMode::Editor; _pause_mode = {};
	_settings_game.game_creation.landscape = LandscapeType::Temperate;
	World3D::Invalidate();
	StateGameLoop();
	const auto first = LatestTickSnapshot();
	REQUIRE(first); REQUIRE(first->chunks->size() == 16);
	CHECK(first->revision == 1); CHECK(first->world_epoch != 0);
	const auto key = TerrainAt(*first, 7, 7).key;
	CHECK(key == RenderObjectKey{RenderObjectCategory::Tile, TileXY(7, 7).base(), first->world_epoch});
	CHECK_FALSE(PublishAfterGameTick());
	SetTileHeight(TileXY(7, 7), 1); MarkTileDirtyByTile(TileXY(7, 7));
	const auto changed = PublishAfterGameTick();
	REQUIRE(changed); CHECK(changed->revision == 2);
	CHECK(TerrainAt(*changed, 7, 7).base_height == 0);
	CHECK(TerrainAt(*changed, 7, 7).slope == 8);
	CHECK(TerrainAt(*first, 7, 7).slope == 0);
	CHECK(TerrainAt(*first, 7, 7).base_height == 0);
	CHECK(changed->chunks->at({3, 3}) == first->chunks->at({3, 3}));
	NativeMap(); CHECK_FALSE(LatestTickSnapshot());
	const auto replaced = PublishAfterGameTick();
	REQUIRE(replaced); CHECK(replaced->revision == 3);
	CHECK(replaced->world_epoch == first->world_epoch + 1);
	CHECK(TerrainAt(*replaced, 7, 7).key.generation == replaced->world_epoch);
	std::shared_ptr<const WorldSnapshot> worker_result;
	std::thread worker([&] { worker_result = PublishAfterGameTick(); });
	worker.join(); CHECK_FALSE(worker_result);
	StopTickSnapshotSource(); CHECK_FALSE(LatestTickSnapshot());
}

TEST_CASE("W07-010 actual house creation and deletion retire and replace root keys")
{
	NativeTickCleanup cleanup;
	NativeMap(); ResetHouses(); _game_mode = GameMode::Editor;
	const TileIndex tile = TileXY(5, 5);
	REQUIRE(Town::CanAllocateItem()); auto *town = Town::Create(TileXY(4, 4));
	InitializeBuildingCounts(); InitializeBuildingCounts(town); IncreaseBuildingCount(town, 0);
	MakeHouseTile(tile, town->index, 0, 0, 0, 0, false);
	World3D::Invalidate();
	const auto first = PublishAfterGameTick();
	REQUIRE(first);
	const auto &structures = *first->chunks->at({0, 0}).structures;
	REQUIRE(structures.size() == 1);
	const auto key = structures[0].key;
	CHECK(key.category == RenderObjectCategory::House); CHECK(key.authoritative_id == tile.base());
	CHECK(key.generation != 0);
	town->cache.num_houses = 1;
	ClearTownHouse(town, tile);
	MakeHouseTile(tile, town->index, 0, 0, 0, 0, false);
	MarkTileDirtyByTile(tile);
	const auto rebuilt = PublishAfterGameTick();
	REQUIRE(rebuilt);
	CHECK(rebuilt->chunks->at({0, 0}).structures->at(0).key.generation == key.generation + 1);
	CHECK(structures[0].key == key);
}

TEST_CASE("W44-008 native palette source change forces quiet same-world full capture")
{
	SnapshotBuilder builder;auto source=Fixture();
	const auto first=builder.BuildAfterTick(source,{},{},{},7,{},31);REQUIRE(first);CHECK(first->indexed_source_epoch==31);CHECK(source.reads==2);
	CHECK_FALSE(builder.BuildAfterTick(source,{},{},{},7,{},31));CHECK(source.reads==2);
	/* No dirty event, native revision or world/tick change: a graphics source
	 * replacement must still reread both chunks and publish an immutable root. */
	source.chunks[{1,0}].structures[0].type_id=91;
	const auto replaced=builder.BuildAfterTick(source,{},{},{},7,{},32);REQUIRE(replaced);
	CHECK(replaced!=first);CHECK(replaced->world_epoch==7);CHECK(replaced->source_revision==first->source_revision);CHECK(replaced->indexed_source_epoch==32);CHECK(replaced->revision==first->revision+1);CHECK(source.reads==4);
	CHECK(replaced->chunks!=first->chunks);CHECK(replaced->chunks->at({1,0}).structures->at(0).type_id==91);CHECK(first->chunks->at({1,0}).structures->at(0).type_id==2);CHECK(first->indexed_source_epoch==31);
	CHECK_FALSE(builder.BuildAfterTick(source,{},{},{},7,{},32));CHECK(source.reads==4);
	SnapshotBuilder legacy;const auto untextured=legacy.BuildAfterTick(source,{},{},{},7);REQUIRE(untextured);CHECK(untextured->indexed_source_epoch==0);
}

TEST_CASE("W44-008 native palette reload completion activates only on a settled snapshot")
{
	NativeTickCleanup cleanup;StopTickSnapshotSource();NativeMap();_game_mode=GameMode::Editor;_pause_mode={};_settings_game.game_creation.landscape=LandscapeType::Temperate;World3D::Invalidate();
	const auto obsolete=BeginIndexedGraphicsReload();REQUIRE(obsolete!=0);const auto pending=CurrentIndexedSourceStamp();CHECK(pending.world_epoch!=0);CHECK(pending.graphics_epoch==obsolete);CHECK(pending.source_epoch==0);
	CHECK_FALSE(pending.graphics_ready);
	CHECK_FALSE(CompleteIndexedGraphicsReload(0));CHECK_FALSE(CompleteIndexedGraphicsReload(obsolete+1));CHECK(CurrentIndexedSourceStamp()==pending);
	CHECK_FALSE(CurrentIndexedSourceStamp().graphics_ready);
	PublishAfterGameTick();CHECK(CurrentIndexedSourceStamp().source_epoch==0);CHECK_FALSE(ReadIndexedPalette(0));
	const auto ticket=BeginIndexedGraphicsReload();REQUIRE(ticket>obsolete);CHECK_FALSE(CompleteIndexedGraphicsReload(obsolete));REQUIRE(CompleteIndexedGraphicsReload(ticket));CHECK_FALSE(CompleteIndexedGraphicsReload(ticket));CHECK(CurrentIndexedSourceStamp().source_epoch==0);
	CHECK(CurrentIndexedSourceStamp().graphics_ready);
	const auto first=PublishAfterGameTick();REQUIRE(first);const auto active=CurrentIndexedSourceStamp();REQUIRE(active.source_epoch!=0);CHECK(active.world_epoch==first->world_epoch);CHECK(active.graphics_epoch==ticket);CHECK(first->indexed_source_epoch==active.source_epoch);CHECK(LatestTickSnapshot()==first);
	const auto next_ticket=BeginIndexedGraphicsReload();CHECK(next_ticket>ticket);CHECK(CurrentIndexedSourceStamp().source_epoch==0);CHECK_FALSE(LatestTickSnapshot());
	CHECK_FALSE(CurrentIndexedSourceStamp().graphics_ready);
	REQUIRE(CompleteIndexedGraphicsReload(next_ticket));CHECK(CurrentIndexedSourceStamp().source_epoch==0);
	CHECK(CurrentIndexedSourceStamp().graphics_ready);
	const auto changed=PublishAfterGameTick();REQUIRE(changed);const auto newer=CurrentIndexedSourceStamp();CHECK(newer.world_epoch==active.world_epoch);CHECK(newer.source_epoch>active.source_epoch);CHECK(changed!=first);CHECK(changed->indexed_source_epoch==newer.source_epoch);CHECK(changed->chunks!=first->chunks);CHECK(first->indexed_source_epoch==active.source_epoch);
}

TEST_CASE("W44-008 native palette cache owns all RGBA bytes and dirty0 reads preserve revision")
{
	NativeTickCleanup cleanup;StopTickSnapshotSource();NativeMap();_game_mode=GameMode::Editor;_pause_mode={};_settings_game.game_creation.landscape=LandscapeType::Temperate;World3D::Invalidate();
	const auto ticket=BeginIndexedGraphicsReload();REQUIRE(CompleteIndexedGraphicsReload(ticket));REQUIRE(PublishAfterGameTick());const auto stamp=CurrentIndexedSourceStamp();REQUIRE(stamp.source_epoch!=0);CHECK_FALSE(ReadIndexedPalette(stamp.source_epoch));
	std::array<uint8_t,1024> rgba{};for(unsigned i=0;i<256;++i){rgba[4*i]=uint8_t(i);rgba[4*i+1]=uint8_t(i^0xa5);rgba[4*i+2]=uint8_t(255-i);rgba[4*i+3]=uint8_t(i^0x5a);}
	CHECK_FALSE(PublishIndexedPalette({},rgba));REQUIRE(PublishIndexedPalette(stamp,rgba));auto first=ReadIndexedPalette(stamp.source_epoch);REQUIRE(first);CHECK(first->source_epoch==stamp.source_epoch);CHECK(first->palette_revision!=0);
	for(unsigned i=0;i<256;++i){CAPTURE(i);CHECK(first->rgba[4*i]==i);CHECK(first->rgba[4*i+1]==uint8_t(i^0xa5));CHECK(first->rgba[4*i+2]==255-i);CHECK(first->rgba[4*i+3]==uint8_t(i^0x5a));}
	const auto revision=first->palette_revision;rgba.fill(7);first->rgba.fill(9);
	const auto late=ReadIndexedPalette(stamp.source_epoch);REQUIRE(late);CHECK(late->rgba[4*17]==17);CHECK(late->rgba[4*17+1]==uint8_t(17^0xa5));CHECK(late->palette_revision==revision);
	for(unsigned read=0;read<3;++read){const auto quiet=ReadIndexedPalette(stamp.source_epoch);REQUIRE(quiet);CHECK(quiet->rgba==late->rgba);CHECK(quiet->palette_revision==revision);}
	for(unsigned field=0;field<3;++field){auto stale=stamp;if(field==0)++stale.world_epoch;else if(field==1)++stale.graphics_epoch;else ++stale.source_epoch;CHECK_FALSE(PublishIndexedPalette(stale,rgba));}
	CHECK_FALSE(ReadIndexedPalette(0));CHECK_FALSE(ReadIndexedPalette(stamp.source_epoch+1));const auto unchanged=ReadIndexedPalette(stamp.source_epoch);REQUIRE(unchanged);CHECK(unchanged->palette_revision==revision);
	REQUIRE(PublishIndexedPalette(stamp,rgba));const auto delivered=ReadIndexedPalette(stamp.source_epoch);REQUIRE(delivered);CHECK(delivered->palette_revision==revision+1);CHECK(delivered->rgba==rgba);CHECK(late->rgba[4*17]==17);
}

TEST_CASE("W44-008 native palette map and stop invalidate tickets without reuse")
{
	NativeTickCleanup cleanup;StopTickSnapshotSource();NativeMap();_game_mode=GameMode::Editor;_pause_mode={};_settings_game.game_creation.landscape=LandscapeType::Temperate;World3D::Invalidate();
	const auto ticket=BeginIndexedGraphicsReload();REQUIRE(CompleteIndexedGraphicsReload(ticket));REQUIRE(PublishAfterGameTick());const auto original=CurrentIndexedSourceStamp();REQUIRE(original.source_epoch!=0);
	std::array<uint8_t,1024> rgba{};rgba.fill(21);REQUIRE(PublishIndexedPalette(original,rgba));
	NativeMap();CHECK(CurrentIndexedSourceStamp().source_epoch==0);CHECK_FALSE(LatestTickSnapshot());CHECK_FALSE(ReadIndexedPalette(original.source_epoch));CHECK_FALSE(PublishIndexedPalette(original,rgba));
	CHECK(CurrentIndexedSourceStamp().graphics_ready);CHECK(CurrentIndexedSourceStamp().graphics_epoch==original.graphics_epoch);
	const auto next=PublishAfterGameTick();REQUIRE(next);const auto mapped=CurrentIndexedSourceStamp();CHECK(mapped.world_epoch>original.world_epoch);CHECK(mapped.source_epoch>original.source_epoch);CHECK(next->indexed_source_epoch==mapped.source_epoch);CHECK_FALSE(ReadIndexedPalette(mapped.source_epoch));REQUIRE(PublishIndexedPalette(mapped,rgba));
	StopTickSnapshotSource();CHECK(CurrentIndexedSourceStamp().source_epoch==0);CHECK_FALSE(LatestTickSnapshot());CHECK_FALSE(ReadIndexedPalette(mapped.source_epoch));CHECK_FALSE(PublishIndexedPalette(mapped,rgba));
	const auto next_ticket=BeginIndexedGraphicsReload();CHECK(next_ticket>ticket);CHECK_FALSE(CompleteIndexedGraphicsReload(ticket));REQUIRE(CompleteIndexedGraphicsReload(next_ticket));REQUIRE(PublishAfterGameTick());const auto restarted=CurrentIndexedSourceStamp();CHECK(restarted.source_epoch>mapped.source_epoch);CHECK(restarted.graphics_epoch>mapped.graphics_epoch);CHECK_FALSE(ReadIndexedPalette(restarted.source_epoch));
	CHECK(restarted.graphics_ready);
}
