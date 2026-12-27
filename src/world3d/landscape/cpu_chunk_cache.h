/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_CPU_CHUNK_CACHE_H
#define WORLD3D_LANDSCAPE_CPU_CHUNK_CACHE_H
#include "chunk_visibility.h"
#include "../snapshot/snapshot_builder.h"
#include "../scene/mesh_descriptor.h"
#include "terrain_vertex.h"
#include <map>
#include <memory>
#include <stdexcept>
#include <tuple>
#include <algorithm>
namespace World3D::Landscape {
struct ChunkContentRevisions {
	uint64_t terrain=0,infrastructure=0,structures=0,vegetation=0,devices=0;
	bool operator==(const ChunkContentRevisions &) const = default;
};
struct CachedCpuChunk {
	Snapshot::ChunkDomains input;
	ChunkContentRevisions revisions;
	std::shared_ptr<const Scene::MeshDescriptor> terrain_mesh;
	std::shared_ptr<const TerrainMesh> terrain_cpu;
	uint64_t terrain_mesh_revision=0;
	uint64_t terrain_input_revision=0; ///< Raw terrain plus active foundation shape; capture for completion.
	uint64_t build_id=0; ///< Active attempt,distinct even when input revision is unchanged.
	bool visible=false,pinned=false,building=false;
	bool NeedsTerrainBuild() const { return !this->terrain_mesh_revision || this->terrain_mesh_revision!=this->terrain_input_revision; }
};
class CpuChunkCache {
public:
	CpuChunkCache(uint32_t width,uint32_t height,size_t limit=256) : width(width),height(height),limit(limit)
	{
		if (!width || !height || width>MaximumMapTiles || height>MaximumMapTiles || limit<64 || limit>1024) throw std::invalid_argument("invalid CPU chunk cache dimensions/limit");
	}
	CpuChunkCache(const CpuChunkCache &) = delete;
	CpuChunkCache &operator=(const CpuChunkCache &) = delete;
	const CachedCpuChunk *Observe(ChunkKey key,const Snapshot::ChunkDomains &input)
	{
		if (!BuildChunkBounds(key,this->width,this->height) || !input.terrain || !input.infrastructure || !input.structures || !input.vegetation || !input.devices) throw std::invalid_argument("invalid CPU chunk input");
		auto found=this->entries.find(key);
		if (found==this->entries.end()) {
			if (this->entries.size()>=this->limit) {
				auto victim=this->entries.end();
				for (auto it=this->entries.begin();it!=this->entries.end();++it) {
					const auto &entry=it->second; if (entry.record.visible || entry.record.pinned || entry.record.building) continue;
					if (victim==this->entries.end() || std::tie(entry.last_visible,entry.last_use,it->first)<std::tie(victim->second.last_visible,victim->second.last_use,victim->first)) victim=it;
				}
				if (victim==this->entries.end()) return nullptr;
				this->entries.erase(victim); ++this->evictions;
			}
			found=this->entries.emplace(key,Entry{}).first;
		}
		auto &entry=found->second; auto &record=entry.record; auto &revision=record.revisions;
		if (record.input.terrain!=input.terrain) {
			revision.terrain=++this->content_stamp;
			if (!record.terrain_input_revision || GeometryInputs(record.input.terrain)!=GeometryInputs(input.terrain)) record.terrain_input_revision=revision.terrain;
		}
		const bool foundation_changed=record.input.infrastructure!=input.infrastructure && FoundationInputs(record.input.infrastructure)!=FoundationInputs(input.infrastructure);
		if (record.input.infrastructure!=input.infrastructure) revision.infrastructure=++this->content_stamp;
		if (record.input.structures!=input.structures) revision.structures=++this->content_stamp;
		if (record.input.vegetation!=input.vegetation) revision.vegetation=++this->content_stamp;
		if (record.input.devices!=input.devices) revision.devices=++this->content_stamp;
		if (foundation_changed) record.terrain_input_revision=++this->content_stamp;
		record.input=input; entry.last_use=++this->access_stamp; if (record.visible) entry.last_visible=entry.last_use;
		return &record;
	}
	const CachedCpuChunk *Find(ChunkKey key) const { const auto it=this->entries.find(key); return it==this->entries.end()?nullptr:&it->second.record; }
	bool SetProtection(ChunkKey key,bool visible,bool pinned)
	{
		const auto it=this->entries.find(key); if (it==this->entries.end()) return false;
		auto &entry=it->second; entry.record.visible=visible; entry.record.pinned=pinned;
		if (visible) entry.last_visible=entry.last_use=++this->access_stamp; return true;
	}
	bool BeginTerrainBuild(ChunkKey key)
	{
		const auto it=this->entries.find(key); if (it==this->entries.end() || it->second.record.building || !it->second.record.NeedsTerrainBuild()) return false;
		it->second.record.building=true; it->second.record.build_id=++this->build_serial; return true;
	}
	bool CancelBuild(ChunkKey key,uint64_t expected_build=0)
	{
		const auto it=this->entries.find(key); if (it==this->entries.end() || (expected_build && it->second.record.build_id!=expected_build)) return false;
		it->second.record.building=false; it->second.record.build_id=0; return true;
	}
	bool CompleteTerrain(ChunkKey key,uint64_t revision,std::shared_ptr<const Scene::MeshDescriptor> mesh,uint64_t expected_build=0,std::shared_ptr<const TerrainMesh> prepared={})
	{
		const auto it=this->entries.find(key); if (it==this->entries.end() || (mesh && !Scene::ValidateMeshDescriptor(*mesh))) return false;
		auto &record=it->second.record; if (!record.building || record.terrain_input_revision!=revision || (expected_build && record.build_id!=expected_build)) return false;
		record.terrain_mesh=std::move(mesh); record.terrain_cpu=std::move(prepared); record.terrain_mesh_revision=revision; record.building=false; record.build_id=0; ++this->builds; return true;
	}
	bool MatchesMap(uint32_t width,uint32_t height) const { return this->width==width && this->height==height; }
	size_t Size() const { return this->entries.size(); }
	uint64_t BuildCount() const { return this->builds; }
	uint64_t Evictions() const { return this->evictions; }
private:
	static std::vector<std::tuple<RenderObjectKey,uint32_t,uint32_t,uint8_t,uint8_t,uint8_t>> GeometryInputs(const Snapshot::ImmutableRecords<Snapshot::TerrainRecord> &input)
	{
		std::vector<std::tuple<RenderObjectKey,uint32_t,uint32_t,uint8_t,uint8_t,uint8_t>> shapes;
		if (input) for (const auto &tile:*input) { const uint8_t visibility=tile.tile_class==Snapshot::TileClass::Void?1:(tile.tile_class==Snapshot::TileClass::Water && tile.slope==0?2:0); shapes.emplace_back(tile.key,tile.x,tile.y,tile.base_height,tile.slope,visibility); }
		std::sort(shapes.begin(),shapes.end()); return shapes;
	}
	static std::vector<std::tuple<uint32_t,uint32_t,RenderObjectKey,uint8_t,uint8_t>> FoundationInputs(const Snapshot::ImmutableRecords<Snapshot::InfrastructureRecord> &input)
	{
		std::vector<std::tuple<uint32_t,uint32_t,RenderObjectKey,uint8_t,uint8_t>> shapes;
		if (input) for (const auto &f:*input) if (f.has_foundation) shapes.emplace_back(f.x,f.y,f.key,f.surface_base_height,f.surface_slope);
		std::sort(shapes.begin(),shapes.end()); return shapes;
	}
	uint32_t width,height;
	size_t limit;
	struct Entry { CachedCpuChunk record; uint64_t last_visible=0,last_use=0; };
	std::map<ChunkKey,Entry> entries;
	uint64_t content_stamp=0,access_stamp=0,builds=0,evictions=0,build_serial=0;
};
}
#endif
