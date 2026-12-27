/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file instance_batch.h Owned renderer-neutral instance upload records. */
#ifndef WORLD3D_SCENE_INSTANCE_BATCH_H
#define WORLD3D_SCENE_INSTANCE_BATCH_H
#include "instance_batch_key.h"
#include "../snapshot/object_key.h"
#include <array>
#include <cmath>
#include <optional>
#include <set>
#include <span>
#include <vector>

namespace World3D::Scene {
struct InstanceDescriptor {
	std::array<float, 12> transform{1,0,0,0, 0,1,0,0, 0,0,1,0}; ///< Row-major affine 3x4.
	std::array<float, 4> colour{1,1,1,1};
	std::array<float, 4> company_colour{1,1,1,1};
	RenderObjectKey object_id;
};
struct alignas(16) PackedInstance {
	std::array<float, 12> transform;
	std::array<float, 4> colour;
	std::array<float, 4> company_colour;
	std::array<uint32_t, 4> object_id; ///< Category, authoritative ID, generation low/high.
};
static_assert(sizeof(PackedInstance) == 96);
struct InstanceBatch {
	InstanceBatchKey key;
	std::vector<PackedInstance> instances;
};
inline std::optional<InstanceBatch> BuildInstanceBatch(const InstanceBatchKey &key, std::span<const InstanceDescriptor> input)
{
	if (!key.mesh || !key.material || key.layer > RenderLayer::Selection || input.empty()) return std::nullopt;
	InstanceBatch batch{key, {}};
	batch.instances.reserve(input.size());
	std::set<RenderObjectKey> seen;
	const auto normalized = [](float value) { return std::isfinite(value) && value >= 0 && value <= 1; };
	for (const auto &instance : input) {
		if (!instance.object_id.IsValid() || !seen.insert(instance.object_id).second) return std::nullopt;
		for (float value : instance.transform) if (!std::isfinite(value)) return std::nullopt;
		for (float value : instance.colour) if (!normalized(value)) return std::nullopt;
		for (float value : instance.company_colour) if (!normalized(value)) return std::nullopt;
		const auto &id = instance.object_id;
		batch.instances.push_back({instance.transform, instance.colour, instance.company_colour,
			{static_cast<uint32_t>(id.category), id.authoritative_id, static_cast<uint32_t>(id.generation), static_cast<uint32_t>(id.generation >> 32)}});
	}
	return batch;
}
}
#endif /* WORLD3D_SCENE_INSTANCE_BATCH_H */
