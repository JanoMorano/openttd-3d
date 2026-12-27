/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file interpolation.h Pure previous/current vehicle and effect transforms. */
#ifndef WORLD3D_SNAPSHOT_INTERPOLATION_H
#define WORLD3D_SNAPSHOT_INTERPOLATION_H
#include "schema.h"
#include "../coordinate.h"
#include "snapshot_timing.h"
#include <array>
#include <cmath>
#include <optional>

namespace World3D::Snapshot {
struct InterpolatedTransform {
	std::array<double, 3> position{};
	std::optional<double> facing_steps;
};
template <typename Record>
std::optional<InterpolatedTransform> Interpolate(const Record *previous, const Record *current,
	const SnapshotTiming &before, const SnapshotTiming &after, uint64_t now_ns, bool teleport = false)
{
	if (!current) return {};
	InterpolatedTransform result{{double(current->position.x), double(current->position.y), double(current->position.z)}, {}};
	const auto direction = static_cast<uint8_t>(current->direction);
	if (direction < 8) result.facing_steps = direction;
	if (!previous || previous->key != current->key || teleport) return result;
	const std::array<double, 3> old{double(previous->position.x), double(previous->position.y), double(previous->position.z)};
	const double dx = (result.position[0] - old[0]) / 16, dy = (result.position[1] - old[1]) / 16, dz = WorldTransform::FromOpenTTD({0,0,float(result.position[2] - old[2])}).y;
	if (dx * dx + dy * dy + dz * dz > 4) return result;
	const double fraction = InterpolationFraction(before, after, now_ns);
	for (size_t i = 0; i < 3; ++i) result.position[i] = old[i] + (result.position[i] - old[i]) * fraction;
	const auto old_direction = static_cast<uint8_t>(previous->direction);
	if (direction < 8 && old_direction < 8) {
		double delta = int(direction) - int(old_direction);
		if (delta > 4) delta -= 8;
		if (delta <= -4) delta += 8;
		result.facing_steps = std::fmod(old_direction + delta * fraction + 8, 8);
	}
	return result;
}
} // namespace World3D::Snapshot
#endif /* WORLD3D_SNAPSHOT_INTERPOLATION_H */
