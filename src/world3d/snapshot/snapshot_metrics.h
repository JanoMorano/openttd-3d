/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file snapshot_metrics.h Root-referenced record storage,not process memory. */
#ifndef WORLD3D_SNAPSHOT_SNAPSHOT_METRICS_H
#define WORLD3D_SNAPSHOT_SNAPSHOT_METRICS_H
#include "snapshot_exchange.h"
#include <array>
#include <type_traits>

namespace World3D::Snapshot {
struct DomainAccounting { uint64_t records = 0, record_bytes = 0, capacity_bytes = 0; };
struct SnapshotMetrics {
	/** Terrain,infrastructure,structures,vegetation,devices,vehicles,effects. */
	std::array<DomainAccounting, 7> domains;
	uint64_t record_bytes = 0, capacity_bytes = 0, build_ns = 0, age_ns = 0;
	uint64_t published = 0, superseded = 0;
	size_t mailbox_depth = 0, world_dirty_events = 0, entity_events = 0;
};
/** Referenced record storage only; queue statistics are a separate atomic sample. */
inline SnapshotMetrics MeasureSnapshot(const WorldSnapshot &root, SnapshotExchangeStats queue, uint64_t now_ns)
{
	SnapshotMetrics result;
	const auto add = [&](size_t domain, const auto &records) {
		using Record = typename std::remove_cvref_t<decltype(records)>::value_type;
		auto &totals = result.domains[domain];
		totals.records += records.size(); totals.record_bytes += records.size() * sizeof(Record);
		totals.capacity_bytes += records.capacity() * sizeof(Record);
	};
	for (const auto &[address, chunk] : *root.chunks) {
		add(0, *chunk.terrain); add(1, *chunk.infrastructure); add(2, *chunk.structures);
		add(3, *chunk.vegetation); add(4, *chunk.devices);
	}
	add(5, *root.vehicles); add(6, *root.effects);
	for (const auto &domain : result.domains) { result.record_bytes += domain.record_bytes; result.capacity_bytes += domain.capacity_bytes; }
	result.build_ns = root.build_ns;
	result.age_ns = now_ns > root.timing.published_ns ? now_ns - root.timing.published_ns : 0;
	result.mailbox_depth = queue.depth; result.published = queue.published; result.superseded = queue.superseded;
	result.world_dirty_events = root.dirty_events.size(); result.entity_events = root.entity_events.size();
	return result;
}
} // namespace World3D::Snapshot
#endif /* WORLD3D_SNAPSHOT_SNAPSHOT_METRICS_H */
