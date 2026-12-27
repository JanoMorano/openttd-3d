/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it under the GNU General
 * Public License, version 2. See https://www.gnu.org/licenses/old-licenses/gpl-2.0.
 */

/** @file object_key.h Stable renderer-neutral simulation object identities. */

#ifndef WORLD3D_SNAPSHOT_OBJECT_KEY_H
#define WORLD3D_SNAPSHOT_OBJECT_KEY_H

#include <compare>
#include <cstdint>

namespace World3D {

enum class RenderObjectCategory : uint8_t {
	Unknown = 0,
	Tile = 1,
	House = 2,
	Town = 3,
	Station = 4,
	Industry = 5,
	Object = 6,
	Vehicle = 7,
	Effect = 8,
};

/**
 * Authoritative ID0 is valid; category0 or generation0 is invalid.
 * Adapters normalize multi-tile records to their authoritative root ID and
 * supply a new generation when an ID is reused. These keys own no pointers.
 */
struct RenderObjectKey {
	RenderObjectCategory category = RenderObjectCategory::Unknown;
	uint32_t authoritative_id = 0;
	uint64_t generation = 0;

	constexpr bool IsValid() const
	{
		return this->category >= RenderObjectCategory::Tile && this->category <= RenderObjectCategory::Effect && this->generation != 0;
	}
	auto operator<=>(const RenderObjectKey &) const = default;
};

/** FNV-1a64 over three little-endian 8-byte scalars; equality uses the full key, not this hash. */
constexpr uint64_t HashRenderObjectKey(const RenderObjectKey &key)
{
	uint64_t hash = 14695981039346656037ULL;
	const uint64_t fields[]{static_cast<uint64_t>(key.category), key.authoritative_id, key.generation};
	for (const uint64_t field : fields) {
		for (uint8_t byte = 0; byte < 8; ++byte) {
			hash ^= static_cast<uint8_t>(field >> (byte * 8));
			hash *= 1099511628211ULL;
		}
	}
	return hash;
}

} // namespace World3D

#endif /* WORLD3D_SNAPSHOT_OBJECT_KEY_H */
