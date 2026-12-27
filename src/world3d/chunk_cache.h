/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file chunk_cache.h Bounded CPU terrain chunk cache. */

#ifndef WORLD3D_CHUNK_CACHE_H
#define WORLD3D_CHUNK_CACHE_H

#include "adapter.h"

namespace World3D {

class ChunkCache {
public:
	static constexpr int CHUNK_SIZE = 16;
	static constexpr int VIEW_DIAMETER = 5;
	static constexpr size_t MAX_CHUNKS = VIEW_DIAMETER * VIEW_DIAMETER;

	bool Update(const TileSource &source, ChunkPosition centre);
	bool Verify(const TileSource &source);
	void MarkTileDirty(uint32_t x, uint32_t y);
	void Clear();
	const std::vector<ChunkMesh> &Chunks() const { return this->chunks; }
	size_t RebuildCount() const { return this->rebuild_count; }

private:
	std::vector<ChunkMesh> chunks;
	std::set<ChunkPosition> dirty_chunks;
	size_t rebuild_count = 0;
};

} // namespace World3D

#endif /* WORLD3D_CHUNK_CACHE_H */
