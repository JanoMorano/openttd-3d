/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_TERRAIN_BUILD_H
#define WORLD3D_LANDSCAPE_TERRAIN_BUILD_H
#include "cpu_chunk_cache.h"
#include "terrain_vertex.h"
#include "terrain_skirts.h"
#include "terrain_normals.h"
#include "terrain_uv.h"
#include "../scene/work_queue.h"
namespace World3D::Landscape {
enum class TerrainBuildState : uint8_t { Cancelled,InvalidInput,Ready };
struct TerrainBuildTicket {
	ChunkKey key;
	uint32_t width=0,height=0;
	uint64_t world_epoch=0,revision=0,build_id=0;
	Snapshot::ChunkDomains input;
	std::stop_source cancellation;
};
struct TerrainBuildResult {
	ChunkKey key;
	uint64_t world_epoch=0,revision=0,build_id=0;
	TerrainBuildState state=TerrainBuildState::Cancelled;
	std::stop_token cancellation;
	std::shared_ptr<const TerrainMesh> geometry;
	std::shared_ptr<const Scene::MeshDescriptor> descriptor;
};
/** Owner-thread capture. Queue uses world_epoch,not snapshot.revision,as its global revision. */
inline std::optional<TerrainBuildTicket> StartTerrainBuild(CpuChunkCache &cache,const Snapshot::WorldSnapshot &snapshot,ChunkKey key)
{
	if (!snapshot.world_epoch || !snapshot.revision || snapshot.schema_version!=Snapshot::SchemaVersion || !snapshot.chunks || !cache.MatchesMap(snapshot.width,snapshot.height) || !BuildChunkBounds(key,snapshot.width,snapshot.height)) return {};
	const auto found=snapshot.chunks->find(key); if (found==snapshot.chunks->end()) return {};
	const auto &input=found->second; if (!input.terrain || !input.infrastructure || !input.structures || !input.vegetation || !input.devices) return {};
	const auto *record=cache.Observe(key,input); if (!record || !cache.BeginTerrainBuild(key)) return {};
	TerrainBuildTicket ticket; ticket.key=key; ticket.width=snapshot.width; ticket.height=snapshot.height; ticket.world_epoch=snapshot.world_epoch; ticket.revision=record->terrain_input_revision; ticket.build_id=record->build_id; ticket.input=input; return ticket;
}
inline bool CancelTerrainBuild(CpuChunkCache &cache,const TerrainBuildTicket &ticket)
{
	auto cancellation=ticket.cancellation; cancellation.request_stop(); return ticket.build_id && cache.CancelBuild(ticket.key,ticket.build_id);
}
/** CPU worker only; snapshots own every input and result,no cache/backend access. */
inline TerrainBuildResult RunTerrainBuild(const TerrainBuildTicket &ticket,const Scene::WorkCancellation &cancel)
{
	TerrainBuildResult out; out.key=ticket.key; out.world_epoch=ticket.world_epoch; out.revision=ticket.revision; out.build_id=ticket.build_id; out.cancellation=ticket.cancellation.get_token();
	const auto cancelled=[&] { return cancel.Cancelled() || out.cancellation.stop_requested(); };
	const auto invalid=[&] { out.state=TerrainBuildState::InvalidInput; return out; };
	if (cancelled()) return out;
	if (!ticket.world_epoch || !ticket.revision || !ticket.build_id || !ticket.input.terrain || !ticket.input.infrastructure) return invalid();
	auto top=BuildTerrain(*ticket.input.terrain,ticket.key,ticket.width,ticket.height,*ticket.input.infrastructure); if (!top) return invalid(); if (cancelled()) return out;
	const auto skirt=BuildTerrainSkirts(*ticket.input.terrain,ticket.key,ticket.width,ticket.height,*ticket.input.infrastructure); if (!skirt) return invalid(); if (cancelled()) return out;
	const auto offset=uint32_t(top->vertices.size()); top->vertices.insert(top->vertices.end(),skirt->vertices.begin(),skirt->vertices.end()); for (auto index:skirt->indices) top->indices.push_back(offset+index);
	top->faces.insert(top->faces.end(),skirt->faces.begin(),skirt->faces.end());
	const auto normals=TerrainNormals(*top); if (!normals) return invalid(); if (cancelled()) return out;
	auto uv=TerrainUV(*normals); if (!uv) return invalid(); if (cancelled()) return out;
	if (!uv->indices.empty()) { auto descriptor=TerrainDescriptor(*uv); if (!descriptor) return invalid(); out.descriptor=std::make_shared<const Scene::MeshDescriptor>(std::move(*descriptor)); }
	out.geometry=std::make_shared<const TerrainMesh>(std::move(*uv)); if (cancelled()) { out.geometry.reset(); out.descriptor.reset(); return out; }
	out.state=TerrainBuildState::Ready; return out;
}
/** Only a true return admits a current result to render-thread upload. */
inline bool ApplyTerrainBuild(CpuChunkCache &cache,uint64_t world_epoch,const TerrainBuildResult &result)
{
	if (!world_epoch || result.world_epoch!=world_epoch || !result.build_id) return false;
	const auto *record=cache.Find(result.key); if (!record || record->build_id!=result.build_id) return false;
	if (record->terrain_input_revision!=result.revision || result.state!=TerrainBuildState::Ready || result.cancellation.stop_requested() || !result.geometry) { cache.CancelBuild(result.key,result.build_id); return false; }
	return cache.CompleteTerrain(result.key,result.revision,result.descriptor,result.build_id,result.geometry);
}
}
#endif
