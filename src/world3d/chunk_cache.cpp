/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file chunk_cache.cpp Bounded CPU terrain chunk cache. */

#include "../stdafx.h"
#include "chunk_cache.h"

#include "terrain_mesh.h"

#include "../safeguards.h"

namespace World3D {

static uint64_t HashTile(uint64_t hash, const TileSample &tile)
{
	static constexpr uint64_t FNV_PRIME = 1099511628211ULL;
	auto add = [&](uint64_t value) {
		for (uint8_t byte = 0; byte < 8; ++byte) {
			hash ^= static_cast<uint8_t>(value >> (byte * 8));
			hash *= FNV_PRIME;
		}
	};
	add(tile.x);
	add(tile.y);
	add(tile.base_height);
	add(tile.slope);
	add(static_cast<uint8_t>(tile.kind));
	add(tile.road_bits);
	add(tile.rail_bits);
	add(tile.has_foundation);
	add(tile.surface_base_height);
	add(tile.surface_slope);
	add(tile.has_bridge);
	add(tile.bridge_ramp);
	add(tile.bridge_axis);
	add(tile.bridge_height);
	add(tile.bridge_transport);
	add(static_cast<uint8_t>(tile.structure));
	add(tile.logical_id);
	add(tile.type_id);
	add(tile.orientation);
	add(tile.footprint_x);
	add(tile.footprint_y);
	add(tile.construction_state);
	add(tile.tree_count);
	add(tile.field_type);
	add(tile.fence_edges);
	add(tile.coast);
	add(tile.signal_bits);
	add(tile.signal_states);
	add(tile.crossing);
	add(tile.crossing_barred);
	return hash;
}

static uint64_t HashChunk(const TileSource &source, ChunkPosition position)
{
	uint64_t hash = 14695981039346656037ULL;
	const int begin_x = position.x * ChunkCache::CHUNK_SIZE;
	const int begin_y = position.y * ChunkCache::CHUNK_SIZE;
	const int end_x = std::min(begin_x + ChunkCache::CHUNK_SIZE, static_cast<int>(source.Width()));
	const int end_y = std::min(begin_y + ChunkCache::CHUNK_SIZE, static_cast<int>(source.Height()));
	for (int y = begin_y; y < end_y; ++y) {
		for (int x = begin_x; x < end_x; ++x) hash = HashTile(hash, source.Read(x, y));
	}
	return hash;
}

static ChunkMesh BuildChunk(const TileSource &source, ChunkPosition position)
{
	ChunkMesh result;
	result.position = position;
	const int begin_x = position.x * ChunkCache::CHUNK_SIZE;
	const int begin_y = position.y * ChunkCache::CHUNK_SIZE;
	const int end_x = std::min(begin_x + ChunkCache::CHUNK_SIZE, static_cast<int>(source.Width()));
	const int end_y = std::min(begin_y + ChunkCache::CHUNK_SIZE, static_cast<int>(source.Height()));
	if (begin_x < 0 || begin_y < 0 || begin_x >= end_x || begin_y >= end_y) return result;
	result.content_hash = HashChunk(source, position);

	result.mesh.vertices.reserve((end_x - begin_x) * (end_y - begin_y) * 12);
	for (int y = begin_y; y < end_y; ++y) {
		for (int x = begin_x; x < end_x; ++x) {
			const TileSample tile = source.Read(x, y);
			Mesh tile_mesh = BuildTileMesh(tile);
			result.mesh.vertices.insert(result.mesh.vertices.end(), tile_mesh.vertices.begin(), tile_mesh.vertices.end());
			std::vector<Instance> instances = BuildTileInstances(tile);
			result.instances.insert(result.instances.end(), instances.begin(), instances.end());
		}
	}
	return result;
}

bool ChunkCache::Update(const TileSource &source, ChunkPosition centre)
{
	std::vector<ChunkPosition> wanted;
	wanted.reserve(MAX_CHUNKS);
	for (int y = centre.y - VIEW_DIAMETER / 2; y <= centre.y + VIEW_DIAMETER / 2; ++y) {
		for (int x = centre.x - VIEW_DIAMETER / 2; x <= centre.x + VIEW_DIAMETER / 2; ++x) {
			if (x < 0 || y < 0 || x * CHUNK_SIZE >= static_cast<int>(source.Width()) || y * CHUNK_SIZE >= static_cast<int>(source.Height())) continue;
			wanted.push_back({x, y});
		}
	}

	bool changed = wanted.size() != this->chunks.size();
	std::vector<ChunkMesh> replacement;
	replacement.reserve(wanted.size());
	for (const ChunkPosition &position : wanted) {
		auto existing = std::find_if(this->chunks.begin(), this->chunks.end(), [&](const ChunkMesh &chunk) { return chunk.position == position; });
		if (existing != this->chunks.end()) {
			if (this->dirty_chunks.contains(position)) {
				const uint64_t content_hash = HashChunk(source, position);
				if (content_hash != existing->content_hash) {
					replacement.push_back(BuildChunk(source, position));
					++this->rebuild_count;
					changed = true;
					continue;
				}
			}
			replacement.push_back(std::move(*existing));
		} else {
			replacement.push_back(BuildChunk(source, position));
			++this->rebuild_count;
			changed = true;
		}
	}

	this->chunks = std::move(replacement);
	this->dirty_chunks.clear();
	assert(this->chunks.size() <= MAX_CHUNKS);
	return changed;
}

bool ChunkCache::Verify(const TileSource &source)
{
	bool changed = false;
	for (ChunkMesh &chunk : this->chunks) {
		if (HashChunk(source, chunk.position) == chunk.content_hash) continue;
		chunk = BuildChunk(source, chunk.position);
		++this->rebuild_count;
		changed = true;
	}
	return changed;
}

void ChunkCache::MarkTileDirty(uint32_t x, uint32_t y)
{
	const int chunk_x = static_cast<int>(x / CHUNK_SIZE);
	const int chunk_y = static_cast<int>(y / CHUNK_SIZE);
	std::array<int, 3> xs{chunk_x, chunk_x, chunk_x};
	std::array<int, 3> ys{chunk_y, chunk_y, chunk_y};
	size_t x_count = 1;
	size_t y_count = 1;
	if (x % CHUNK_SIZE == 0 && chunk_x > 0) xs[x_count++] = chunk_x - 1;
	if (x % CHUNK_SIZE == CHUNK_SIZE - 1) xs[x_count++] = chunk_x + 1;
	if (y % CHUNK_SIZE == 0 && chunk_y > 0) ys[y_count++] = chunk_y - 1;
	if (y % CHUNK_SIZE == CHUNK_SIZE - 1) ys[y_count++] = chunk_y + 1;

	for (size_t yi = 0; yi < y_count; ++yi) {
		for (size_t xi = 0; xi < x_count; ++xi) {
			const ChunkPosition position{xs[xi], ys[yi]};
			if (std::ranges::any_of(this->chunks, [&](const ChunkMesh &chunk) { return chunk.position == position; })) this->dirty_chunks.insert(position);
		}
	}
}

void ChunkCache::Clear()
{
	this->chunks.clear();
	this->dirty_chunks.clear();
	this->rebuild_count = 0;
}

} // namespace World3D
