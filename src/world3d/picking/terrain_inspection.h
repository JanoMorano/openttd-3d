/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_TERRAIN_INSPECTION_H
#define WORLD3D_PICKING_TERRAIN_INSPECTION_H
#include "terrain_picker.h"
#include "instanced_picker.h"
#include "selection_controller.h"
#include "../backend/screen_ray.h"
#include "../snapshot/snapshot_builder.h"
#include "../scene/indexed_coverage.h"
#include <utility>
namespace World3D::Picking {
struct InspectionFacet {
	RenderObjectKey key;PickLayer layer;PickTile tile;std::array<Vec3,3> positions;
	RenderObjectKey render_key{};
	std::array<std::array<float,2>,3> uv0{};
	std::shared_ptr<const Scene::IndexedCoverage> coverage={};
};
struct IndexedTerrainMesh {
	std::shared_ptr<const Landscape::TerrainMesh> mesh;
	std::shared_ptr<const Scene::IndexedCoverage> coverage;
};
struct TerrainInspectionFrame {
	std::shared_ptr<const Snapshot::WorldSnapshot> source;
	std::vector<std::shared_ptr<const Landscape::TerrainMesh>> meshes;
	CameraMatrices camera;
	Backend::SurfaceExtent extent;
	Backend::OverlayRect viewport;
	uint64_t generation=0;
	bool exact_objects=false;
	std::vector<InspectionFacet> object_facets;
	std::shared_ptr<const std::vector<InspectionFacet>> shared_object_facets; ///< Immutable scene capture; avoids copying unchanged triangles each frame.
	std::vector<IndexedTerrainMesh> indexed_terrain;
	std::vector<std::shared_ptr<const InstancedPicker>> instanced; ///< Trees; picked like ground on their tile.
	std::span<const InspectionFacet> ObjectFacets() const { return this->shared_object_facets?std::span<const InspectionFacet>(*this->shared_object_facets):std::span<const InspectionFacet>(this->object_facets); }
};
/** Last successfully presented terrain,never an unpresented worker result. */
class TerrainInspection {
	TerrainInspectionFrame frame;
	struct IndexedMesh {std::shared_ptr<const Landscape::TerrainMesh> mesh;std::optional<TerrainPicker> picker;std::shared_ptr<const Scene::IndexedCoverage> coverage;};
	std::vector<IndexedMesh> indices;
	bool valid=true;
	SelectionController selection{1};
	std::optional<PickBound> RouteBound(PickBound bound,bool keep_unseen) const {
		const auto &source=this->frame.source;if(!source || !source->chunks || bound.key.category!=RenderObjectCategory::Tile || bound.key.authoritative_id>=uint64_t(source->width)*source->height)return {};
		const auto id=bound.key.authoritative_id;const auto chunk=source->chunks->find({id%source->width/16,id/source->width/16});if(chunk==source->chunks->end() || !chunk->second.infrastructure)return {};
		const auto &records=*chunk->second.infrastructure;const auto root=std::ranges::find(records,bound.key,&Snapshot::InfrastructureRecord::key);
		if(root==records.end() || root->portal.start==UINT32_MAX || std::min(root->portal.start,root->portal.end)!=id)return {};
		bool found=false;
		for(const auto &entry:this->indices)if(entry.picker)for(size_t face=0;face<entry.mesh->faces.size();++face)if(entry.mesh->faces[face].owner==bound.key && entry.mesh->faces[face].role!=Landscape::SurfaceRole::Ground)for(unsigned c=0;c<3;++c) {
			const auto p=entry.mesh->vertices[entry.mesh->indices[3*face+c]].position;
			if(!found){bound.bounds={p,p};found=true;}else {bound.bounds.min={std::min(bound.bounds.min.x,p.x),std::min(bound.bounds.min.y,p.y),std::min(bound.bounds.min.z,p.z)};bound.bounds.max={std::max(bound.bounds.max.x,p.x),std::max(bound.bounds.max.y,p.y),std::max(bound.bounds.max.z,p.z)};}
		}
		return found || keep_unseen?std::optional(bound):std::nullopt;
	}
public:
	std::optional<PickResult> Pick(Backend::DrawablePoint point,const Backend::SurfaceExtent &extent,uint32_t canvas_width,uint32_t canvas_height,uint64_t generation,
		const std::shared_ptr<const Snapshot::WorldSnapshot> &current,Backend::PointerRoute route,bool blocked,std::span<const PickBound> objects,bool under=false) const {
		if(!this->valid || blocked || route.consumer!=Backend::PointerConsumer::World)return {};
		const auto &f=this->frame;
		if(!current || !f.source || !f.source->world_epoch || current->world_epoch!=f.source->world_epoch ||
			current->width!=f.source->width || current->height!=f.source->height || !current->chunks ||
			!generation || generation!=f.generation || extent!=f.extent)return {};
		if(!f.indexed_terrain.empty() && (!current->indexed_source_epoch || current->indexed_source_epoch!=f.source->indexed_source_epoch))return {};
		const auto canvas=Backend::GuiCanvasCoordinates(extent,canvas_width,canvas_height);
		if(!canvas || f.viewport.IsEmpty())return {};
		const auto logical=Backend::ToLogical(point,*canvas);
		if(logical.x<f.viewport.left || logical.y<f.viewport.top || logical.x>=f.viewport.left+f.viewport.width || logical.y>=f.viewport.top+f.viewport.height)return {};
		const auto device=Backend::ToDrawableRect(f.viewport,extent);
		const Backend::SurfaceExtent local{uint32_t(f.viewport.width),uint32_t(f.viewport.height),uint32_t(device.width),uint32_t(device.height)};
		const auto ray=ScreenPointToRay(f.camera,{logical.x-f.viewport.left,logical.y-f.viewport.top},local);if(!ray)return {};
		std::vector<PickCandidate> candidates;
		for(const auto &entry:this->indices)if(entry.picker) {auto hits=entry.picker->Candidates(*ray,route,f.source->presentation.get(),under,entry.coverage.get());candidates.insert(candidates.end(),hits.begin(),hits.end());}
		for(const auto &group:f.instanced){const auto hits=group->Candidates(*ray,route);candidates.insert(candidates.end(),hits.begin(),hits.end());}
		if(f.exact_objects) {
			for(const auto &facet:f.ObjectFacets()) {
				const auto hit=RayTriangle(*ray,facet.positions[0],facet.positions[1],facet.positions[2]);if(!hit)continue;
				const auto owner=facet.render_key.IsValid()?facet.render_key:facet.key;
				if(std::none_of(objects.begin(),objects.end(),[&](const auto &object){return object.key==facet.key && (object.render_key.IsValid()?object.render_key:object.key)==owner && object.visible && object.interactive;}))continue;
				if(facet.coverage) {
					std::array<float,2> uv{};
					for(unsigned axis=0;axis<2;++axis)uv[axis]=float(hit->barycentric[0]*facet.uv0[0][axis]+hit->barycentric[1]*facet.uv0[1][axis]+hit->barycentric[2]*facet.uv0[2][axis]);
					const auto visible=Scene::IndexedCoverageVisible(*facet.coverage,uv);if(!visible || !visible.Value())continue;
				}
				candidates.push_back({{facet.key,facet.layer,hit->distance,hit->point,hit->normal,facet.tile},true});
			}
		} else for(const auto &object:objects)if(auto hit=CastPickBound(*ray,object))candidates.push_back(*hit);
		std::erase_if(candidates,[&](const auto &candidate) {
			const auto p=candidate.hit.point;
			const std::array<double,4> point{p.x,p.y,p.z,1};
			std::array<double,4> view{},clip{};
			for(size_t r=0;r<4;++r)for(size_t c=0;c<4;++c)view[r]+=f.camera.view.values[c*4+r]*point[c];
			for(size_t r=0;r<4;++r)for(size_t c=0;c<4;++c)clip[r]+=f.camera.projection.values[c*4+r]*view[c];
			return clip[3]<=0 || clip[2]<0 || clip[2]>clip[3] || std::abs(clip[0])>clip[3] || std::abs(clip[1])>clip[3];
		});
		return SelectPick(candidates,route);
	}
	bool SelectPresentedBound(uint64_t epoch,const PickResult &hit,const PickBound &bound) {
		return this->selection.Select(epoch,hit,[&](RenderObjectKey key)->std::optional<PickBound>{return key==bound.key?std::optional(bound):std::nullopt;});
	}
	bool SelectRoute(uint64_t epoch,const PickResult &hit) {
		if(!hit.route_surface)return false;
		return this->selection.Select(epoch,hit,[&](RenderObjectKey)->std::optional<PickBound>{PickBound bound{hit.key,hit.layer,{hit.point,hit.point},hit.tile};bound.route_surface=true;return this->RouteBound(bound,false);});
	}
	void Present(TerrainInspectionFrame next) {
		this->valid=true;
		if(!next.source || !this->frame.source || next.source->world_epoch!=this->frame.source->world_epoch) {
			this->selection.Reset(next.source && next.source->world_epoch?next.source->world_epoch:1);
		}
		std::vector<IndexedMesh> prepared;prepared.reserve(next.meshes.size()+next.indexed_terrain.size());
		const auto append=[&](const auto &mesh,std::shared_ptr<const Scene::IndexedCoverage> coverage) {
			const auto old=std::find_if(this->indices.begin(),this->indices.end(),[&](const auto &entry){return entry.mesh==mesh;});
			if(old!=this->indices.end())prepared.push_back(std::move(*old));
			else prepared.push_back({mesh,TerrainPicker::Build(mesh),{}});
			prepared.back().coverage=std::move(coverage);
		};
		for(const auto &mesh:next.meshes)append(mesh,nullptr);
		for(const auto &part:next.indexed_terrain) {
			if(!next.source || !part.coverage || !next.source->indexed_source_epoch || part.coverage->lut.source_epoch!=next.source->indexed_source_epoch || !Scene::SampleIndexedAlpha(*part.coverage,{0,0}))this->valid=false;
			append(part.mesh,part.coverage);if(!prepared.back().picker)this->valid=false;
		}
		this->indices=std::move(prepared);
		this->frame=std::move(next);
		const auto selected=this->selection.Current();if(selected && selected->route_surface)this->selection.Refresh(this->frame.source?this->frame.source->world_epoch:1,[&](RenderObjectKey){return this->RouteBound(*selected,true);});
	}
	std::optional<PickTile> Click(Backend::DrawablePoint point,const Backend::SurfaceExtent &extent,uint32_t canvas_width,uint32_t canvas_height,uint64_t generation,
		const std::shared_ptr<const Snapshot::WorldSnapshot> &current,Backend::PointerRoute route,bool blocked,bool under=false) {
		if(blocked || route.consumer!=Backend::PointerConsumer::World)return {};
		const auto hit=this->Pick(point,extent,canvas_width,canvas_height,generation,current,route,false,{},under);
		if(!hit) {this->selection.Clear();return {};}
		const auto resolve=[&](RenderObjectKey key)->std::optional<PickBound> {
			if(!hit || hit->tile.x>=current->width || hit->tile.y>=current->height || key.category!=RenderObjectCategory::Tile ||
				uint64_t(hit->tile.y)*current->width+hit->tile.x!=key.authoritative_id)return {};
			const auto chunk=current->chunks->find({hit->tile.x/16,hit->tile.y/16});
			if(chunk==current->chunks->end() || !chunk->second.terrain)return {};
			const auto &tiles=*chunk->second.terrain;
			if(std::none_of(tiles.begin(),tiles.end(),[&](const auto &tile){return tile.key==key && tile.x==hit->tile.x && tile.y==hit->tile.y && tile.tile_class!=Snapshot::TileClass::Void;}))return {};
			PickBound bound{key,hit->layer,{hit->point,hit->point},hit->tile};
			for(const auto &entry:this->indices)if(entry.picker)for(size_t face=0;face<entry.mesh->faces.size();++face)if(entry.mesh->faces[face].owner==key && (entry.mesh->faces[face].role==Landscape::SurfaceRole::Ground)==(hit->layer==PickLayer::Terrain)) {
				const auto &mesh=entry.mesh;
				for(unsigned j=0;j<3;++j) {const auto p=mesh->vertices[mesh->indices[face*3+j]].position;
					bound.bounds.min={std::min(bound.bounds.min.x,p.x),std::min(bound.bounds.min.y,p.y),std::min(bound.bounds.min.z,p.z)};
					bound.bounds.max={std::max(bound.bounds.max.x,p.x),std::max(bound.bounds.max.y,p.y),std::max(bound.bounds.max.z,p.z)};
				}
			}
			if(hit->layer==PickLayer::Terrain)for(const auto &group:this->frame.instanced)group->Extend(key,bound.bounds);
			return bound;
		};
		if(!this->selection.Select(current->world_epoch,hit,resolve))return {};
		return this->selection.Current()->tile;
	}
	const std::optional<PickBound> &Selected() const {return this->selection.Current();}
	const TerrainInspectionFrame &Frame() const {return this->frame;}
	template<typename Resolve> bool SelectKey(uint64_t epoch,RenderObjectKey key,Resolve &&resolve) {return this->selection.SelectKey(epoch,key,std::forward<Resolve>(resolve));}
	void ClearSelection() {this->selection.Clear();}
	template<typename Resolve> bool RefreshSelection(uint64_t epoch,Resolve &&resolve) {return this->selection.Refresh(epoch,std::forward<Resolve>(resolve));}
};
}
#endif
