/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file openttd_snapshot_runtime.cpp Native owned source publication after a complete tick. */

#include "../../stdafx.h"
#include "openttd_snapshot_runtime.h"
#include "../frontend/render_guard.h"
#include "openttd_world_source.h"
#include "openttd_entity_events.h"
#include "openttd_presentation_events.h"
#include "tile_dirty_events.h"
#include "snapshot_exchange.h"
#ifndef NDEBUG
#include "content_hash.h"
#include "missing_dirty_verifier.h"
#include "../../debug.h"
#endif
#include "../backend/config.h"
#include "../../town.h"
#include "../../town_map.h"
#include "../../progress.h"
#include "../../genworld.h"
#include "../../gfx_func.h"
#include "../../timer/timer_game_tick.h"
#include <atomic>
#include <mutex>

#include "../../safeguards.h"

namespace World3D::Snapshot {
static std::atomic<uint64_t> _map_epoch{0};
static std::mutex _map_lifetime_mutex;
static std::map<uint32_t, uint64_t> _house_counters, _live_houses;
static std::map<uint32_t, uint64_t> _depot_counters, _live_depots;

static uint64_t _graphics_epoch = 0, _indexed_source_counter = 0, _indexed_source_epoch = 0, _palette_revision = 0;
static bool _graphics_ready = false;
static std::optional<PaletteSample> _indexed_palette;

/** Caller holds the native lifetime mutex. */
static IndexedSourceStamp IndexedStamp() { return {_map_epoch.load(), _graphics_epoch, _indexed_source_epoch, _graphics_ready}; }
static void InvalidateIndexedSource()
{
	_indexed_source_epoch = 0;
	_indexed_palette.reset();
}

IndexedSourceStamp CurrentIndexedSourceStamp()
{
	std::lock_guard lock(_map_lifetime_mutex);
	return IndexedStamp();
}

uint64_t BeginIndexedGraphicsReload()
{
	std::lock_guard lock(_map_lifetime_mutex);
	InvalidateIndexedSource();
	_graphics_ready = false;
	return ++_graphics_epoch;
}

bool CompleteIndexedGraphicsReload(uint64_t expected_graphics_epoch)
{
	std::lock_guard lock(_map_lifetime_mutex);
	if (expected_graphics_epoch == 0 || expected_graphics_epoch != _graphics_epoch || _graphics_ready) return false;
	_graphics_ready = true;
	return true;
}

bool PublishIndexedPalette(IndexedSourceStamp expected, const std::array<uint8_t, 1024> &rgba)
{
	std::lock_guard lock(_map_lifetime_mutex);
	if (expected.source_epoch == 0 || expected != IndexedStamp()) return false;
	_indexed_palette = PaletteSample{rgba, expected.source_epoch, ++_palette_revision};
	return true;
}

std::optional<PaletteSample> ReadIndexedPalette(uint64_t expected_source_epoch)
{
	std::lock_guard lock(_map_lifetime_mutex);
	if (expected_source_epoch == 0 || expected_source_epoch != _indexed_source_epoch) return {};
	return _indexed_palette;
}

void NotifySnapshotDepotCreated(uint32_t id)
{
	std::lock_guard lock(_map_lifetime_mutex); _live_depots[id] = ++_depot_counters[id];
}
void NotifySnapshotDepotDeleted(uint32_t id)
{
	std::lock_guard lock(_map_lifetime_mutex); _live_depots.erase(id);
}
uint64_t CurrentDepotIncarnation(uint32_t id)
{
	std::lock_guard lock(_map_lifetime_mutex); const auto found = _live_depots.find(id); return found == _live_depots.end() ? 0 : found->second;
}

RenderObjectKey CurrentSourceKey(RenderObjectCategory category,uint32_t id) {
	if(category==RenderObjectCategory::Tile)return {category,id,_map_epoch.load()};
	if(category==RenderObjectCategory::House) {
		std::lock_guard lock(_map_lifetime_mutex);const auto found=_live_houses.find(id);
		return found==_live_houses.end()?RenderObjectKey{}:RenderObjectKey{category,id,found->second};
	}
	return ReadLiveEntityKey(category,id);
}

void NotifySnapshotMapAllocated()
{
	std::lock_guard lock(_map_lifetime_mutex);
	_map_epoch.fetch_add(1);
	InvalidateIndexedSource();
	_live_houses.clear();
	_live_depots.clear();
}

void NotifySnapshotHouseCreated(uint32_t tile)
{
	std::lock_guard lock(_map_lifetime_mutex);
	_live_houses[tile] = ++_house_counters[tile];
}

void NotifySnapshotHouseDeleted(uint32_t tile)
{
	std::lock_guard lock(_map_lifetime_mutex);
	_live_houses.erase(tile);
}

/** Owned metadata only;005does the native record extraction on this source thread. */
class TickWorldSource final : public WorldSource {
public:
	TickWorldSource(SourceCaptureContext context, uint64_t epoch) : revision(context.revision), source(std::move(context), epoch), width(Map::SizeX()), height(Map::SizeY()) {}
	uint32_t Width() const override { return this->width; }
	uint32_t Height() const override { return this->height; }
	uint64_t Revision() const override { return this->revision; }
	ChunkSnapshot ReadChunk(ChunkAddress address) const override
	{
		return this->source.ReadChunk(address);
	}
	EntitySnapshot ReadEntities() const override { return this->source.ReadEntities(); }
	std::optional<GrassSpriteSource> ReadGrassSpriteSource() const override { return this->source.ReadGrassSpriteSource(); }
private:
	const uint64_t revision;
	const OpenTTDWorldSource source;
	const uint32_t width, height;
};

struct TickRuntime {
	const std::thread::id source_thread = std::this_thread::get_id();
	SnapshotBuilder builder;
	OpenTTDEntityEvents entities;
	OpenTTDPresentationEvents presentation;
	Backend::RendererConfig config;
	uint64_t seeded_epoch = 0;
	std::shared_ptr<const GrassSpriteSource> grass_source;
#ifndef NDEBUG
	DebugHashSampler debug_hash;
	MissingDirtyVerifier debug_scan;
	uint64_t completed_calls = 0;
	std::shared_ptr<const WorldSnapshot> debug_root;
#endif
};

static std::mutex _runtime_mutex;
static std::unique_ptr<TickRuntime> _runtime;
static SnapshotExchange _exchange;

std::shared_ptr<const WorldSnapshot> PublishAfterGameTick()
{
	std::lock_guard lock(_runtime_mutex);
	if (_runtime && _runtime->source_thread != std::this_thread::get_id()) return {};
	const bool menu = _game_mode == GameMode::Menu && Frontend::ProcessRenderGuard().OriginalGuiEnabled();
	if ((_game_mode != GameMode::Normal && _game_mode != GameMode::Editor && !menu) || (HasModalProgress() && !IsPreparingGeneratedWorld()) || Map::Size() == 0) return {};
	if (!_runtime) {
		_runtime = std::make_unique<TickRuntime>();
		_exchange.Open();
	}
	IndexedSourceStamp capture_stamp;
	bool graphics_ready;
	uint64_t indexed_source_epoch;
	{
		std::lock_guard lifetime_lock(_map_lifetime_mutex);
		capture_stamp = IndexedStamp();
		graphics_ready = _graphics_ready;
		indexed_source_epoch = capture_stamp.source_epoch;
		/* Reserve before capture: even a rejected candidate must never be reused
		 * by the builder's retained root on a later same-world reload. */
		if (indexed_source_epoch == 0 && graphics_ready && capture_stamp.world_epoch != 0) indexed_source_epoch = ++_indexed_source_counter;
	}
	const auto epoch = capture_stamp.world_epoch;
	auto events = _runtime->entities.CaptureAndDrain();
	auto context = _runtime->entities.CaptureContext(TimerGameTick::counter);
	context.indexed_source_stamp = capture_stamp;
	context.indexed_source_epoch = indexed_source_epoch;
	context.cached_grass_source = _runtime->grass_source;
	{
		std::lock_guard lifetime_lock(_map_lifetime_mutex);
		if (_runtime->seeded_epoch != epoch) {
			for (auto tile : Map::Iterate()) {
				const auto id = static_cast<TileIndex>(tile).base();
				if (IsTileType(tile, TileType::House) && !_live_houses.contains(id)) _live_houses[id] = ++_house_counters[id];
			}
			_runtime->seeded_epoch = epoch;
		}
		for (const auto &[id, generation] : _live_houses) context.generations[{RenderObjectCategory::House, id}] = generation;
	}
	TickWorldSource source(std::move(context), epoch);
	auto presentation = _runtime->presentation.Capture(_runtime->config);
	auto dirty = World3D::DrainTileDirtyEvents();
	auto result = _runtime->builder.BuildAfterTick(source, dirty, events, std::move(presentation.state), epoch,
		{TimerGameTick::counter, _pause_mode.Any(), _game_speed}, indexed_source_epoch);
#ifndef NDEBUG
	if (result) _runtime->debug_root = result;
	if (_runtime->debug_root) {
		auto repair = _runtime->debug_scan.Scan(source, *_runtime->debug_root, ++_runtime->completed_calls);
		if (!repair.empty()) {
			for (const auto &event : repair) {
				const auto core = std::get<TileDirtyRectangle>(event.target);
				Debug(Facility::Misc, Severity::Critical, "World3D missing dirty category={} source=OpenTTDWorldSource::ReadChunk core=({},{},{},{})", static_cast<uint8_t>(event.category), core.x, core.y, core.width, core.height);
			}
			dirty.insert(dirty.end(), repair.begin(), repair.end());
			result = _runtime->builder.BuildAfterTick(source, dirty, events, *_runtime->debug_root->presentation, epoch,
				{TimerGameTick::counter, _pause_mode.Any(), _game_speed}, indexed_source_epoch);
			if (result) _runtime->debug_root = result;
		}
		if (const auto sample = _runtime->debug_hash.Observe(TimerGameTick::counter, *_runtime->debug_root)) {
			Debug(Facility::Misc, Severity::Info, "World3D snapshot content tick={} hash={:016x}", sample->tick, sample->hash);
		}
	}
#endif
	if (result) {
		std::lock_guard lifetime_lock(_map_lifetime_mutex);
		if (capture_stamp != IndexedStamp() || graphics_ready != _graphics_ready || !_exchange.Publish(result)) return {};
		_indexed_source_epoch = indexed_source_epoch;
		_runtime->grass_source = result->grass_source;
	}
	return result;
}

std::shared_ptr<const WorldSnapshot> LatestTickSnapshot()
{
	std::lock_guard lifetime_lock(_map_lifetime_mutex);
	auto result = _exchange.ReadLatest();
	return result && result->world_epoch == _map_epoch.load() && result->indexed_source_epoch == _indexed_source_epoch ? result : nullptr;
}

void StopTickSnapshotSource()
{
	std::lock_guard lock(_runtime_mutex);
	{
		std::lock_guard lifetime_lock(_map_lifetime_mutex);
		InvalidateIndexedSource();
		_exchange.Close();
	}
	_runtime.reset();
}
} // namespace World3D::Snapshot
