/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_CHUNK_INPUT_H
#define WORLD3D_LANDSCAPE_CHUNK_INPUT_H
#include "chunk_coordinates.h"
#include "../snapshot/snapshot_builder.h"
#include <ranges>
#include <set>
namespace World3D::Landscape {
/** Retain this owner for the lifetime of spans/filtered views passed to CPU workers. */
class LandscapeChunkInput {
public:
	uint64_t Revision() const { return this->source->revision; }
	uint64_t SourceRevision() const { return this->source->source_revision; }
	uint64_t WorldEpoch() const { return this->source->world_epoch; }
	uint32_t Width() const { return this->source->width; }
	uint32_t Height() const { return this->source->height; }
	ChunkKey Key() const { return this->key; }
	RenderObjectKey Owner() const { return this->owner; }
	std::span<const Snapshot::TerrainRecord> Terrain() const { return *this->Domains().terrain; }
	std::span<const Snapshot::InfrastructureRecord> Foundations() const { return *this->Domains().infrastructure; }
	std::span<const Snapshot::StructureRecord> Structures() const { return *this->Domains().structures; }
	std::span<const Snapshot::VegetationRecord> Vegetation() const { return *this->Domains().vegetation; }
	std::span<const Snapshot::DeviceRecord> Devices() const { return *this->Domains().devices; }
	auto Water() const { return this->Terrain() | std::views::filter([](const auto &t){return t.tile_class==Snapshot::TileClass::Water;}); }
	auto Roads() const { return this->Terrain() | std::views::filter([](const auto &t){return t.tile_class==Snapshot::TileClass::Road;}); }
private:
	std::shared_ptr<const Snapshot::WorldSnapshot> source;
	ChunkKey key;
	RenderObjectKey owner;
	LandscapeChunkInput(std::shared_ptr<const Snapshot::WorldSnapshot> source,ChunkKey key,RenderObjectKey owner):source(std::move(source)),key(key),owner(owner) {}
	const Snapshot::ChunkDomains &Domains() const { return this->source->chunks->at(this->key); }
	friend std::optional<LandscapeChunkInput> AssembleLandscapeChunk(std::shared_ptr<const Snapshot::WorldSnapshot>,ChunkKey);
};
inline std::optional<LandscapeChunkInput> AssembleLandscapeChunk(std::shared_ptr<const Snapshot::WorldSnapshot> source,ChunkKey key)
{
	if (!source || source->schema_version!=Snapshot::SchemaVersion || !source->revision || !source->world_epoch || !source->chunks || source->width>4096 || source->height>4096) return {};
	const auto bounds=BuildChunkBounds(key,source->width,source->height); if (!bounds) return {};
	const auto found=source->chunks->find(key); if (found==source->chunks->end()) return {};
	const auto &d=found->second; if (!d.terrain || !d.infrastructure || !d.structures || !d.vegetation || !d.devices) return {};
	std::map<std::pair<uint32_t,uint32_t>,const Snapshot::TerrainRecord *> tiles;
	for (const auto &tile:*d.terrain) {
		if (IsVoidNeighbor(tile.x,tile.y,source->width,source->height) || !bounds->apron.Contains(tile.x,tile.y) || !tile.key.IsValid() || tile.key.category!=RenderObjectCategory::Tile || tile.key.authoritative_id!=tile.y*source->width+tile.x || uint8_t(tile.tile_class)>uint8_t(Snapshot::TileClass::Object) || !tiles.emplace(std::pair{tile.x,tile.y},&tile).second) return {};
	}
	const auto owner=tiles.find({uint32_t(bounds->core.x0),uint32_t(bounds->core.y0)}); if (owner==tiles.end()) return {};
	std::set<std::pair<uint32_t,uint32_t>> foundations;
	for (const auto &f:*d.infrastructure) { const auto tile=tiles.find({f.x,f.y}); if (tile==tiles.end() || tile->second->key!=f.key || !foundations.emplace(f.x,f.y).second) return {}; }
	if (foundations.size()!=tiles.size()) return {};
	std::set<std::pair<uint32_t,uint32_t>> vegetation;
	for (const auto &v:*d.vegetation) { const auto tile=tiles.find({v.x,v.y}); if (tile==tiles.end() || tile->second->key!=v.key || tile->second->tile_class!=Snapshot::TileClass::Trees || !vegetation.emplace(v.x,v.y).second) return {}; }
	return LandscapeChunkInput(std::move(source),key,owner->second->key);
}
}
#endif
