/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file snapshot_timing.h Publication clock and non-extrapolating render phase. */
#ifndef WORLD3D_SNAPSHOT_SNAPSHOT_TIMING_H
#define WORLD3D_SNAPSHOT_SNAPSHOT_TIMING_H

#include <cstdint>
#include <algorithm>
#include <chrono>

namespace World3D::Snapshot {
struct TickTiming {
	uint64_t tick = 0;
	bool paused = false;
	uint16_t speed_percent = 100;
};
struct SnapshotTiming {
	uint64_t tick = 0, published_ns = 0;
	bool paused = false;
	uint16_t speed_percent = 100;
};
inline uint64_t PublicationTimeNs()
{
	return std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

/** One-interval delayed interpolation,never prediction beyond the latest state. */
inline double InterpolationFraction(const SnapshotTiming &previous, const SnapshotTiming &current, uint64_t now_ns)
{
	if (current.paused || previous.paused || previous.speed_percent != current.speed_percent ||
		current.published_ns <= previous.published_ns || current.tick < previous.tick) return 1;
	if (now_ns <= current.published_ns) return 0;
	return std::min(1.0, double(now_ns - current.published_ns) / double(current.published_ns - previous.published_ns));
}
} // namespace World3D::Snapshot

#endif /* WORLD3D_SNAPSHOT_SNAPSHOT_TIMING_H */
