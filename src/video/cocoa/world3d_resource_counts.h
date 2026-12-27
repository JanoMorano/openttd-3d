/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_RESOURCE_COUNTS_H
#define WORLD3D_RESOURCE_COUNTS_H
#include <cstdint>

/** Actual native live allocations, copied from one compositor generation. */
struct World3DResourceCounts {
	uint64_t generation = 0;
	uint64_t meshes = 0, materials = 0, objects = 0, instance_batches = 0;
};

/** Reject a stale/uninitialized reply at the neutral bridge boundary. */
inline bool World3DResourceCountsAdmitted(const World3DResourceCounts &counts, uint64_t generation)
{
	return generation != 0 && counts.generation == generation;
}
#endif
