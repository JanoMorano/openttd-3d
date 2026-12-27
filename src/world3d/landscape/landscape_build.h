/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_LANDSCAPE_BUILD_H
#define WORLD3D_LANDSCAPE_LANDSCAPE_BUILD_H
#include "coverage_batches.h"
#include "terrain_build.h"
#include "terrain_material.h"
#include "water_proxy.h"
#include "road_proxy.h"
#include "tree_proxy.h"
namespace World3D::Landscape {
struct LandscapeChunkBuild {
	TerrainBuildResult terrain;
	TerrainMesh water,roads;
	TreeProxy trees;
	std::vector<RoadProxyDiagnostic> unsupported_roads;
};
struct LandscapeBatchBuild { CoverageBatch batch; uint64_t world_epoch=0,revision=0; std::shared_ptr<const Snapshot::WorldSnapshot> source; std::vector<LandscapeChunkBuild> chunks; };
inline std::optional<TerrainMesh> LandscapeTerrainColours(const LandscapeChunkInput &input,const TerrainMesh &source,uint8_t climate)
{
	std::map<RenderObjectKey,const Snapshot::TerrainRecord *> tiles;for(const auto &tile:input.Terrain())tiles.emplace(tile.key,&tile);
	TerrainMesh out;out.faces=source.faces;std::map<std::pair<uint32_t,std::array<uint8_t,4>>,uint32_t> vertices;
	if(source.faces.size()*3!=source.indices.size())return {};
	for(size_t face=0;face<source.faces.size();++face) {
		const auto &f=source.faces[face];const auto tile=tiles.find(f.owner);if(tile==tiles.end())return {};const auto material=ClassifyTerrainMaterial(*tile->second,climate,f.wall);const auto colour=TerrainMaterial(material).base_colour;std::array<uint8_t,4> tint;for(size_t i=0;i<4;++i)tint[i]=uint8_t(std::lround(colour[i]*255));
		for(size_t corner=0;corner<3;++corner) {const auto index=source.indices[face*3+corner];if(index>=source.vertices.size())return {};const auto [at,added]=vertices.emplace(std::pair{index,tint},uint32_t(out.vertices.size()));if(added) {auto v=source.vertices[index];v.tint=tint;v.material=(v.material&TerrainWallRegion)|material.Code();out.vertices.push_back(v);}out.indices.push_back(at->second);}
	}
	return out;
}
inline std::optional<LandscapeChunkBuild> BuildLandscapeChunk(const LandscapeChunkInput &input,const TerrainBuildTicket &ticket,const Scene::WorkCancellation &cancel)
{
	if(cancel.Cancelled() || cancel.revision!=input.WorldEpoch() || ticket.world_epoch!=input.WorldEpoch() || ticket.key!=input.Key() || ticket.width!=input.Width() || ticket.height!=input.Height() || !ticket.input.terrain || ticket.input.terrain->data()!=input.Terrain().data() || !ticket.input.infrastructure || ticket.input.infrastructure->data()!=input.Foundations().data())return {};
	LandscapeChunkBuild out;out.terrain=RunTerrainBuild(ticket,cancel);if(out.terrain.state!=TerrainBuildState::Ready || !out.terrain.geometry)return {};
	const auto water=BuildWaterProxy(input);const auto roads=BuildRoadProxy(input);const auto trees=BuildTreeProxy(input);if(!water || !roads || !trees || cancel.Cancelled())return {};
	out.water=*water;out.roads=roads->mesh;out.unsupported_roads=roads->unsupported;out.trees=*trees;return out;
}
inline std::optional<LandscapeBatchBuild> BuildLandscapeBatch(std::shared_ptr<const Snapshot::WorldSnapshot> source,CoverageBatch batch,const Scene::WorkCancellation &cancel)
{
	if(!source || cancel.Cancelled() || cancel.revision!=source->world_epoch || !std::has_single_bit(batch.span) || batch.span>256 || batch.origin.x%batch.span || batch.origin.y%batch.span || !BuildChunkBounds(batch.origin,source->width,source->height))return {};
	LandscapeBatchBuild out{batch,source->world_epoch,source->revision,source,{}};
	const uint32_t columns=(source->width+15)/16,rows=(source->height+15)/16;
	for(uint32_t y=batch.origin.y;y<std::min(batch.origin.y+batch.span,rows);++y)for(uint32_t x=batch.origin.x;x<std::min(batch.origin.x+batch.span,columns);++x) {
		if(cancel.Cancelled())return {};const auto input=AssembleLandscapeChunk(source,{x,y});if(!input)return {};
		TerrainBuildTicket ticket;ticket.key={x,y};ticket.width=source->width;ticket.height=source->height;ticket.world_epoch=source->world_epoch;ticket.revision=source->revision;ticket.build_id=1;ticket.input=source->chunks->at({x,y});
		auto chunk=BuildLandscapeChunk(*input,ticket,cancel);if(!chunk)return {};
		const auto colours=LandscapeTerrainColours(*input,*chunk->terrain.geometry,source->presentation?source->presentation->climate:0);if(!colours)return {};
		chunk->terrain.geometry=std::make_shared<const TerrainMesh>(*colours);chunk->terrain.descriptor.reset();if(!colours->indices.empty()) {const auto descriptor=TerrainDescriptor(*colours);if(!descriptor)return {};chunk->terrain.descriptor=std::make_shared<const Scene::MeshDescriptor>(*descriptor);}
		out.chunks.push_back(std::move(*chunk));
	}
	return cancel.Cancelled()?std::nullopt:std::optional(std::move(out));
}
/** Components0terrain,1water,2roads; actual per-face metadata survives batching. */
inline TerrainMesh MergeLandscapeTerrain(std::span<const LandscapeChunkBuild> chunks,int component)
{
	TerrainMesh out;for(const auto &chunk:chunks) {const auto &mesh=component==0?*chunk.terrain.geometry:component==1?chunk.water:chunk.roads;const uint32_t offset=uint32_t(out.vertices.size());out.vertices.insert(out.vertices.end(),mesh.vertices.begin(),mesh.vertices.end());for(auto index:mesh.indices)out.indices.push_back(offset+index);out.faces.insert(out.faces.end(),mesh.faces.begin(),mesh.faces.end());}return out;
}
}
#endif
