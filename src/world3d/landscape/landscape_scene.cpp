/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "../coordinate.h"
#include "landscape_scene.h"
#include "terrain_chunk_presentation.h"
#include "terrain_build_priority.h"
#include "predictive_streaming.h"
#include "water_surface_inputs.h"
#include "../frontend/vegetation_presenter.h"
#include "../frontend/grass_terrain_parts.h"
#include "../scene/upload_scheduler.h"
#include <chrono>
#include <thread>
#include "../../safeguards.h"
namespace World3D::Landscape {
namespace {
using BatchKey=std::tuple<uint32_t,uint32_t,uint32_t>;
Scene::MaterialDescriptor TerrainMaterial() { Scene::MaterialDescriptor material;material.roughness=1;return material; }
BatchKey Key(CoverageBatch b) {return {b.origin.x,b.origin.y,b.span};}
bool MatchesGrassSource(const Snapshot::WorldSnapshot &root,const GrassTerrainPainter &grass)
{
	return grass.source && root.grass_source && root.presentation && root.indexed_source_epoch && grass.source->source_epoch==root.indexed_source_epoch && grass.source->graphics_epoch && grass.source->climate<4 && grass.source->climate==root.presentation->climate &&
		(grass.source==root.grass_source || *grass.source==*root.grass_source);
}
bool SameSource(const Snapshot::WorldSnapshot &a,const Snapshot::WorldSnapshot &b,CoverageBatch batch)
{
	if(a.world_epoch!=b.world_epoch || a.width!=b.width || a.height!=b.height || !a.chunks || !b.chunks || !a.presentation || !b.presentation || a.presentation->climate!=b.presentation->climate)return false;
	for(uint32_t y=batch.origin.y;y<std::min(batch.origin.y+batch.span,(a.height+15)/16);++y)for(uint32_t x=batch.origin.x;x<std::min(batch.origin.x+batch.span,(a.width+15)/16);++x) {
		const auto aa=a.chunks->find({x,y}),bb=b.chunks->find({x,y});if(aa==a.chunks->end() || bb==b.chunks->end())return false;
		if(aa->second.terrain!=bb->second.terrain || aa->second.infrastructure!=bb->second.infrastructure || aa->second.vegetation!=bb->second.vegetation || aa->second.devices!=bb->second.devices || aa->second.structures!=bb->second.structures)return false;
	}
	return true;
}
struct Payload {
	std::shared_ptr<const LandscapeBatchBuild> data;
	std::vector<TerrainBuildResult> raw_terrain; ///< Styling may cut openings; never reuse that as source terrain.
	std::array<std::shared_ptr<const TerrainMesh>,3> geometry;
	std::array<std::shared_ptr<const Scene::MeshDescriptor>,3> meshes;
	std::shared_ptr<const TerrainMesh> grass_geometry;
	std::shared_ptr<const Scene::MeshDescriptor> grass_mesh;
	TreeProxy trees;
	std::array<uint64_t,4> builds{};
	uint64_t terrain_builds=0;
	uint64_t bytes=0;
};
auto FoundationInputs(const Snapshot::ChunkDomains &d)
{
	std::vector<std::tuple<RenderObjectKey,uint32_t,uint32_t,uint8_t,uint8_t>> out;
	for(const auto &f:*d.infrastructure)if(f.has_foundation)out.emplace_back(f.key,f.x,f.y,f.surface_base_height,f.surface_slope);
	std::sort(out.begin(),out.end());return out;
}
auto TerrainShapes(const Snapshot::ChunkDomains &d)
{
	std::vector<std::tuple<RenderObjectKey,uint32_t,uint32_t,uint8_t,uint8_t,uint8_t>> out;
	for(const auto &t:*d.terrain)out.emplace_back(t.key,t.x,t.y,t.base_height,t.slope,t.tile_class==Snapshot::TileClass::Void?1:t.tile_class==Snapshot::TileClass::Water && !t.slope?2:0);
	std::sort(out.begin(),out.end());return out;
}
auto TerrainMaterials(const Snapshot::ChunkDomains &d,ChunkKey key,uint8_t climate)
{
	std::vector<std::tuple<RenderObjectKey,uint32_t,uint32_t>> out;
	for(const auto &t:*d.terrain)if(t.x/16==key.x && t.y/16==key.y && t.tile_class!=Snapshot::TileClass::Void && !(t.tile_class==Snapshot::TileClass::Water && !t.slope))out.emplace_back(t.key,ClassifyTerrainMaterial(t,climate).Code(),ClassifyTerrainMaterial(t,climate,true).Code());
	std::sort(out.begin(),out.end());return out;
}
auto GrassInputs(const Snapshot::ChunkDomains &d,ChunkKey key)
{
	std::vector<RenderObjectKey> out;for(const auto &t:*d.terrain)if(t.x/16==key.x && t.y/16==key.y && t.tile_class==Snapshot::TileClass::Clear && t.ground==Snapshot::GroundClass::Grass && t.density==3 && !t.snow && !t.slope)out.push_back(t.key);
	std::sort(out.begin(),out.end());return out;
}
auto PictureInputs(const Snapshot::ChunkDomains &d,ChunkKey key)
{
	std::vector<std::tuple<RenderObjectKey,Snapshot::TileClass,Snapshot::GroundClass,uint8_t,bool,Snapshot::TreeGroundClass,uint8_t,uint8_t,uint8_t,bool,bool>> out;
	for(size_t i=0;i<d.terrain->size();++i)if(const auto &t=(*d.terrain)[i];t.x/16==key.x && t.y/16==key.y) {
		// Both domains list the tiles in the same order; the search is only a fallback.
		const auto f=i<d.infrastructure->size() && (*d.infrastructure)[i].key==t.key?d.infrastructure->begin()+i:std::ranges::find(*d.infrastructure,t.key,&Snapshot::InfrastructureRecord::key);
		out.emplace_back(t.key,t.tile_class,t.ground,t.density,t.snow,t.tree_ground,t.tree_density,t.field_type,t.clear_variant,t.coast,f!=d.infrastructure->end() && f->snow_or_desert);
	}
	std::sort(out.begin(),out.end());return out;
}
auto FenceInputs(const Snapshot::ChunkDomains &d,ChunkKey key)
{
	std::vector<std::tuple<RenderObjectKey,uint16_t,uint8_t,uint8_t>> out;
	for(const auto &t:*d.terrain)if(t.fence_styles && t.x/16==key.x && t.y/16==key.y)out.emplace_back(t.key,t.fence_styles,t.base_height,t.slope);
	std::sort(out.begin(),out.end());return out;
}
auto WaterInputs(const Snapshot::ChunkDomains &d,ChunkKey key)
{
	std::vector<std::tuple<RenderObjectKey,uint32_t,uint32_t,uint8_t,uint8_t,Snapshot::WaterClass,bool>> out;
	for(const auto &t:*d.terrain)if(t.x/16==key.x && t.y/16==key.y && t.tile_class==Snapshot::TileClass::Water)out.emplace_back(t.key,t.x,t.y,t.base_height,t.slope,t.water,t.coast);
	std::sort(out.begin(),out.end());return out;
}
auto WetTerrainInputs(const Snapshot::ChunkDomains &d)
{
	auto out=BuildWaterSurfaceInputs(*d.terrain,*d.structures);
	for(auto &[position,input]:out){input.tile.water=Snapshot::WaterClass::Unknown;input.lock=false;}
	return out;
}
auto RoadInputs(const Snapshot::ChunkDomains &d,ChunkKey key)
{
	std::vector<std::tuple<RenderObjectKey,uint32_t,uint32_t,uint8_t,uint8_t,bool,uint8_t,uint8_t,uint8_t,uint8_t,uint8_t,uint8_t,uint8_t,uint8_t,uint8_t,bool,uint8_t,bool,bool,bool>> out;
	for(const auto &t:*d.terrain)if(t.tile_class==Snapshot::TileClass::Road) {
		const bool core=t.x/16==key.x && t.y/16==key.y;
		auto f=*std::find_if(d.infrastructure->begin(),d.infrastructure->end(),[&](const auto &f){return f.key==t.key;});
		if(!core) {
			const auto x=std::clamp(t.x,key.x*16,key.x*16+15),y=std::clamp(t.y,key.y*16,key.y*16+15);
			if(t.x!=x && t.y!=y)continue; // Diagonal apron cells never suppress a core edge.
			if(std::ranges::none_of(*d.terrain,[&](const auto &v){return v.x==x && v.y==y && v.tile_class==Snapshot::TileClass::Road;}))continue;
			const auto neighbour=std::ranges::find_if(*d.infrastructure,[&](const auto &v){return v.x==x && v.y==y;});
			const uint8_t edge=t.x<x?8:t.x>x?2:t.y<y?1:4,opposite=t.x<x?2:t.x>x?8:t.y<y?4:1;
			if(neighbour==d.infrastructure->end() || !(neighbour->road_bits&edge))continue;
			f.road_connections&=opposite;f.tram_connections&=opposite;
			f.road_bits=f.road_connections|f.tram_connections;if(!f.road_bits)continue;
			// The apron affects seam height/coverage, not neighbouring decorations.
			f.rail_bits=0;f.road_disallowed=0;f.roadworks=false;f.roadside=0;f.snow_or_desert=false;
		}
		const auto device=std::ranges::find(*d.devices,t.key,&Snapshot::DeviceRecord::key);
		const bool crossing=core && device!=d.devices->end() && device->crossing;
		out.emplace_back(t.key,t.x,t.y,t.base_height,t.slope,f.has_foundation,f.surface_base_height,f.surface_slope,f.road_bits,f.road_type,f.tram_type,f.rail_bits,f.road_connections,f.tram_connections,f.road_disallowed,f.roadworks,f.roadside,f.snow_or_desert,crossing,crossing && device->crossing_barred);
	}
	std::sort(out.begin(),out.end());return out;
}
auto RailInputs(const Snapshot::ChunkDomains &d,ChunkKey key)
{
	std::vector<std::tuple<RenderObjectKey,uint32_t,uint32_t,uint8_t,uint8_t,uint8_t,uint8_t,bool,uint8_t,uint8_t,uint8_t,uint8_t>> out;
	for(const auto &t:*d.terrain)if((t.tile_class==Snapshot::TileClass::Railway || t.tile_class==Snapshot::TileClass::Station) && t.x/16==key.x && t.y/16==key.y) {
		const auto &f=*std::ranges::find(*d.infrastructure,t.key,&Snapshot::InfrastructureRecord::key);
		if(f.rail_bits || (t.tile_class==Snapshot::TileClass::Station && f.tram_connections))out.emplace_back(t.key,t.x,t.y,t.base_height,t.slope,f.rail_bits,f.rail_type,f.has_foundation,f.surface_base_height,f.surface_slope,f.tram_connections,f.tram_type);
	}
	std::sort(out.begin(),out.end());return out;
}
auto TreeInputs(const Snapshot::ChunkDomains &d,ChunkKey key)
{
	std::vector<std::tuple<RenderObjectKey,uint32_t,uint32_t,uint8_t,uint8_t,uint8_t,uint8_t,uint8_t,bool,uint8_t,uint8_t,Snapshot::TreeGroundClass,uint8_t>> out;
	for(const auto &v:*d.vegetation)if(v.x/16==key.x && v.y/16==key.y) {
		const auto &t=*std::find_if(d.terrain->begin(),d.terrain->end(),[&](const auto &t){return t.key==v.key;});
		const auto &f=*std::find_if(d.infrastructure->begin(),d.infrastructure->end(),[&](const auto &f){return f.key==v.key;});
		out.emplace_back(v.key,v.x,v.y,v.tree_count,v.tree_type,v.growth,t.base_height,t.slope,f.has_foundation,f.surface_base_height,f.surface_slope,t.tree_ground,t.tree_density);
	}
	std::sort(out.begin(),out.end());return out;
}
auto BridgeInputs(const Snapshot::ChunkDomains &d,ChunkKey key,bool openings=false)
{
	std::vector<std::tuple<RenderObjectKey,uint32_t,uint32_t,uint8_t,uint8_t,Snapshot::RouteSpan,Snapshot::RouteSpan>> out;
	for(const auto &f:*d.infrastructure)if(f.x/16==key.x && f.y/16==key.y && (openings?f.portal.start!=UINT32_MAX && f.portal.tunnel:f.portal.start!=UINT32_MAX || f.overhead.start!=UINT32_MAX)) {
		const auto &t=*std::ranges::find(*d.terrain,f.key,&Snapshot::TerrainRecord::key);
		out.emplace_back(f.key,f.x,f.y,t.base_height,t.slope,f.portal,openings?Snapshot::RouteSpan{}:f.overhead);
	}
	std::sort(out.begin(),out.end());return out;
}
bool SameInstances(std::span<const Scene::InstanceDescriptor> a,std::span<const Scene::InstanceDescriptor> b)
{
	return a.size()==b.size() && std::equal(a.begin(),a.end(),b.begin(),[](const auto &a,const auto &b){return std::tie(a.transform,a.colour,a.company_colour,a.object_id)==std::tie(b.transform,b.colour,b.company_colour,b.object_id);});
}
std::shared_ptr<const Payload> PreparePayload(LandscapeBatchBuild data,std::shared_ptr<const Payload> previous,std::array<uint64_t,4> builds,uint64_t terrain_builds,std::vector<TerrainBuildResult> raw,const std::optional<GrassTerrainPainter> &grass)
{
	auto out=std::make_shared<Payload>();out->data=std::make_shared<const LandscapeBatchBuild>(std::move(data));out->builds=builds;out->terrain_builds=terrain_builds;
	out->raw_terrain=std::move(raw);
	for(int component=0;component<3;++component) {
		if(previous && !builds[component]) {out->geometry[component]=previous->geometry[component];out->meshes[component]=previous->meshes[component];}
		else if(component==0 && grass) {
			TerrainMesh plain,indexed;
			const auto append=[](TerrainMesh &to,const TerrainMesh &from) {const auto offset=uint32_t(to.vertices.size());to.vertices.insert(to.vertices.end(),from.vertices.begin(),from.vertices.end());for(auto index:from.indices)to.indices.push_back(offset+index);to.faces.insert(to.faces.end(),from.faces.begin(),from.faces.end());};
			for(const auto &chunk:out->data->chunks) {
				const auto input=AssembleLandscapeChunk(out->data->source,chunk.terrain.key);if(!input)throw std::runtime_error("invalid grass landscape input");
				std::vector<RenderObjectKey> admitted;for(const auto &tile:input->Terrain())if(tile.x/16==input->Key().x && tile.y/16==input->Key().y)admitted.push_back(tile.key);
				const auto parts=grass->partition?grass->partition(*input,*chunk.terrain.geometry,out->data->source->presentation->climate):Frontend::BuildGrassTerrainParts(*input,*chunk.terrain.geometry,admitted,grass->uv_rect);if(!parts)throw std::runtime_error("invalid grass landscape partition");
				append(plain,parts->plain);append(indexed,parts->indexed);
			}
			if(!plain.indices.empty()) {auto mesh=TerrainDescriptor(plain);if(!mesh)throw std::runtime_error("invalid plain grass landscape descriptor");out->meshes[0]=std::make_shared<const Scene::MeshDescriptor>(std::move(*mesh));}
			if(!indexed.indices.empty()) {auto mesh=TerrainDescriptor(indexed);if(!mesh)throw std::runtime_error("invalid indexed grass landscape descriptor");out->grass_mesh=std::make_shared<const Scene::MeshDescriptor>(std::move(*mesh));}
			out->geometry[0]=std::make_shared<const TerrainMesh>(std::move(plain));out->grass_geometry=std::make_shared<const TerrainMesh>(std::move(indexed));
		}
		else if(component==0 && out->data->chunks.size()==1) {out->geometry[0]=out->data->chunks[0].terrain.geometry;out->meshes[0]=out->data->chunks[0].terrain.descriptor;}
		else {auto mesh=MergeLandscapeTerrain(out->data->chunks,component);if(!mesh.indices.empty()) {auto descriptor=TerrainDescriptor(mesh);if(!descriptor)throw std::runtime_error("invalid landscape upload mesh");out->meshes[component]=std::make_shared<const Scene::MeshDescriptor>(std::move(*descriptor));}out->geometry[component]=std::make_shared<const TerrainMesh>(std::move(mesh));}
		if(const auto &mesh=out->meshes[component];mesh && (!previous || mesh!=previous->meshes[component]))out->bytes+=mesh->positions.size()*56+mesh->indices.size()*(Scene::GetIndexWidth(*mesh)==Scene::IndexWidth::Bits16?2:4);
	}
	if(previous && !builds[0]) {out->grass_geometry=previous->grass_geometry;out->grass_mesh=previous->grass_mesh;}
	if(const auto &mesh=out->grass_mesh;mesh && (!previous || mesh!=previous->grass_mesh))out->bytes+=mesh->positions.size()*56+mesh->indices.size()*(Scene::GetIndexWidth(*mesh)==Scene::IndexWidth::Bits16?2:4);
	if(previous && !builds[3])out->trees=previous->trees;
	else {out->trees.slots.resize(out->data->chunks.front().trees.slots.size());for(const auto &chunk:out->data->chunks)for(size_t slot=0;slot<out->trees.slots.size();++slot)out->trees.slots[slot].insert(out->trees.slots[slot].end(),chunk.trees.slots[slot].begin(),chunk.trees.slots[slot].end());}
	for(size_t slot=0;slot<out->trees.slots.size();++slot)if(!previous || !SameInstances(out->trees.slots[slot],previous->trees.slots[slot]))out->bytes+=out->trees.slots[slot].size()*sizeof(Scene::PackedInstance);return out;
}
std::shared_ptr<const Payload> BuildPayload(std::shared_ptr<const Snapshot::WorldSnapshot> root,CoverageBatch batch,std::optional<TerrainBuildTicket> ticket,std::shared_ptr<const TerrainMesh> cached,std::shared_ptr<const Payload> previous,const Scene::WorkCancellation &cancel,const TerrainPainter &paint,const std::optional<WaterPainter> &water_style,const std::optional<VegetationPainter> &vegetation,const std::optional<RoadPainter> &road_style,const std::optional<GrassTerrainPainter> &grass,bool render_trees)
{
	LandscapeBatchBuild data{batch,root->world_epoch,root->revision,root,{}};std::array<uint64_t,4> builds{};uint64_t terrain_builds=0;size_t index=0;
	std::vector<TerrainBuildResult> raw_terrain;
	for(uint32_t y=batch.origin.y;y<std::min(batch.origin.y+batch.span,(root->height+15)/16);++y)for(uint32_t x=batch.origin.x;x<std::min(batch.origin.x+batch.span,(root->width+15)/16);++x,++index) {
		const ChunkKey key{x,y};const auto input=AssembleLandscapeChunk(root,key);if(!input || cancel.Cancelled())return {};
		std::array<bool,4> same{};bool same_geometry=false;
		if(previous) {
			const auto &a=previous->data->source->chunks->at(key),&b=root->chunks->at(key);
			same_geometry=(a.terrain==b.terrain || TerrainShapes(a)==TerrainShapes(b)) && (a.infrastructure==b.infrastructure || FoundationInputs(a)==FoundationInputs(b));
			same[0]=same_geometry && BridgeInputs(a,key,true)==BridgeInputs(b,key,true) && ((a.terrain==b.terrain && previous->data->source->presentation->climate==root->presentation->climate) || TerrainMaterials(a,key,previous->data->source->presentation->climate)==TerrainMaterials(b,key,root->presentation->climate));
			if(grass && a.terrain!=b.terrain)same[0]=same[0] && GrassInputs(a,key)==GrassInputs(b,key);
			if(grass && grass->partition && (a.terrain!=b.terrain || a.infrastructure!=b.infrastructure))same[0]=same[0] && PictureInputs(a,key)==PictureInputs(b,key);
			same[1]=a.terrain==b.terrain || WaterInputs(a,key)==WaterInputs(b,key);
			if(water_style) {
				const bool same_water_source=a.terrain==b.terrain && a.structures==b.structures;
				same[1]=same_water_source || BuildWaterSurfaceInputs(*a.terrain,*a.structures)==BuildWaterSurfaceInputs(*b.terrain,*b.structures);
				if(paint)same[0]=same[0] && (same_water_source || WetTerrainInputs(a)==WetTerrainInputs(b));
			}
			same[2]=(a.terrain==b.terrain && a.infrastructure==b.infrastructure && a.devices==b.devices) || (RoadInputs(a,key)==RoadInputs(b,key) && RailInputs(a,key)==RailInputs(b,key) && BridgeInputs(a,key)==BridgeInputs(b,key) && FenceInputs(a,key)==FenceInputs(b,key));
			same[3]=!render_trees || (a.terrain==b.terrain && a.infrastructure==b.infrastructure && a.vegetation==b.vegetation) || TreeInputs(a,key)==TreeInputs(b,key);
		}
		LandscapeChunkBuild chunk;if(previous)chunk=previous->data->chunks[index];
		TerrainBuildResult raw;if(previous)raw=previous->raw_terrain[index];
		if(!same[0]) {
			if((batch.span>1 && !same_geometry) || ticket) {
				TerrainBuildTicket work;if(ticket)work=*ticket;else {work.key=key;work.width=root->width;work.height=root->height;work.world_epoch=root->world_epoch;work.revision=root->revision;work.build_id=1;work.input=root->chunks->at(key);}
				chunk.terrain=RunTerrainBuild(work,cancel);if(chunk.terrain.state!=TerrainBuildState::Ready)return {};++terrain_builds;
			} else {chunk.terrain=raw;if(cached)chunk.terrain.geometry=cached;if(!chunk.terrain.geometry)return {};chunk.terrain.key=key;chunk.terrain.world_epoch=root->world_epoch;chunk.terrain.state=TerrainBuildState::Ready;}
			raw=chunk.terrain;
			const auto painted=paint?paint(*input,*chunk.terrain.geometry,root->presentation->climate):LandscapeTerrainColours(*input,*chunk.terrain.geometry,root->presentation->climate);if(!painted)return {};
			chunk.terrain.geometry=std::make_shared<const TerrainMesh>(*painted);chunk.terrain.descriptor.reset();
			if(!painted->indices.empty()) {auto descriptor=TerrainDescriptor(*painted);if(!descriptor)return {};chunk.terrain.descriptor=std::make_shared<const Scene::MeshDescriptor>(std::move(*descriptor));}++builds[0];
		}
		if(!same[1]) {const auto water=water_style?water_style->build(*input):BuildWaterProxy(*input);if(!water)return {};chunk.water=*water;++builds[1];}
		if(!same[2]) {const auto roads=road_style?road_style->build(*input):BuildRoadProxy(*input);if(!roads)return {};chunk.roads=roads->mesh;chunk.unsupported_roads=roads->unsupported;++builds[2];}
		if(render_trees && !same[3]) {const auto trees=vegetation?vegetation->build(*input,root->presentation->climate):BuildTreeProxy(*input);if(!trees || trees->slots.size()!=(vegetation?vegetation->models.size()*4:4u))return {};chunk.trees=*trees;++builds[3];}
		data.chunks.push_back(std::move(chunk));
		raw_terrain.push_back(std::move(raw));
	}
	return cancel.Cancelled()?nullptr:PreparePayload(std::move(data),std::move(previous),builds,terrain_builds,std::move(raw_terrain),grass);
}
}
struct LandscapeScene::Impl {
	struct Entry {
		CoverageBatch batch;uint64_t serial=0,submission=0;bool pending=false;
		std::optional<Snapshot::ChunkDomains> validated; ///< Own all admitted domains; absence also covers failed proxy creation.
		std::shared_ptr<const Snapshot::WorldSnapshot> requested;
		std::optional<TerrainBuildTicket> ticket;
		std::shared_ptr<const Payload> displayed;
		std::shared_ptr<const Payload> effect_source;
		std::array<std::shared_ptr<const Scene::MeshDescriptor>,3> rendered_meshes;
		std::shared_ptr<const Scene::MeshDescriptor> rendered_grass_mesh;
		uint64_t effect_revision=UINT64_MAX;
		uint8_t bridge_mode=255;
		uint64_t tree_effect_revision=UINT64_MAX;
		std::optional<RenderObjectKey> tree_effect_target;
		uint8_t tree_mode=255;
		uint8_t tree_lod=0,rendered_tree_lod=255;
		GpuChunkRecord resources;
		std::unique_ptr<TerrainChunkPresentation> terrain;
		Entry(CoverageBatch batch,uint64_t serial,RenderObjectKey owner,Backend::IRenderBackend &backend,Scene::ResourceRetirement &retirement,size_t groups):batch(batch),serial(serial),resources(backend,retirement,owner,groups) {}
	};
	struct Job {BatchKey key;uint64_t serial=0;std::shared_ptr<const Payload> payload;};
	Backend::IRenderBackend &backend;Backend::RenderThreadGuard thread;
	TerrainPainter paint;
	std::optional<WaterPainter> water;
	std::optional<VegetationPainter> vegetation;
	std::optional<RoadPainter> roads;
	std::optional<GrassTerrainPainter> grass;
	bool render_trees;
	std::shared_ptr<const Snapshot::WorldSnapshot> root;
	std::unique_ptr<CpuChunkCache> cache;
	Scene::ResourceRetirement retirement;
	Scene::World3DWorkQueue<Job> workers;
	TerrainBuildPriority priority;
	PredictiveStreaming prefetch;
	std::unique_ptr<Scene::UploadScheduler> uploads;
	std::map<BatchKey,std::unique_ptr<Entry>> entries;
	Backend::MeshHandle tree_mesh;Backend::MaterialHandle tree_material;
	std::vector<std::array<Backend::MeshHandle,12>> forest_meshes;
	std::vector<Backend::MeshHandle> forest_owned_meshes;
	Backend::MaterialHandle transparent_tree_material;
	std::optional<Picking::HoverRenderItem> hover;
	uint64_t effect_revision=0;
	LandscapeSceneStats stats;
	uint64_t serial=0;size_t limit;bool closed=false,failed=false;
	Vec3 previous_position;std::chrono::steady_clock::time_point previous_time{};
	Impl(Backend::IRenderBackend &backend,std::shared_ptr<const Snapshot::WorldSnapshot> root,size_t limit,TerrainPainter paint,std::optional<WaterPainter> water,std::optional<VegetationPainter> vegetation,std::optional<RoadPainter> roads,std::optional<GrassTerrainPainter> grass,bool render_trees):backend(backend),paint(std::move(paint)),water(std::move(water)),vegetation(std::move(vegetation)),roads(std::move(roads)),grass(std::move(grass)),render_trees(render_trees),root(std::move(root)),cache(std::make_unique<CpuChunkCache>(this->root->width,this->root->height,limit)),retirement(*backend.Fence()),priority(limit),prefetch(limit),uploads(std::make_unique<Scene::UploadScheduler>()),limit(limit)
	{
		this->thread.Claim();this->workers.SetRevision(this->root->world_epoch);
		if(!this->render_trees)return;
		try {
			if(this->vegetation) {
				std::map<const Scene::MeshDescriptor *,Backend::MeshHandle> shared;this->forest_meshes.resize(this->vegetation->models.size());
				for(size_t model=0;model<this->vegetation->models.size();++model)for(size_t lod=0;lod<this->vegetation->models[model].size();++lod) {
					const auto *descriptor=this->vegetation->models[model][lod].get();auto at=shared.find(descriptor);
					if(at==shared.end()){const auto mesh=backend.Meshes()->Create(*descriptor,false);if(!mesh)throw std::runtime_error(mesh.GetError().Message());this->forest_owned_meshes.push_back(mesh.Value());at=shared.emplace(descriptor,mesh.Value()).first;}
					this->forest_meshes[model][lod]=at->second;
				}
			}
			else {const auto mesh=backend.Meshes()->Create(TreeProxyMesh(),false);if(!mesh)throw std::runtime_error(mesh.GetError().Message());this->tree_mesh=mesh.Value();}
			const auto material=backend.Materials()->Create(this->TreeMaterial());if(!material)throw std::runtime_error(material.GetError().Message());this->tree_material=material.Value();
		} catch(...) {if(this->tree_mesh)backend.Meshes()->Destroy(this->tree_mesh);for(auto mesh:this->forest_owned_meshes)backend.Meshes()->Destroy(mesh);throw;}
	}
	Scene::MaterialDescriptor TreeMaterial() const {return this->vegetation?this->vegetation->material:TreeProxyMaterial();}
	Scene::MaterialDescriptor RoadMaterial() const {return this->roads?this->roads->material:RoadProxyMaterial();}
	Scene::InstanceBatchKey TreeKey(const Entry &entry,size_t slot,uint8_t mode) const {
		Scene::InstanceBatchKey key;key.mesh=this->vegetation?this->forest_meshes[slot/4][entry.tree_lod]:this->tree_mesh;key.material=mode==1?this->transparent_tree_material:this->tree_material;key.layer=mode==1?Scene::RenderLayer::Transparent:Scene::RenderLayer::CutoutVegetation;key.lod=entry.tree_lod;key.cast_shadows=this->TreeMaterial().cast_shadows;key.receive_shadows=this->TreeMaterial().receive_shadows;return key;
	}
	Scene::MaterialDescriptor WaterMaterial() const { return this->water?this->water->material:WaterProxyMaterial(); }
	Scene::MaterialDescriptor GrassMaterial() const { return this->grass?this->grass->material:Scene::MaterialDescriptor{}; }
	bool ValidTerrainParts(const std::shared_ptr<const Scene::MeshDescriptor> &plain,const std::shared_ptr<const Scene::MeshDescriptor> &indexed) const {
		return (!plain || Scene::ValidateMeshDescriptor(*plain)) && (!indexed || Scene::ValidateMeshDescriptor(*indexed)) && this->backend.Materials()->Validate(TerrainMaterial()) && this->backend.Materials()->Validate(this->GrassMaterial());
	}
	/** A partial pair submission requires aborting the frame and Clear; hiding View is not GPU rollback. */
	Backend::Status SubmitTerrainParts(Entry &entry,const std::shared_ptr<const Scene::MeshDescriptor> &plain,const std::shared_ptr<const Scene::MeshDescriptor> &indexed)
	{
		using namespace Backend;
		if(!this->ValidTerrainParts(plain,indexed))return Failure(ErrorCategory::InvalidData,"invalid landscape terrain parts");
		const bool replace_plain=!entry.displayed || plain!=entry.rendered_meshes[0],replace_grass=indexed!=entry.rendered_grass_mesh;
		if(!replace_plain && !replace_grass)return Status::Ok();
		const auto revision=++entry.submission;this->failed=true;
		if(replace_plain) {const auto status=entry.resources.SetSurface(ChunkSurface::Terrain,*this->root,revision,plain,TerrainMaterial());if(!status)return status;}
		if(replace_grass) {const auto status=entry.resources.SetSurface(ChunkSurface::TerrainGrass,*this->root,revision,indexed,this->GrassMaterial());if(!status)return status;}
		this->failed=false;return Status::Ok();
	}
	Backend::Status Proxy(Entry &entry)
	{
		if(this->paint)return Backend::Status::Ok();
		if(entry.terrain)return entry.terrain->EnsureCoverage(*this->root,TerrainMaterial());
		const float x=float(entry.batch.origin.x*16),z=float(entry.batch.origin.y*16),right=float(std::min(uint64_t(this->root->width),uint64_t(entry.batch.origin.x+entry.batch.span)*16)),bottom=float(std::min(uint64_t(this->root->height),uint64_t(entry.batch.origin.y+entry.batch.span)*16));
		Scene::MeshDescriptor mesh;mesh.positions={{x,0,z},{x,0,bottom},{right,0,bottom},{right,0,z}};mesh.normals.assign(4,{0,1,0});mesh.uv0={{x,z},{x,bottom},{right,bottom},{right,z}};mesh.colours.assign(4,{.28f,.55f,.16f,1});mesh.company_mask.resize(4);mesh.indices={0,1,2,0,2,3};mesh.bounds={{x,0,z},{right,0,bottom}};
		return entry.resources.SetSurface(ChunkSurface::Terrain,*this->root,++entry.submission,std::make_shared<const Scene::MeshDescriptor>(std::move(mesh)),TerrainMaterial());
	}
	Backend::Status Install(Entry &entry,std::shared_ptr<const Payload> payload)
	{
		using namespace Backend;
		bool submitted=false;const auto previous=entry.displayed;
		if(!this->ValidTerrainParts(payload->meshes[0],payload->grass_mesh))return Failure(ErrorCategory::InvalidData,"invalid landscape terrain payload");
		if(entry.terrain) {
			const auto *record=this->cache->Find(entry.batch.origin);if(!record)return Failure(ErrorCategory::Internal,"missing detailed cache record");
			this->failed=true;const auto committed=entry.terrain->Commit(*this->root,record->terrain_input_revision,payload->meshes[0],TerrainMaterial(),payload->grass_mesh,this->GrassMaterial());if(!committed)return committed;this->failed=false;
		} else {const auto status=this->SubmitTerrainParts(entry,payload->meshes[0],payload->grass_mesh);if(!status)return status;}
		if(!previous || payload->meshes[0]!=previous->meshes[0] || payload->grass_mesh!=previous->grass_mesh) {++this->stats.component_uploads[0];submitted=true;}
		entry.rendered_meshes[0]=payload->meshes[0];entry.rendered_grass_mesh=payload->grass_mesh;
		for(size_t part=1;part<3;++part)if((!previous && payload->meshes[part]) || (previous && payload->meshes[part]!=previous->meshes[part])) {const auto status=entry.resources.SetSurface(part==1?ChunkSurface::Water:ChunkSurface::Infrastructure,*this->root,++entry.submission,payload->meshes[part],part==1?this->WaterMaterial():this->RoadMaterial());if(!status)return status;entry.rendered_meshes[part]=payload->meshes[part];++this->stats.component_uploads[part];submitted=true;}
		for(size_t slot=0;slot<payload->trees.slots.size();++slot)if(previous?!SameInstances(payload->trees.slots[slot],previous->trees.slots[slot]):!payload->trees.slots[slot].empty()) {const auto status=entry.resources.SetInstances(*this->root,++entry.submission,this->TreeKey(entry,slot,0),payload->trees.slots[slot],slot);if(!status)return status;++this->stats.component_uploads[3];submitted=true;}
		for(size_t part=0;part<4;++part)this->stats.component_builds[part]+=payload->builds[part];
		entry.displayed=std::move(payload);entry.pending=false;entry.requested.reset();entry.ticket.reset();if(submitted)++this->stats.uploads;this->stats.uploaded_bytes+=entry.displayed->bytes;return Status::Ok();
	}
	Backend::Status ApplyPresentation(Entry &entry) {
		using namespace Backend;
		if(!entry.displayed)return Status::Ok();
		const bool replaced=entry.effect_source!=entry.displayed;
		constexpr uint32_t bridges=1u<<5;const auto &bridge_prefs=*this->root->presentation;
		const uint8_t bridge_mode=!(bridge_prefs.transparency&bridges)?0:(bridge_prefs.invisibility&bridges)?2:1;
		if(replaced || entry.effect_revision!=this->effect_revision || entry.bridge_mode!=bridge_mode) {
			for(size_t part=0;part<3;++part) {
				if(!replaced && entry.effect_revision==this->effect_revision && part!=2)continue;
				auto material=part==0?TerrainMaterial():part==1?this->WaterMaterial():this->RoadMaterial();
				const auto mesh=Picking::HighlightLandscapeMesh(*entry.displayed->geometry[part],entry.displayed->meshes[part],this->hover,material);if(!mesh)return Failure(ErrorCategory::InvalidData,"invalid landscape hover mesh");
				const auto shown=part==2?Picking::PresentBridgeMesh(*entry.displayed->geometry[part],*mesh,bridge_mode):*mesh;
				if(part==2 && bridge_mode==1 && shown!=*mesh){material.mode=Scene::MaterialMode::Transparent;material.cast_shadows=false;}
				if(part==0) {
					const auto grass_mesh=entry.displayed->grass_geometry?Picking::HighlightLandscapeMesh(*entry.displayed->grass_geometry,entry.displayed->grass_mesh,this->hover,this->GrassMaterial()):std::optional<std::shared_ptr<const Scene::MeshDescriptor>>(nullptr);
					if(!grass_mesh)return Failure(ErrorCategory::InvalidData,"invalid grass landscape hover mesh");
					if(shown==entry.rendered_meshes[0] && *grass_mesh==entry.rendered_grass_mesh)continue;
					if(!this->ValidTerrainParts(shown,*grass_mesh))return Failure(ErrorCategory::InvalidData,"invalid landscape hover parts");
					if(entry.terrain) {this->failed=true;const auto status=entry.terrain->SetPresentationMeshes(*this->root,shown,*grass_mesh);if(!status)return status;this->failed=false;}
					else {const auto status=this->SubmitTerrainParts(entry,shown,*grass_mesh);if(!status)return status;}
					entry.rendered_meshes[0]=shown;entry.rendered_grass_mesh=*grass_mesh;++this->stats.presentation_uploads;continue;
				}
				if(shown==entry.rendered_meshes[part])continue;
				const auto status=entry.resources.SetSurface(part==1?ChunkSurface::Water:ChunkSurface::Infrastructure,*this->root,++entry.submission,shown,material);if(!status)return status;
				entry.rendered_meshes[part]=shown;++this->stats.presentation_uploads;
			}
			entry.effect_revision=this->effect_revision;
			entry.bridge_mode=bridge_mode;
		}
		constexpr uint32_t trees=1u<<1;const auto &prefs=*this->root->presentation;
		const uint8_t mode=!(prefs.transparency&trees)?0:(prefs.invisibility&trees)?2:1;
		// Install has just uploaded the trees that changed, in the ordinary look.
		const bool tree_presentation_changed=(replaced && mode!=0) || entry.tree_mode!=mode || entry.rendered_tree_lod!=entry.tree_lod;
		if(this->render_trees && (replaced || tree_presentation_changed || entry.tree_effect_revision!=this->effect_revision)) {
			if(mode==1 && !this->transparent_tree_material) {auto material=this->TreeMaterial();material.mode=Scene::MaterialMode::Transparent;material.base_colour[3]=.35f;const auto created=this->backend.Materials()->Create(material);if(!created)return created.GetError();this->transparent_tree_material=created.Value();}
			for(size_t slot=0;slot<entry.displayed->trees.slots.size();++slot) {
				const auto &data=entry.displayed->trees.slots[slot];
				const auto matches=[&](RenderObjectKey key) {return (this->hover && key==this->hover->target) || (entry.tree_effect_target && key==*entry.tree_effect_target);};
				if(!tree_presentation_changed && std::none_of(data.begin(),data.end(),[&](auto &instance){return matches(instance.object_id);}))continue;
				auto tinted=data;
				if(this->hover)for(auto &instance:tinted)if(instance.object_id==this->hover->target)for(size_t c=0;c<3;++c)instance.colour[c]=instance.colour[c]*.65f+this->hover->tint[c]*.35f;
				const auto status=entry.resources.SetInstances(*this->root,++entry.submission,this->TreeKey(entry,slot,mode),mode==2?std::span<const Scene::InstanceDescriptor>{}:std::span<const Scene::InstanceDescriptor>(tinted),slot);if(!status)return status;++this->stats.presentation_uploads;
			}
			entry.tree_mode=mode;entry.rendered_tree_lod=entry.tree_lod;
			entry.tree_effect_revision=this->effect_revision;entry.tree_effect_target=this->hover?std::optional(this->hover->target):std::nullopt;
		}
		entry.effect_source=entry.displayed;return Status::Ok();
	}
	Backend::Status Prepare(std::shared_ptr<const Snapshot::WorldSnapshot> next,const CameraMatrices &camera)
	{
		using namespace Backend;
		const auto admitted=this->thread.Admit("landscape frame");if(!admitted)return admitted;
		if(this->closed || this->failed || this->backend.State()!=LifecycleState::Ready)return Failure(ErrorCategory::Internal,"landscape frame requires Ready scope");
		if(!next || next->schema_version!=Snapshot::SchemaVersion || !next->revision || next->revision<this->root->revision || next->world_epoch!=this->root->world_epoch || next->width!=this->root->width || next->height!=this->root->height || !next->chunks || !next->presentation)return Failure(ErrorCategory::InvalidData,"landscape source/world rejected");
		if(this->grass && (!MatchesGrassSource(*next,*this->grass) || !this->backend.Materials()->Validate(this->grass->material)))return Failure(ErrorCategory::InvalidData,"landscape grass source/material rejected");
		auto visible=SelectVisibleChunks(camera,ClipDepth::ZeroToOne,next->width,next->height,0,World3D::Coordinate::MAX_WORLD_HEIGHT);if(!visible)return Failure(ErrorCategory::InvalidData,"landscape camera rejected");
		const auto now=std::chrono::steady_clock::now();const double seconds=this->previous_time.time_since_epoch().count()?std::max(1e-6,std::chrono::duration<double>(now-this->previous_time).count()):0;
		const Vec3 velocity=seconds?Vec3{float((camera.position.x-this->previous_position.x)/seconds),0,float((camera.position.z-this->previous_position.z)/seconds)}:Vec3{};
		this->previous_time=now;this->previous_position=camera.position;this->stats.mandatory_chunks=visible->size();
		if(const auto leading=this->prefetch.Update(*visible,camera.position,velocity,seconds,next->width,next->height))visible->push_back({*leading,false,INFINITY});
		if(!visible->empty() && !std::isfinite(visible->back().distance_squared))visible->back().distance_squared=double(next->width)*next->width+double(next->height)*next->height+camera.position.y*camera.position.y;
		const auto batches=SelectCoverageBatches(*visible,next->width,next->height,this->limit);if(!batches)return Failure(ErrorCategory::InvalidData,"landscape coverage rejected");this->root=std::move(next);
		std::set<BatchKey> desired;for(const auto &batch:*batches)desired.insert(Key(batch));
		for(auto it=this->entries.begin();it!=this->entries.end();) {
			if(desired.contains(it->first)) {++it;continue;}
			auto &entry=*it->second;if(entry.ticket)CancelTerrainBuild(*this->cache,*entry.ticket);if(entry.terrain) {const auto status=entry.terrain->Clear();if(!status)return status;}
			const auto status=entry.resources.Clear();if(!status)return status;this->priority.Remove(entry.batch.origin);it=this->entries.erase(it);
		}
		for(const auto &batch:*batches) {
			const auto domains=this->root->chunks->find(batch.origin);if(domains==this->root->chunks->end())return Failure(ErrorCategory::InvalidData,"landscape chunk input rejected");
			const auto found=this->entries.find(Key(batch));std::optional<LandscapeChunkInput> input;
			if(found==this->entries.end() || !found->second->validated || *found->second->validated!=domains->second) {
				++this->stats.chunk_validations;input=AssembleLandscapeChunk(this->root,batch.origin);if(!input)return Failure(ErrorCategory::InvalidData,"landscape chunk input rejected");
			}
			if(batch.span==1 && !this->cache->Observe(batch.origin,this->root->chunks->at(batch.origin)))return Failure(ErrorCategory::Unsupported,"protected landscape cache full");
			auto &pointer=this->entries[Key(batch)];if(!pointer) {pointer=std::make_unique<Entry>(batch,++this->serial,input->Owner(),this->backend,this->retirement,this->vegetation?this->vegetation->models.size()*4:4);if(batch.span==1)pointer->terrain=std::make_unique<TerrainChunkPresentation>(*this->cache,batch.origin,this->backend,this->retirement,this->root->world_epoch,input->Owner());const auto status=this->Proxy(*pointer);if(!status)return status;}
			if(input)pointer->validated=domains->second;
			auto &entry=*pointer;if(this->vegetation){const auto core=BuildChunkBounds(batch.origin,this->root->width,this->root->height)->core;const double distance=std::hypot(camera.position.x-(core.x0+core.x1)*.5,camera.position.y,camera.position.z-(core.y0+core.y1)*.5);entry.tree_lod=Frontend::VegetationModelIndex(this->root->presentation->voxel_detail,distance<48?0:distance<96?1:2);}if(entry.terrain) {const auto status=entry.terrain->SetPresence(true,true,false);if(!status)return status;const auto observed=entry.terrain->Observe(*this->root);if(!observed)return observed;}
			if(entry.pending && entry.requested && !SameSource(*entry.requested,*this->root,batch)) {if(entry.ticket)CancelTerrainBuild(*this->cache,*entry.ticket);entry.ticket.reset();entry.pending=false;entry.requested.reset();entry.serial=++this->serial;}
			if(entry.pending || (entry.displayed && SameSource(*entry.displayed->data->source,*this->root,batch)))continue;
			double distance=INFINITY;bool in_frustum=false;for(const auto &v:*visible)if(Contains(batch,v.key)) {distance=std::min(distance,v.distance_squared);in_frustum|=v.in_frustum;}
			const auto camera_chunk=ChunkKey{uint32_t(std::max(0.0f,camera.position.x)/16),uint32_t(std::max(0.0f,camera.position.z)/16)};
			const bool under_camera=camera.position.x>=0 && camera.position.z>=0 && camera.position.x<this->root->width && camera.position.z<this->root->height && Contains(batch,camera_chunk);
			this->priority.Upsert({batch.origin,entry.serial,under_camera?TerrainJobBand::UnderCamera:(in_frustum?TerrainJobBand::Visible:TerrainJobBand::Margin),distance,bool(entry.displayed)});
		}
		for(;;) {
			const auto queue=this->workers.Statistics();if(queue.pending+queue.active+queue.ready>=this->workers.Workers())break;
			const auto request=this->priority.Take();if(!request)break;
			const auto found=std::find_if(this->entries.begin(),this->entries.end(),[&](const auto &pair){return pair.second->batch.origin==request->key && pair.second->serial==request->revision;});if(found==this->entries.end() || found->second->pending)continue;
			auto &entry=*found->second;std::optional<TerrainBuildTicket> ticket;std::shared_ptr<const TerrainMesh> cached;
			if(entry.terrain) {const auto *record=this->cache->Find(entry.batch.origin);if(record->NeedsTerrainBuild()) {ticket=StartTerrainBuild(*this->cache,*this->root,entry.batch.origin);if(!ticket)continue;} else cached=record->terrain_cpu;}
			const auto address=entry.batch;const auto source=this->root;const auto id=entry.serial;const auto previous=entry.displayed;const auto submitted=this->workers.Submit(source->world_epoch,[source,address,id,ticket,cached,previous,paint=this->paint,water=this->water,vegetation=this->vegetation,roads=this->roads,grass=this->grass,render_trees=this->render_trees](const Scene::WorkCancellation &cancel) {
				return Job{Key(address),id,BuildPayload(source,address,ticket,cached,previous,cancel,paint,water,vegetation,roads,grass,render_trees)};
			});
			if(!submitted) {if(ticket)CancelTerrainBuild(*this->cache,*ticket);break;}entry.pending=true;entry.requested=source;entry.ticket=std::move(ticket);
		}
		this->stats.source_revision=this->root->revision;return Status::Ok();
	}
	Backend::Status Commit()
	{
		using namespace Backend;
		const auto admitted=this->thread.Admit("landscape commit");if(!admitted)return admitted;
		if(this->closed || this->failed || this->backend.State()!=LifecycleState::Ready)return Failure(ErrorCategory::Internal,"landscape commit requires Ready scope");
		while(auto work=this->workers.TryPop()) {
			if(work->error)return Failure(ErrorCategory::Internal,"landscape worker threw");if(!work->value)continue;auto result=std::move(*work->value);const auto found=this->entries.find(result.key);
			if(found==this->entries.end() || found->second->serial!=result.serial) {++this->stats.rejected_results;continue;}
			auto &entry=*found->second;if(!result.payload)return Failure(ErrorCategory::InvalidData,"landscape worker rejected component data");
			if(!SameSource(*result.payload->data->source,*this->root,entry.batch)) {if(entry.ticket)CancelTerrainBuild(*this->cache,*entry.ticket);entry.ticket.reset();entry.pending=false;entry.requested.reset();++this->stats.rejected_results;continue;}
			if(entry.ticket) {
				// Cache uncut CPU source, but retain the styled descriptor/empty-state
				// contract used by TerrainChunkPresentation (e.g. authored water beds).
				auto cache_result=result.payload->data->chunks[0].terrain;cache_result.geometry=result.payload->raw_terrain[0].geometry;
				if(!ApplyTerrainBuild(*this->cache,this->root->world_epoch,cache_result))return Failure(ErrorCategory::InvalidData,"landscape terrain result stale");
			}
			this->stats.terrain_builds+=result.payload->terrain_builds;
			const auto bytes=result.payload->bytes;const auto status=this->uploads->Enqueue({bytes,true,[this,key=result.key,id=result.serial,payload=result.payload] {
				const auto at=this->entries.find(key);if(at==this->entries.end() || at->second->serial!=id || !SameSource(*payload->data->source,*this->root,at->second->batch)) {++this->stats.rejected_results;return Status::Ok();}return this->Install(*at->second,payload);
			}});if(!status)return status;
		}
		const auto uploaded=this->uploads->Pump();if(!uploaded)return uploaded.GetError();this->stats.frame_uploaded_bytes=uploaded.Value().bytes;
		for(auto &[key,entry]:this->entries) {const auto status=this->ApplyPresentation(*entry);if(!status)return status;}
		const auto retired=this->retirement.Collect();if(!retired)return retired.GetError();this->stats.source_revision=this->root->revision;return Status::Ok();
	}
	Backend::Status Clear()
	{
		const auto admitted=this->thread.Admit("clear landscape");if(!admitted)return admitted;if(this->closed)return Backend::Status::Ok();this->workers.Shutdown();this->uploads.reset();
		for(auto &[key,entry]:this->entries) {if(entry->terrain) {const auto status=entry->terrain->Clear();if(!status)return status;}const auto status=entry->resources.Clear();if(!status)return status;}
		this->entries.clear();const auto drained=this->retirement.DrainIdle();if(!drained)return drained.GetError();
		if(this->transparent_tree_material) {const auto status=this->backend.Materials()->Destroy(this->transparent_tree_material);if(!status)return status;this->transparent_tree_material={};}
		if(this->tree_material) {const auto status=this->backend.Materials()->Destroy(this->tree_material);if(!status)return status;this->tree_material={};}if(this->tree_mesh) {const auto status=this->backend.Meshes()->Destroy(this->tree_mesh);if(!status)return status;this->tree_mesh={};}
		while(!this->forest_owned_meshes.empty()){const auto status=this->backend.Meshes()->Destroy(this->forest_owned_meshes.back());if(!status)return status;this->forest_owned_meshes.pop_back();}this->forest_meshes={};
		this->cache.reset();this->root.reset();this->closed=true;return Backend::Status::Ok();
	}
};
LandscapeScene::LandscapeScene(Backend::IRenderBackend &backend,std::shared_ptr<const Snapshot::WorldSnapshot> root,size_t limit,TerrainPainter paint,std::optional<WaterPainter> water,std::optional<VegetationPainter> vegetation,std::optional<RoadPainter> roads,std::optional<GrassTerrainPainter> grass,bool render_trees)
{
	if(backend.State()!=Backend::LifecycleState::Ready || !backend.Meshes() || !backend.Materials() || !backend.Instances() || !backend.Objects() || !backend.Fence() || !root || !root->world_epoch || !root->revision || !root->chunks || !root->presentation)throw std::invalid_argument("landscape needs Ready backend and owned world");
	if(water && (!water->build || !Scene::ValidateMaterialDescriptor(water->material)))throw std::invalid_argument("invalid landscape water appearance");
	if(roads && (!roads->build || !Scene::ValidateMaterialDescriptor(roads->material) || (roads->material.mode!=Scene::MaterialMode::Opaque && roads->material.mode!=Scene::MaterialMode::Emissive)))throw std::invalid_argument("invalid landscape road appearance");
	if(vegetation){if(!vegetation->build || !Scene::ValidateMaterialDescriptor(vegetation->material))throw std::invalid_argument("invalid landscape vegetation appearance");for(const auto &model:vegetation->models)for(const auto &lod:model)if(!lod || !Scene::ValidateMeshDescriptor(*lod))throw std::invalid_argument("invalid landscape vegetation model");}
	if(grass) {
		if(!MatchesGrassSource(*root,*grass) || !grass->material.texture || !grass->material.palette_texture || !backend.Materials()->Validate(grass->material))throw std::invalid_argument("invalid landscape grass source/material");
		for(float uv:grass->uv_rect)if(!std::isfinite(uv) || uv<0 || uv>1)throw std::invalid_argument("invalid landscape grass atlas region");
		if(grass->uv_rect[0]>=grass->uv_rect[2] || grass->uv_rect[1]>=grass->uv_rect[3])throw std::invalid_argument("invalid landscape grass atlas region");
		grass->source=root->grass_source;
	}
	this->impl=std::make_unique<Impl>(backend,std::move(root),limit,std::move(paint),std::move(water),std::move(vegetation),std::move(roads),std::move(grass),render_trees);
}
std::array<Backend::MaterialHandle,2> LandscapeScene::TreeMaterials() const {return {this->impl->tree_material,this->impl->transparent_tree_material};}
LandscapeScene::~LandscapeScene() {this->Clear();}
Backend::Status LandscapeScene::Update(std::shared_ptr<const Snapshot::WorldSnapshot> root,const CameraMatrices &camera) {const auto prepared=this->Prepare(std::move(root),camera);return prepared?this->Commit():prepared;}
Backend::Status LandscapeScene::UpdateEdits(std::shared_ptr<const Snapshot::WorldSnapshot> root,const CameraMatrices &camera)
{
	auto status=this->Update(root,camera); if(!status)return status;
	std::vector<BatchKey> dirty;
	for(const auto &[key,entry]:this->impl->entries) if(entry->displayed && !SameSource(*entry->displayed->data->source,*root,entry->batch))dirty.push_back(key);
	const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
	for(;;) {
		bool pending=false;
		for(const auto &key:dirty) {
			const auto entry=this->impl->entries.find(key);
			if(entry!=this->impl->entries.end() && entry->second->displayed && !SameSource(*entry->second->displayed->data->source,*root,entry->second->batch)) {pending=true;break;}
		}
		if(!pending)return Backend::Status::Ok();
		if(std::chrono::steady_clock::now()>=deadline)return Backend::Failure(Backend::ErrorCategory::Internal,"live landscape edit did not reach displayed batches");
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
		status=this->Update(root,camera); if(!status)return status;
	}
}
Backend::Status LandscapeScene::Prepare(std::shared_ptr<const Snapshot::WorldSnapshot> root,const CameraMatrices &camera) {return this->impl->Prepare(std::move(root),camera);}
Backend::Status LandscapeScene::Commit() {return this->impl->Commit();}
Backend::Status LandscapeScene::SetHover(const std::optional<Picking::HoverRenderItem> &effect) {
	const auto admitted=this->impl->thread.Admit("landscape hover");if(!admitted)return admitted;
	if(this->impl->closed || this->impl->failed)return Backend::Failure(Backend::ErrorCategory::Internal,"landscape hover requires live scope");
	if(effect && !Picking::ApplyHoverTint(*effect,effect->target,TerrainMaterial()))return Backend::Failure(Backend::ErrorCategory::InvalidData,"invalid landscape hover");
	const auto &old=this->impl->hover;if(bool(old)==bool(effect) && (!old || std::tie(old->target,old->layer,old->tint,old->surface_layer)==std::tie(effect->target,effect->layer,effect->tint,effect->surface_layer)))return Backend::Status::Ok();
	this->impl->hover=effect;++this->impl->effect_revision;return Backend::Status::Ok();
}
Backend::Status LandscapeScene::Clear() {return this->impl?this->impl->Clear():Backend::Status::Ok();}
LandscapeSceneStats LandscapeScene::Statistics() const
{
	if(!this->impl->thread.Admit("landscape statistics"))return {};auto stats=this->impl->stats;if(this->impl->closed)return stats;stats.render_batches=this->impl->entries.size();stats.detailed_resident=this->impl->cache->Size();const auto queue=this->impl->workers.Statistics();stats.pending_jobs=queue.pending+queue.active+queue.ready+this->impl->uploads->Backlog();stats.ready_batches=stats.proxy_batches=stats.tree_instances=stats.water_faces=stats.road_faces=0;
	for(const auto &[key,entry]:this->impl->entries) {if(entry->displayed) {++stats.ready_batches;stats.tree_instances+=entry->tree_mode==2?0:entry->displayed->trees.Count();stats.water_faces+=entry->displayed->geometry[1]->faces.size();stats.road_faces+=entry->displayed->geometry[2]->faces.size();}else ++stats.proxy_batches;}return stats;
}
std::vector<LandscapeBatchView> LandscapeScene::View() const
{
	std::vector<LandscapeBatchView> out;if(!this->impl->thread.Admit("landscape view") || this->impl->closed || this->impl->failed)return out;
	for(const auto &[key,entry]:this->impl->entries) {
		LandscapeBatchView view;view.batch=entry->batch;view.ready=bool(entry->displayed);view.tree_lod=entry->tree_lod;
		if(entry->displayed) {view.data=entry->displayed->data;view.geometry=entry->displayed->geometry;view.meshes=entry->rendered_meshes;view.grass_geometry=entry->displayed->grass_geometry;view.grass_mesh=entry->rendered_grass_mesh;view.tree_batches.resize(entry->displayed->trees.slots.size());for(size_t slot=0;slot<entry->displayed->trees.slots.size();++slot)if(!entry->displayed->trees.slots[slot].empty())view.tree_batches[slot]=entry->resources.InstanceFor(entry->displayed->trees.slots[slot][0].object_id,slot);}
		if(entry->terrain) {const auto terrain=entry->terrain->View();view.gpu[0]=terrain.gpu;view.grass_gpu=terrain.grass_gpu;}
		else {view.gpu[0]=entry->resources.Surface(ChunkSurface::Terrain);view.grass_gpu=entry->resources.Surface(ChunkSurface::TerrainGrass);}
		view.gpu[1]=entry->resources.Surface(ChunkSurface::Water);view.gpu[2]=entry->resources.Surface(ChunkSurface::Infrastructure);out.push_back(std::move(view));
	}return out;
}
}
