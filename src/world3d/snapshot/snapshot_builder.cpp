/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file snapshot_builder.cpp Exact domain reuse at the authoritative tick boundary. */

#include "snapshot_builder.h"
#include "tile_dirty_events.h"
#include <algorithm>
#include <tuple>

namespace World3D::Snapshot {
static auto Fields(const TerrainRecord &r)
{
	return std::tie(r.key, r.x, r.y, r.base_height, r.slope, r.tile_class, r.ground, r.density,
		r.snow, r.tree_ground, r.tree_density, r.water, r.coast, r.field_type, r.fence_styles, r.clear_variant, r.desert_zone);
}

static auto Fields(const InfrastructureRecord &r)
{
	return std::tie(r.key, r.x, r.y, r.road_bits, r.rail_bits, r.road_type, r.tram_type, r.rail_type,
		r.has_foundation, r.surface_base_height, r.surface_slope, r.has_bridge, r.bridge_ramp,
		r.bridge_axis, r.bridge_height, r.bridge_transport, r.fence_edges,
		r.road_connections, r.tram_connections, r.road_disallowed, r.roadworks,r.roadside,r.snow_or_desert,r.portal,r.overhead);
}

static auto Fields(const StructureRecord &r)
{
	return std::tie(r.key, r.x, r.y, r.kind, r.type_id, r.orientation, r.footprint_x, r.footprint_y, r.construction_state, r.industry_gfx, r.animation_frame, r.random_colour, r.owner);
}

static auto Fields(const VegetationRecord &r) { return std::tie(r.key, r.x, r.y, r.tree_count, r.tree_type, r.growth); }
static auto Fields(const DeviceRecord &r) { return std::tie(r.key, r.x, r.y, r.signal_bits, r.signal_states, r.crossing, r.crossing_barred, r.signal_types, r.signal_variants, r.reservations, r.owner); }
static auto Fields(const VehicleRecord &r)
{
	return std::tie(r.key, r.kind, r.subtype, r.position.x, r.position.y, r.position.z, r.direction, r.engine_type, r.owner, r.status, r.loaded, r.reversed, r.incline, r.free_end, r.picture);
}
static auto Fields(const EffectRecord &r)
{
	return std::tie(r.key, r.kind, r.position.x, r.position.y, r.position.z, r.direction, r.animation_state, r.animation_substate, r.status, r.picture, r.progress);
}

template <typename Record>
static ImmutableRecords<Record> Reuse(ImmutableRecords<Record> previous, std::vector<Record> values)
{
	if (previous && std::ranges::equal(*previous, values, [](const auto &a, const auto &b) { return Fields(a) == Fields(b); })) return previous;
	return std::make_shared<const std::vector<Record>>(std::move(values));
}

std::shared_ptr<const WorldSnapshot> SnapshotBuilder::BuildAfterTick(const WorldSource &source,
	std::span<const WorldDirtyEvent> dirty, std::span<const EntityDirtyEvent> entities,
	PresentationState presentation, uint64_t world_epoch, TickTiming timing, uint64_t indexed_source_epoch)
{
	if (this->source_thread != std::this_thread::get_id() || world_epoch == 0) return {};
	const uint64_t started_ns = PublicationTimeNs();
	const auto width = source.Width(), height = source.Height();
	if (width == 0 || height == 0) return {};
	auto selection = source.ReadGrassSpriteSource();
	if (selection && (!indexed_source_epoch || selection->source_epoch != indexed_source_epoch ||
		!selection->graphics_epoch || selection->climate != presentation.climate)) selection.reset();
	std::shared_ptr<const GrassSpriteSource> grass_source;
	if (selection) {
		grass_source = this->current && this->current->world_epoch == world_epoch && this->current->grass_source &&
			*this->current->grass_source == *selection ? this->current->grass_source : std::make_shared<const GrassSpriteSource>(std::move(*selection));
	}
	const bool full = !this->current || this->current->world_epoch != world_epoch ||
		this->current->indexed_source_epoch != indexed_source_epoch ||
		this->current->width != width || this->current->height != height;
	std::set<ChunkAddress> requested;
	const auto request = [&](TileDirtyRectangle r) {
		if (r.width == 0 || r.height == 0 || r.x >= width || r.y >= height) return;
		const auto end_x = std::min<uint64_t>(width, uint64_t(r.x) + r.width);
		const auto end_y = std::min<uint64_t>(height, uint64_t(r.y) + r.height);
		for (uint32_t x = r.x / 16; x <= (end_x - 1) / 16; ++x) {
			for (uint32_t y = r.y / 16; y <= (end_y - 1) / 16; ++y) requested.insert({x, y});
		}
	};
	if (full) request({0, 0, width, height});
	for (const auto &event : dirty) {
		if (event.category == DirtyCategory::Vehicle || event.category == DirtyCategory::Presentation) continue;
		if (const auto *rectangle = std::get_if<TileDirtyRectangle>(&event.target)) request(*rectangle);
	}
	TileDirtyEvents footprints;
	for (const auto &event : entities) {
		for (const auto &bounds : {event.previous, event.current}) {
			if (bounds) {
				if (const auto *rectangle = std::get_if<TileDirtyRectangle>(&*bounds)) footprints.Mark(*rectangle, width, height);
			}
		}
	}
	for (const auto &event : footprints.Drain()) request(std::get<TileDirtyRectangle>(event.target));
	auto chunks = full ? std::shared_ptr<const ChunkDomainsMap>{} : this->current->chunks;
	if (!requested.empty()) {
		auto draft = full ? std::make_shared<ChunkDomainsMap>() : std::make_shared<ChunkDomainsMap>(*chunks);
		bool changed = full;
		for (const auto &address : requested) {
			auto values = source.ReadChunk(address);
			const auto old = full ? ChunkDomains{} : draft->at(address);
			ChunkDomains next{Reuse(old.terrain, std::move(values.terrain)), Reuse(old.infrastructure, std::move(values.infrastructure)),
				Reuse(old.structures, std::move(values.structures)), Reuse(old.vegetation, std::move(values.vegetation)), Reuse(old.devices, std::move(values.devices))};
			changed |= next != old;
			(*draft)[address] = std::move(next);
		}
		if (changed) chunks = std::move(draft);
	}
	auto values = source.ReadEntities();
	auto vehicles = Reuse(full ? ImmutableRecords<VehicleRecord>{} : this->current->vehicles, std::move(values.vehicles));
	auto effects = Reuse(full ? ImmutableRecords<EffectRecord>{} : this->current->effects, std::move(values.effects));
	auto settings = !full && *this->current->presentation == presentation ? this->current->presentation : std::make_shared<const PresentationState>(std::move(presentation));
	if (!full && chunks == this->current->chunks && vehicles == this->current->vehicles &&
		grass_source == this->current->grass_source &&
		effects == this->current->effects && settings == this->current->presentation && entities.empty() &&
		timing.paused == this->current->timing.paused && timing.speed_percent == this->current->timing.speed_percent) return {};
	auto result = std::make_shared<WorldSnapshot>();
	result->revision = this->current ? this->current->revision + 1 : 1;
	result->source_revision = source.Revision(); result->world_epoch = world_epoch;
	result->indexed_source_epoch = indexed_source_epoch;
	result->grass_source = std::move(grass_source);
	result->width = width; result->height = height;
	result->timing = {timing.tick, PublicationTimeNs(), timing.paused, timing.speed_percent};
	result->chunks = std::move(chunks); result->vehicles = std::move(vehicles); result->effects = std::move(effects);
	result->presentation = std::move(settings);
	result->dirty_events.assign(dirty.begin(), dirty.end()); result->entity_events.assign(entities.begin(), entities.end());
	result->build_ns = PublicationTimeNs() - started_ns;
	this->current = result;
	return result;
}
} // namespace World3D::Snapshot
