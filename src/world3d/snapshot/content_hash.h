/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file content_hash.h Canonical integer-field hashes for debug diagnostics. */
#ifndef WORLD3D_SNAPSHOT_CONTENT_HASH_H
#define WORLD3D_SNAPSHOT_CONTENT_HASH_H
#include "snapshot_builder.h"
#include <tuple>
#include <type_traits>
#include <array>
#include <optional>

namespace World3D::Snapshot {
template <typename Record> auto ContentFields(Record &r)
{
	if constexpr (std::is_same_v<std::remove_const_t<Record>, RouteSpan>) {
		return std::tie(r.start,r.end,r.height,r.type,r.direction,r.transport,r.rail_type,r.road_type,r.tram_type,r.pillars,r.tunnel,r.flat_ramp);
	} else if constexpr (std::is_same_v<std::remove_const_t<Record>, TerrainRecord>) {
		return std::tie(r.key, r.x, r.y, r.base_height, r.slope, r.tile_class, r.ground, r.density,
			r.snow, r.tree_ground, r.tree_density, r.water, r.coast, r.field_type, r.fence_styles, r.clear_variant, r.desert_zone);
	} else if constexpr (std::is_same_v<std::remove_const_t<Record>, InfrastructureRecord>) {
		return std::tuple_cat(std::tie(r.key, r.x, r.y, r.road_bits, r.rail_bits, r.road_type, r.tram_type, r.rail_type,
			r.has_foundation, r.surface_base_height, r.surface_slope, r.has_bridge, r.bridge_ramp,
			r.bridge_axis, r.bridge_height, r.bridge_transport, r.fence_edges,
			r.road_connections, r.tram_connections, r.road_disallowed, r.roadworks, r.roadside, r.snow_or_desert),ContentFields(r.portal),ContentFields(r.overhead));
	} else if constexpr (std::is_same_v<std::remove_const_t<Record>, StructureRecord>) {
		return std::tie(r.key, r.x, r.y, r.kind, r.type_id, r.orientation, r.footprint_x, r.footprint_y, r.construction_state, r.industry_gfx, r.animation_frame, r.random_colour, r.owner);
	} else if constexpr (std::is_same_v<std::remove_const_t<Record>, VegetationRecord>) {
		return std::tie(r.key, r.x, r.y, r.tree_count, r.tree_type, r.growth);
	} else if constexpr (std::is_same_v<std::remove_const_t<Record>, DeviceRecord>) {
		return std::tie(r.key, r.x, r.y, r.signal_bits, r.signal_states, r.crossing, r.crossing_barred, r.signal_types, r.signal_variants, r.reservations, r.owner);
	} else if constexpr (std::is_same_v<std::remove_const_t<Record>, VehicleRecord>) {
		return std::tie(r.key, r.kind, r.subtype, r.position.x, r.position.y, r.position.z, r.direction, r.engine_type, r.owner, r.status, r.loaded, r.reversed, r.incline, r.picture);
	} else if constexpr (std::is_same_v<std::remove_const_t<Record>, EffectRecord>) {
		return std::tie(r.key, r.kind, r.position.x, r.position.y, r.position.z, r.direction, r.animation_state, r.animation_substate, r.status, r.picture, r.progress);
	}
}

class ContentHasher {
public:
	template <typename T> void Add(T value) {
		static_assert(std::is_integral_v<T> || std::is_enum_v<T>);
		const uint64_t bits = static_cast<uint64_t>(value);
		for (unsigned shift = 0; shift < 64; shift += 8) {
			this->value ^= (bits >> shift) & 255; this->value *= 1099511628211ULL;
		}
	}
	void Add(RenderObjectKey key) { this->Add(key.category); this->Add(key.authoritative_id); this->Add(key.generation); }
	uint64_t Value() const { return this->value; }
private:
	uint64_t value = 14695981039346656037ULL;
};

template <typename Record> uint64_t HashRecords(const std::vector<Record> &records)
{
	ContentHasher hash; hash.Add(records.size());
	for (const auto &record : records) std::apply([&](const auto &...field) { (hash.Add(field), ...); }, ContentFields(record));
	return hash.Value();
}
inline std::array<uint64_t, 5> HashContent(const ChunkSnapshot &chunk)
{
	return {HashRecords(chunk.terrain), HashRecords(chunk.infrastructure), HashRecords(chunk.structures), HashRecords(chunk.vegetation), HashRecords(chunk.devices)};
}
inline std::array<uint64_t, 5> HashContent(const ChunkDomains &chunk)
{
	return {HashRecords(*chunk.terrain), HashRecords(*chunk.infrastructure), HashRecords(*chunk.structures), HashRecords(*chunk.vegetation), HashRecords(*chunk.devices)};
}
inline uint64_t HashContent(const WorldSnapshot &root)
{
	ContentHasher hash; hash.Add(root.schema_version); hash.Add(root.width); hash.Add(root.height); hash.Add(root.world_epoch);
	hash.Add(bool(root.grass_source));
	if (root.grass_source) {
		const auto &source = *root.grass_source;
		hash.Add(source.source_epoch); hash.Add(source.graphics_epoch); hash.Add(source.image); hash.Add(source.local_id);
		hash.Add(source.palette_id); hash.Add(source.climate); hash.Add(source.draw_mode); hash.Add(source.palette_remap);
		hash.Add(source.origin_file.size());
		for (unsigned char byte : source.origin_file) hash.Add(byte);
		hash.Add(bool(source.origin_bytes));
		if (source.origin_bytes) {
			hash.Add(source.origin_bytes->size());
			for (uint8_t byte : *source.origin_bytes) hash.Add(byte);
		}
	}
	hash.Add(root.chunks->size());
	for (const auto &[address, chunk] : *root.chunks) {
		hash.Add(address.x); hash.Add(address.y);
		for (const auto domain : HashContent(chunk)) hash.Add(domain);
	}
	hash.Add(HashRecords(*root.vehicles)); hash.Add(HashRecords(*root.effects));
	const auto &settings = *root.presentation;
	hash.Add(settings.companies.size());
	for (const auto &company : settings.companies) {
		hash.Add(company.id); hash.Add(company.colour); hash.Add(company.liveries.size());
		for (const auto &livery : company.liveries) for (const auto component : livery) hash.Add(component);
	}
	hash.Add(settings.transparency); hash.Add(settings.invisibility); hash.Add(settings.climate);
	hash.Add(settings.quality); hash.Add(settings.msaa); hash.Add(settings.anisotropy);
	hash.Add(settings.signals_right); hash.Add(settings.show_reservations);
	return hash.Value();
}

struct DebugHashSample { uint64_t tick, hash; };
class DebugHashSampler {
public:
	std::optional<DebugHashSample> Observe(uint64_t tick, const WorldSnapshot &root) {
		if ((tick & 255) != 0 || this->last_tick == tick) return {};
		this->last_tick = tick;
		return DebugHashSample{tick, HashContent(root)};
	}
private:
	std::optional<uint64_t> last_tick;
};
} // namespace World3D::Snapshot
#endif /* WORLD3D_SNAPSHOT_CONTENT_HASH_H */

