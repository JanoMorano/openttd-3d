/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_PICKING_INSPECTION_PROXY_SCENE_H
#define WORLD3D_PICKING_INSPECTION_PROXY_SCENE_H
#include "pick_bounds.h"
#include "pick_visibility.h"
#include "hover_highlight.h"
#include "terrain_inspection.h"
#include "../scene/diagnostic_proxy.h"
#include "../scene/scene_registry.h"
#include "../scene/compact_owned_mesh.h"
#include "../coordinate.h"
#include "../frontend/station_presenter.h"
#include "../frontend/road_facility_presenter.h"
#include "../frontend/water_air_facility_presenter.h"
#include "../frontend/town_presenter.h"
#include "../frontend/industry_presenter.h"
#include "../frontend/object_presenter.h"
#include "../frontend/catalog_presenter.h"
#include "../frontend/vehicle_presenter.h"
#include "../frontend/scenery_presenter.h"
#include "../frontend/geometry_detail.h"
#include "../math/object_frustum.h"
#include "../snapshot/content_hash.h"
#include <bit>
#include <string_view>
namespace World3D::Picking {
inline bool InspectionFixtureEnabled(std::string_view mode,bool vs1) {return mode=="inspection-v1" && !vs1;}
struct InspectionProxyActor {
	Scene::ProxyClass kind;RenderObjectKey key;Scene::RenderTransform transform;PickBound pick;
	PickTransparency transparency=PickTransparency::None;
	std::shared_ptr<const Scene::MeshDescriptor> geometry={};
};
inline PickTransparency InspectionTransparency(Snapshot::StructureClass kind) {
	using S=Snapshot::StructureClass;using P=PickTransparency;
	switch(kind) {
		case S::House:return P::Houses;
		case S::Industry:return P::Industries;
		case S::Object:return P::Structures;
		case S::Station:case S::Airport:case S::RailDepot:case S::RoadDepot:case S::ShipDepot:case S::Lock:return P::Buildings;
		default:return P::None;
	}
}
struct InspectionProxyView {
	InspectionProxyActor actor;Backend::ObjectHandle object;std::array<Backend::ObjectHandle,5> owned_components{};
	std::array<std::shared_ptr<const Scene::MeshDescriptor>,5> component_geometry{};
};
struct InspectionProxyCapture {
	std::vector<InspectionProxyView> views;
	std::vector<InspectionFacet> facets;
};
inline Backend::Result<std::vector<InspectionFacet>> BuildInspectionFacets(const InspectionProxyView &view,const std::array<std::shared_ptr<const Scene::IndexedCoverage>,5> &coverage = {})
{
	const auto invalid=[](){return Backend::Error(Backend::ErrorCategory::InvalidData,"invalid presented inspection part");};
	const auto matrix=Scene::BuildObjectMatrix(view.actor.transform);
	if(!matrix || !view.actor.key.IsValid() || !view.actor.pick.key.IsValid() || !view.object || view.owned_components[0]!=view.object)return invalid();
	std::vector<InspectionFacet> facets;
	for(size_t part=0;part<view.owned_components.size();++part) {
		const auto &model=view.component_geometry[part];
		if(!view.owned_components[part]){if(model || coverage[part])return invalid();continue;}
		if(!model || model->indices.empty() || model->indices.size()%3 || (!model->uv0.empty() && model->uv0.size()!=model->positions.size()) || (coverage[part] && model->uv0.size()!=model->positions.size()))return invalid();
		for(size_t face=0;face<model->indices.size();face+=3) {
			InspectionFacet facet{view.actor.pick.key,view.actor.pick.layer,view.actor.pick.tile,{},view.actor.key};facet.coverage=coverage[part];
			for(unsigned corner=0;corner<3;++corner) {
				const auto index=model->indices[face+corner];if(index>=model->positions.size())return invalid();
				const auto point=Scene::TransformPoint(*matrix,model->positions[index]);if(!point)return invalid();facet.positions[corner]=*point;
				if(!model->uv0.empty()){const auto uv=model->uv0[index];if(!std::isfinite(uv[0]) || !std::isfinite(uv[1]))return invalid();facet.uv0[corner]=uv;}
			}
			facets.push_back(std::move(facet));
		}
	}
	return facets;
}
inline std::optional<std::vector<InspectionProxyActor>> BuildInspectionProxyActors(const Snapshot::WorldSnapshot &root,bool authored_tunnels=false,bool authored_rail=false,bool authored_road=false,bool authored_water_air=false,bool authored_towns=false,bool authored_industries=false,bool authored_objects=false) {
	if(root.schema_version!=Snapshot::SchemaVersion || !root.world_epoch || !root.revision || !root.width || !root.height || !root.chunks || !root.vehicles)return {};
	std::map<PickTile,float> heights;
	for(const auto &[address,domains]:*root.chunks)if(domains.terrain)for(const auto &tile:*domains.terrain) {
		if(tile.tile_class==Snapshot::TileClass::Void)continue;
		float height=0;for(uint8_t corner=0;corner<4;++corner)height=std::max(height,WorldTransform::TileCorner(tile.x,tile.y,tile.base_height,tile.slope,corner).y);
		heights[{tile.x,tile.y}]=height;
	}
	for(const auto &[address,domains]:*root.chunks)if(domains.infrastructure)for(const auto &tile:*domains.infrastructure)if(tile.has_foundation) {
		float height=0;for(uint8_t corner=0;corner<4;++corner)height=std::max(height,WorldTransform::TileCorner(tile.x,tile.y,tile.surface_base_height,tile.surface_slope,corner).y);
		heights[{tile.x,tile.y}]=height;
	}
	struct Footprint {uint32_t x0,y0,x1,y1;float ground;Scene::ProxyClass kind;PickTransparency transparency;};
	std::map<RenderObjectKey,Footprint> groups;
	for(const auto &[address,domains]:*root.chunks)if(domains.structures)for(const auto &source:*domains.structures) {
		if(source.kind==Snapshot::StructureClass::None)continue;
		if(authored_rail && Frontend::IsVoxelRailFacility(source))continue;
		if(authored_road && Frontend::IsVoxelRoadFacility(source))continue;
		if(authored_water_air && Frontend::IsVoxelWaterAirFacility(source))continue;
		if(authored_towns && Frontend::IsVoxelTown(source))continue;
		if(authored_industries && Frontend::IsVoxelIndustry(source))continue;
		if(authored_objects && Frontend::IsVoxelObject(source))continue;
		if(authored_tunnels && source.kind==Snapshot::StructureClass::TunnelPortal && domains.infrastructure) {
			const auto route=std::ranges::find(*domains.infrastructure,source.key,&Snapshot::InfrastructureRecord::key);
			if(route!=domains.infrastructure->end() && route->portal.start!=UINT32_MAX && route->portal.tunnel)continue;
		}
		if(!source.key.IsValid() || !source.footprint_x || !source.footprint_y || uint64_t(source.x)+source.footprint_x>root.width || uint64_t(source.y)+source.footprint_y>root.height || !heights.contains({source.x,source.y}))return {};
		const auto kind=source.kind==Snapshot::StructureClass::Station || source.kind==Snapshot::StructureClass::Airport?Scene::ProxyClass::Station:Scene::ProxyClass::Structure;
		const auto group=InspectionTransparency(source.kind);
		const auto ground=heights.at({source.x,source.y});const auto [at,added]=groups.emplace(source.key,Footprint{source.x,source.y,source.x+source.footprint_x,source.y+source.footprint_y,ground,kind,group});
		if(!added) {auto &p=at->second;if(p.kind!=kind || p.transparency!=group)return {};p.x0=std::min(p.x0,source.x);p.y0=std::min(p.y0,source.y);p.x1=std::max(p.x1,source.x+source.footprint_x);p.y1=std::max(p.y1,source.y+source.footprint_y);p.ground=std::max(p.ground,ground);}
	}
	std::vector<InspectionProxyActor> actors;
	const auto emit=[&](RenderObjectKey key,Scene::ProxyClass kind,Scene::RenderTransform transform,PickTile tile,PickLayer layer) {
		const auto proxy=Scene::BuildDiagnosticProxy(kind);if(!proxy)return false;
		const auto bounds=Scene::BuildRenderBounds(proxy->mesh.bounds,transform,proxy->pick_shape);if(!bounds || !bounds->pick_shape)return false;
		actors.push_back({kind,key,transform,{key,layer,*bounds->pick_shape,tile}});return true;
	};
	for(const auto &[key,p]:groups) {
		const auto proxy=Scene::BuildDiagnosticProxy(p.kind);if(!proxy)return {};
		Scene::RenderTransform transform;transform.translation={float(p.x0+p.x1)*.5f,p.ground,float(p.y0+p.y1)*.5f};
		transform.scale={float(p.x1-p.x0)/(proxy->mesh.bounds.max.x-proxy->mesh.bounds.min.x),1,float(p.y1-p.y0)/(proxy->mesh.bounds.max.z-proxy->mesh.bounds.min.z)};
		if(!emit(key,p.kind,transform,{p.x0,p.y0},key.category==RenderObjectCategory::Tile?PickLayer::Infrastructure:PickLayer::Structure))return {};
		actors.back().transparency=p.transparency;
	}
	for(const auto &source:*root.vehicles) {
		if(source.kind==Snapshot::VehicleClass::Disaster)continue;
		if(!source.key.IsValid() || source.key.category!=RenderObjectCategory::Vehicle)return {};
		Scene::RenderTransform transform;transform.translation=WorldTransform::FromOpenTTD({float(source.position.x),float(source.position.y),float(source.position.z)});
		const auto tile=WorldTransform::TileAt(transform.translation);if(!tile || tile->x<0 || tile->y<0 || uint32_t(tile->x)>=root.width || uint32_t(tile->y)>=root.height)continue;
		if(!emit(source.key,Scene::ProxyClass::Vehicle,transform,{uint32_t(tile->x),uint32_t(tile->y)},PickLayer::Vehicle))return {};
	}
	return actors;
}
class InspectionProxyScene {
	Backend::IRenderBackend &backend;
	Backend::RenderThreadGuard thread;
	Scene::SceneRegistry registry;
	std::shared_ptr<const InspectionProxyCapture> capture;
	std::map<uint64_t,std::shared_ptr<const Scene::IndexedCoverage>> capture_coverage;
	bool capture_available=false;
	struct Asset {Backend::MeshHandle mesh;std::array<Backend::MaterialHandle,16> materials{};uint64_t signature=0;std::shared_ptr<const Scene::MeshDescriptor> geometry={};uint64_t surface_signature=0;std::optional<Scene::MaterialDescriptor> surface_material;uint8_t palette=0;};
	std::map<Scene::ProxyClass,Asset> assets;
	std::map<RenderObjectKey,Asset> facility_assets;
	std::set<RenderObjectKey> indexed_facilities;
	std::map<std::pair<const void *,uint8_t>,Asset> vehicle_assets; ///< One per approved type and company colour and per moment of smoke; kept until Clear.
	std::map<RenderObjectKey,Asset *> vehicles;
	Frontend::CatalogStructures catalog_structures;
	/** Asset of a facility or a vehicle; nothing for scenery and diagnostic shapes. */
	const Asset *Owned(RenderObjectKey key) const {
		if(const auto at=this->vehicles.find(key);at!=this->vehicles.end())return at->second;
		const auto at=this->facility_assets.find(key);return at==this->facility_assets.end()?nullptr:&at->second;
	}
	using SceneryShapeKey=std::vector<uint32_t>;
	// Exact local streams avoid both duplicate ownership and hash collisions.
	std::map<SceneryShapeKey,Asset> scenery_assets;
	std::map<SceneryShapeKey,std::shared_ptr<const Scene::MeshDescriptor>> scenery_aggregates;
	struct SceneryTile {
		uint64_t signature=0; ///< Model content the retained shapes were derived from.
		const SceneryShapeKey *aggregate_shape=nullptr;
		std::array<Asset *,5> shapes{}; ///< Stable map values; erased only after their last selected tile.
		std::array<Backend::ObjectHandle,4> extras{};
		std::array<Backend::ObjectDescriptor,4> descriptors{};
		std::shared_ptr<const Scene::MeshDescriptor> aggregate;
	};
	std::map<RenderObjectKey,SceneryTile> scenery_tiles;
	std::vector<Backend::ObjectHandle> retired_scenery_objects;
	bool scenery_failed=false;
	static SceneryShapeKey SceneryShape(const Scene::MeshDescriptor &mesh,Vec3 origin={}) {
		SceneryShapeKey out;out.reserve(13+3*(mesh.positions.size()+mesh.normals.size())+4*(mesh.tangents.size()+mesh.colours.size())+2*mesh.uv0.size()+mesh.company_mask.size()+mesh.indices.size());
		const auto number=[&](float value){out.push_back(std::bit_cast<uint32_t>(value==0?0.f:value));};
		const auto points=[&](const auto &rows,bool local){out.push_back(uint32_t(rows.size()));for(const auto p:rows){number(local?p.x-origin.x:p.x);number(local?p.y-origin.y:p.y);number(local?p.z-origin.z:p.z);}};
		const auto streams=[&](const auto &rows){out.push_back(uint32_t(rows.size()));for(const auto &row:rows)for(float value:row)number(value);};
		points(mesh.positions,true);points(mesh.normals,false);streams(mesh.tangents);streams(mesh.uv0);streams(mesh.colours);
		out.push_back(uint32_t(mesh.company_mask.size()));for(float value:mesh.company_mask)number(value);
		out.push_back(uint32_t(mesh.indices.size()));out.insert(out.end(),mesh.indices.begin(),mesh.indices.end());
		for(const auto p:{mesh.bounds.min,mesh.bounds.max}){number(p.x-origin.x);number(p.y-origin.y);number(p.z-origin.z);}return out;
	}
	static Scene::MeshDescriptor SceneryPart(const Scene::MeshDescriptor &mesh,Frontend::SceneryIndexRange range,Vec3 origin={}) {
		Scene::MeshDescriptor out;
		out.positions.reserve(range.index_count);out.normals.reserve(range.index_count);out.uv0.reserve(range.index_count);out.colours.reserve(range.index_count);out.company_mask.reserve(range.index_count);out.indices.reserve(range.index_count);
		if(!mesh.tangents.empty())out.tangents.reserve(range.index_count);
		for(size_t i=range.first_index;i<size_t(range.first_index)+range.index_count;++i){const auto index=mesh.indices[i];auto p=mesh.positions[index];p.x-=origin.x;p.y-=origin.y;p.z-=origin.z;if(out.positions.empty())out.bounds={p,p};else{out.bounds.min={std::min(out.bounds.min.x,p.x),std::min(out.bounds.min.y,p.y),std::min(out.bounds.min.z,p.z)};out.bounds.max={std::max(out.bounds.max.x,p.x),std::max(out.bounds.max.y,p.y),std::max(out.bounds.max.z,p.z)};}out.indices.push_back(uint32_t(out.positions.size()));out.positions.push_back(p);out.normals.push_back(mesh.normals[index]);if(!mesh.tangents.empty())out.tangents.push_back(mesh.tangents[index]);out.uv0.push_back(mesh.uv0[index]);out.colours.push_back(mesh.colours[index]);out.company_mask.push_back(mesh.company_mask[index]);}return out;
	}
	std::vector<Backend::MeshHandle> retired_meshes;
	std::vector<Backend::MaterialHandle> retired_materials;
	std::vector<InspectionProxyActor> actors;
	uint64_t epoch=0,revision=0;
	uint64_t preparation=0;
	uint32_t transparency=0,invisibility=0;
	uint8_t voxel_detail=3;
	uint64_t geometry_view_signature=0;
	std::optional<ObjectFrustum> admission; ///< Frustum the current built set was admitted against, exact view widened by the margin.
	std::optional<Mat4> admission_matrix;
	/** True when the built set still covers everything the exact view can show, so no rebuild is owed. */
	bool ViewCovered(const Frontend::GeometryView &view) const {
		if(!this->admission)return false;
		if(!view.object_view_projection)return this->admission->Unrestricted();
		if(this->admission_matrix && this->admission_matrix->values==view.object_view_projection->values)return true;
		const auto corners=ObjectFrustum::Corners(*view.object_view_projection);
		return corners && this->admission->Contains(*corners);
	}
	std::optional<HoverRenderItem> hover;
	std::shared_ptr<const Snapshot::WorldSnapshot> source;
	const bool authored_tunnels;
	const std::optional<Frontend::RailFacilityAppearance> rail_facilities;
	const std::optional<Frontend::RoadFacilityAppearance> road_facilities;
	const std::optional<Frontend::WaterAirFacilityAppearance> water_air_facilities;
	std::optional<Frontend::TownComponentCache> towns;
	std::optional<Frontend::IndustryComponentCache> industries;
	const std::optional<Frontend::ObjectAppearance> object_art;
	std::optional<Frontend::SceneryComponentCache> scenery;
	const std::shared_ptr<const Frontend::FacilitySurfaceAtlas> surface_atlas;
	const std::shared_ptr<const Frontend::CatalogArt> catalog;
	std::optional<Frontend::ObjectPalette> object_palette;
	bool diagnostics=false;
	static bool SameHover(const std::optional<HoverRenderItem> &a,const std::optional<HoverRenderItem> &b) {
		return bool(a)==bool(b) && (!a || std::tie(a->target,a->layer,a->tint)==std::tie(b->target,b->layer,b->tint));
	}
	static std::optional<uint8_t> Palette(const std::optional<HoverRenderItem> &effect) {
		if(!effect)return 0;
		if(!effect->target.IsValid() || effect->layer!=Scene::RenderLayer::Selection)return {};
		constexpr std::array palettes{std::array{.65f,1.f,.25f},std::array{.25f,.8f,1.f},std::array{1.f,.75f,.2f},std::array{1.f,.4f,.15f},std::array{.3f,1.f,1.f},std::array{.85f,.45f,1.f},std::array{1.f,.1f,.1f}};
		for(uint8_t i=0;i<palettes.size();++i)if(effect->tint==palettes[i])return i+1;
		return {};
	}
public:
	explicit InspectionProxyScene(Backend::IRenderBackend &backend,bool authored_tunnels=false,std::optional<Frontend::RailFacilityAppearance> rail_facilities={},std::optional<Frontend::RoadFacilityAppearance> road_facilities={},std::optional<Frontend::WaterAirFacilityAppearance> water_air_facilities={},std::optional<Frontend::TownAppearance> towns={},std::optional<Frontend::IndustryAppearance> industries={},std::optional<Frontend::ObjectAppearance> object_art={},std::optional<Frontend::SceneryAppearance> scenery={},std::shared_ptr<const Frontend::FacilitySurfaceAtlas> surface_atlas={},std::shared_ptr<const Frontend::CatalogArt> catalog={}):backend(backend),registry(backend),authored_tunnels(authored_tunnels),rail_facilities(std::move(rail_facilities)),road_facilities(std::move(road_facilities)),water_air_facilities(std::move(water_air_facilities)),towns(towns?std::make_optional<Frontend::TownComponentCache>(*towns):std::nullopt),industries(industries?std::make_optional<Frontend::IndustryComponentCache>(*industries):std::nullopt),object_art(std::move(object_art)),scenery(scenery?std::make_optional<Frontend::SceneryComponentCache>(*scenery):std::nullopt),surface_atlas(std::move(surface_atlas)),catalog(std::move(catalog)) {this->thread.Claim();}
	~InspectionProxyScene() {this->Clear();}
	Backend::Status Update(const std::shared_ptr<const Snapshot::WorldSnapshot> &root,bool enabled,const std::optional<HoverRenderItem> &effect=std::nullopt,const Frontend::ObjectPalette *company_palette=nullptr,const Frontend::GeometryView &view={}) {
		using namespace Backend;
		const auto admitted=this->thread.Admit("update inspection proxies");if(!admitted)return admitted;
		if(this->backend.State()!=LifecycleState::Ready)return Failure(ErrorCategory::Internal,"inspection proxies require Ready backend");
		if(this->scenery_failed)return Failure(ErrorCategory::Internal,"scenery parts require Clear after submission failure");
		const auto object_frustum=ObjectFrustum::Build(view.object_view_projection,view.admission_margin);
		if(!object_frustum)return Failure(ErrorCategory::InvalidData,"invalid object view projection");
		const auto object_visible=[&](const Bounds3 &bounds){return object_frustum->Intersects(bounds);};
		if(!enabled && !this->rail_facilities && !this->road_facilities && !this->water_air_facilities && !this->towns && !this->industries && !this->object_art && !this->scenery && !this->catalog)return this->Clear();
		if(this->object_art && !company_palette)return Failure(ErrorCategory::InvalidData,"native object palette missing");
		const auto palette=Palette(effect);if(!palette)return Failure(ErrorCategory::InvalidData,"invalid inspection hover palette");
		const auto prefs=root && root->presentation?*root->presentation:Snapshot::PresentationState{};
		Snapshot::ContentHasher detail_hash;
		detail_hash.Add(bool(view.object_view_projection));
		detail_hash.Add(std::bit_cast<uint64_t>(view.admission_margin));
		detail_hash.Add(bool(view.scenery_chunks));
		if(view.scenery_chunks){detail_hash.Add(view.scenery_chunks->size());for(const auto &[x,y]:*view.scenery_chunks){detail_hash.Add(x);detail_hash.Add(y);}}
		if(root && root->chunks)for(const auto &[address,chunk]:*root->chunks){detail_hash.Add(address.x);detail_hash.Add(address.y);detail_hash.Add(view.Lod(address.x*16,address.y*16));}
		if(this->capture_available && root && root==this->source && root->world_epoch==this->epoch && root->revision==this->revision && this->diagnostics==enabled && prefs.transparency==this->transparency && prefs.invisibility==this->invisibility && prefs.voxel_detail==this->voxel_detail && detail_hash.Value()==this->geometry_view_signature && this->ViewCovered(view) && SameHover(effect,this->hover) && (!this->object_art || (this->object_palette && *this->object_palette==*company_palette)))return Status::Ok();
		std::optional<std::vector<InspectionProxyActor>> next;
		if(root)next=enabled?BuildInspectionProxyActors(*root,this->authored_tunnels,this->catalog || this->rail_facilities,this->catalog || this->road_facilities,this->catalog || this->water_air_facilities,this->catalog || this->towns,this->catalog || this->industries,this->catalog || this->object_art):std::optional(std::vector<InspectionProxyActor>{});
		if(!next)return Failure(ErrorCategory::InvalidData,"invalid inspection proxy source");
		if(this->epoch==root->world_epoch && root->revision<this->revision)return Failure(ErrorCategory::InvalidData,"stale inspection proxy source");
		if(this->epoch!=root->world_epoch) {const auto cleared=this->Clear();if(!cleared)return cleared;}
		std::set<RenderObjectKey> facility_live,scenery_tiles_live;std::set<const Asset *> scenery_live;std::set<const SceneryShapeKey *> aggregate_live;
		if(this->rail_facilities || this->road_facilities || this->water_air_facilities || this->towns || this->industries || this->object_art || this->scenery || this->catalog) {
			std::map<RenderObjectKey,Frontend::FacilityModel> models;
			struct SceneryParts {Vec3 origin;std::array<Frontend::SceneryIndexRange,5> ranges;const Scene::MeshDescriptor *mesh;};std::map<RenderObjectKey,SceneryParts> scenery_parts;
			std::optional<Frontend::SceneryComponentCache::Prepared> prepared_scenery; // Keeps borrowed recipe meshes alive through this Update.
			std::set<RenderObjectKey> town_grounds,scenery_grounds;
			const auto merge=[&](std::optional<std::vector<Frontend::FacilityModel>> family) {
				if(!family)return false;
				for(auto &model:*family) {
					const auto [at,added]=models.try_emplace(model.key,std::move(model));if(added)continue;
					auto &target=at->second;auto &mesh=target.mesh;const auto &part=model.mesh;const auto offset=uint32_t(mesh.positions.size());
					mesh.positions.insert(mesh.positions.end(),part.positions.begin(),part.positions.end());mesh.normals.insert(mesh.normals.end(),part.normals.begin(),part.normals.end());mesh.uv0.insert(mesh.uv0.end(),part.uv0.begin(),part.uv0.end());mesh.colours.insert(mesh.colours.end(),part.colours.begin(),part.colours.end());mesh.company_mask.insert(mesh.company_mask.end(),part.company_mask.begin(),part.company_mask.end());for(auto index:part.indices)mesh.indices.push_back(offset+index);
					mesh.bounds.min={std::min(mesh.bounds.min.x,part.bounds.min.x),std::min(mesh.bounds.min.y,part.bounds.min.y),std::min(mesh.bounds.min.z,part.bounds.min.z)};mesh.bounds.max={std::max(mesh.bounds.max.x,part.bounds.max.x),std::max(mesh.bounds.max.y,part.bounds.max.y),std::max(mesh.bounds.max.z,part.bounds.max.z)};
					target.x=std::min(target.x,model.x);target.y=std::min(target.y,model.y);Snapshot::ContentHasher signature;signature.Add(target.signature);signature.Add(model.signature);target.signature=signature.Value();
				}return true;
			};
			const bool shapes=!this->catalog; // The catalog replaces every structure drawn from code.
			if(shapes && this->rail_facilities && !merge(Frontend::BuildVoxelRailFacilities(*root,*this->rail_facilities,view)))return Failure(ErrorCategory::InvalidData,"invalid authored rail facilities");
			if(shapes && this->road_facilities && !merge(Frontend::BuildVoxelRoadFacilities(*root,*this->road_facilities,view)))return Failure(ErrorCategory::InvalidData,"invalid authored road facilities");
			if(shapes && this->industries && !merge(this->industries->Prepare(root,view)))return Failure(ErrorCategory::InvalidData,"invalid authored industries");
			if(shapes && this->object_art && !merge(Frontend::BuildVoxelObjects(*root,*this->object_art,*company_palette,view)))return Failure(ErrorCategory::InvalidData,"invalid authored objects");
			if(shapes && this->water_air_facilities && !merge(Frontend::BuildVoxelWaterAirFacilities(*root,*this->water_air_facilities,view)))return Failure(ErrorCategory::InvalidData,"invalid authored water/air facilities");
			if(shapes && this->towns){auto towns=this->towns->Prepare(root,view);if(!towns)return Failure(ErrorCategory::InvalidData,"invalid authored towns");for(const auto &part:*towns)if(part.key.category==RenderObjectCategory::Tile)town_grounds.insert(part.key);if(!merge(std::move(towns)))return Failure(ErrorCategory::InvalidData,"invalid authored town merge");}
			if(shapes && this->scenery){prepared_scenery=this->scenery->Prepare(*root,view);if(!prepared_scenery)return Failure(ErrorCategory::InvalidData,"invalid authored scenery");for(const auto &[address,parts]:*prepared_scenery)for(const auto &part:*parts){const auto &source=part.aggregate;const auto key=source.key;if(models.contains(key))return Failure(ErrorCategory::InvalidData,"scenery overlaps authored facility");scenery_grounds.insert(key);scenery_parts.emplace(key,SceneryParts{part.origin,part.parts,&source.mesh});models.emplace(key,Frontend::FacilityModel{key,source.x,source.y,{},source.signature,source.inspection_key,source.groups,source.surface_sprite,{}});}}
			if(this->catalog) {
				auto built=this->catalog_structures.Prepare(*root,*this->catalog->pack,object_visible);if(!built)return Failure(ErrorCategory::InvalidData,"invalid catalog structures");
				for(auto &model:*built){const auto key=model.key;if(model.terrain)town_grounds.insert(key);if(!models.emplace(key,std::move(model)).second)return Failure(ErrorCategory::InvalidData,"catalog structure overlaps another");}
			}
			std::set<RenderObjectKey> industrial_facilities;
			if(this->water_air_facilities || this->catalog)for(const auto &[address,chunk]:*root->chunks)for(const auto &s:*chunk.structures)if(s.kind==Snapshot::StructureClass::Station && s.type_id==4)industrial_facilities.insert(s.key);
			std::map<RenderObjectKey,InspectionProxyActor> joined_diagnostics;
			for(const auto &actor:*next)if(models.contains(actor.key))joined_diagnostics.emplace(actor.key,actor);
			std::erase_if(*next,[&](const auto &actor){return models.contains(actor.key);});
			for(auto &[key,model]:models) {
				Snapshot::ContentHasher signature;signature.Add(model.signature);
				uint64_t surface_signature=0;std::optional<Scene::MaterialDescriptor> surface_material;
				const auto borrowed=scenery_parts.find(key);
				if(borrowed!=scenery_parts.end() && (joined_diagnostics.contains(key) || (this->surface_atlas && this->object_art && this->object_art->surfaces.contains(model.surface_sprite))))model.mesh=*borrowed->second.mesh;
				if(this->surface_atlas && this->object_art && this->object_art->surfaces.contains(model.surface_sprite)) {
					const auto &slots=this->object_art->surfaces.at(model.surface_sprite);
					const auto bound=Frontend::BindFacilitySurfaces(model,slots,*this->surface_atlas,prefs.climate);if(!bound)return Failure(ErrorCategory::InvalidData,"invalid authored facility surface binding");
					model.mesh=*bound;surface_material=this->surface_atlas->material;
					Snapshot::ContentHasher binding;binding.Add(model.surface_sprite);binding.Add(surface_material->texture.Value());binding.Add(surface_material->palette_texture.Value());
					for(char byte:this->surface_atlas->manifest_sha256)binding.Add(uint8_t(byte));
					for(const auto &uv:model.mesh.uv0)for(float value:uv)binding.Add(std::bit_cast<uint32_t>(value));
					surface_signature=binding.Value();signature.Add(surface_signature);
				}
				if(model.catalog) {
					surface_material=this->catalog->materials[model.palette];Snapshot::ContentHasher binding;binding.Add(surface_material->texture.Value());binding.Add(surface_material->palette_texture.Value());
					surface_signature=binding.Value();signature.Add(surface_signature);
				}
				// A joined station has one identity even while another mode still
				// uses its pre-existing diagnostic geometry. Preserve that part.
				const auto other=joined_diagnostics.find(model.key);
				if(other!=joined_diagnostics.end() && !model.catalog) {
					const auto proxy=Scene::BuildDiagnosticProxy(other->second.kind);const auto matrix=Scene::BuildObjectMatrix(other->second.transform);if(!proxy || !matrix)return Failure(ErrorCategory::InvalidData,"invalid joined facility geometry");
					for(float value:matrix->values)signature.Add(std::bit_cast<uint32_t>(value));
					for(size_t i=0;i<proxy->mesh.indices.size();i+=3) {
						std::array<Vec3,3> points;for(unsigned c=0;c<3;++c){const auto p=Scene::TransformPoint(*matrix,proxy->mesh.positions[proxy->mesh.indices[i+c]]);if(!p)return Failure(ErrorCategory::InvalidData,"invalid joined facility position");points[c]=*p;}
						const auto a=points[0],b=points[1],c=points[2];const Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};Vec3 n{u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x};const float length=std::hypot(n.x,n.y,n.z);if(!length)return Failure(ErrorCategory::InvalidData,"degenerate joined facility");n={n.x/length,n.y/length,n.z/length};
						for(unsigned c=0;c<3;++c){const auto p=points[c];auto &mesh=model.mesh;mesh.indices.push_back(uint32_t(mesh.positions.size()));mesh.positions.push_back(p);mesh.normals.push_back(n);mesh.uv0.push_back({0,0});mesh.colours.push_back(proxy->material.base_colour);mesh.company_mask.push_back(0);mesh.bounds.min={std::min(mesh.bounds.min.x,p.x),std::min(mesh.bounds.min.y,p.y),std::min(mesh.bounds.min.z,p.z)};mesh.bounds.max={std::max(mesh.bounds.max.x,p.x),std::max(mesh.bounds.max.y,p.y),std::max(mesh.bounds.max.z,p.z)};}
					}
				}
				// Admission follows the complete joined world-space bounds, not its root tile.
				const auto world_bounds=model.catalog?model.catalog->bounds:borrowed!=scenery_parts.end() && model.mesh.positions.empty()?borrowed->second.mesh->bounds:model.mesh.bounds;if(!object_visible(world_bounds))continue;
				const bool scenery_ground=scenery_grounds.contains(model.key);Scene::RenderTransform transform;Asset *selected=nullptr;
				if(scenery_ground) {
					const auto &parts=scenery_parts.at(model.key);transform.translation=parts.origin;const auto origin=transform.translation;
					this->capture.reset();this->capture_available=false;
					auto &tile=this->scenery_tiles[model.key];scenery_tiles_live.insert(model.key);
					// Retained shapes of unchanged content are reused; deriving them again means
					// reserialising whole meshes into keys and comparing those keys lexicographically.
					if(tile.signature==signature.Value() && tile.aggregate && tile.aggregate_shape && tile.shapes[0]) {
						aggregate_live.insert(tile.aggregate_shape);
						for(const auto *shape:tile.shapes)if(shape)scenery_live.insert(shape);
					} else {
						const auto &world_mesh=model.mesh.positions.empty()?*parts.mesh:model.mesh;
						auto aggregate=this->scenery_aggregates.try_emplace(SceneryShape(world_mesh,origin)).first;
						if(!aggregate->second){auto local=world_mesh;for(auto &p:local.positions){p.x-=origin.x;p.y-=origin.y;p.z-=origin.z;}for(auto *p:{&local.bounds.min,&local.bounds.max}){p->x-=origin.x;p->y-=origin.y;p->z-=origin.z;}aggregate->second=std::make_shared<const Scene::MeshDescriptor>(Scene::CompactOwnedMesh(std::move(local)));}aggregate_live.insert(&aggregate->first);
						tile.aggregate=aggregate->second;tile.aggregate_shape=&aggregate->first;tile.shapes.fill(nullptr);
						for(unsigned part=0;part<5;++part){const auto range=parts.ranges[part];if(!range.index_count){if(!part)return Failure(ErrorCategory::InvalidData,"scenery body is empty");continue;}auto geometry=SceneryPart(world_mesh,range,origin);auto shape=this->scenery_assets.try_emplace(SceneryShape(geometry)).first;auto &asset=shape->second;if(!asset.mesh){geometry=Scene::CompactOwnedMesh(std::move(geometry));const auto created=this->backend.Meshes()->Create(geometry,false);if(!created)return created.GetError();asset.mesh=created.Value();asset.geometry=std::make_shared<const Scene::MeshDescriptor>(std::move(geometry));}tile.shapes[part]=&asset;scenery_live.insert(&asset);}
						tile.signature=signature.Value();
					}
					selected=tile.shapes[0];
				} else {
					this->capture.reset();this->capture_available=false;
					facility_live.insert(model.key);auto &asset=this->facility_assets[model.key];
					if(!asset.mesh || asset.signature!=signature.Value()) {
						const auto created=this->backend.Meshes()->Create(model.catalog?*model.catalog:Scene::CompactOwnedMesh(model.mesh),false);if(!created)return created.GetError();if(asset.mesh)this->retired_meshes.push_back(asset.mesh);
						if(asset.surface_signature!=surface_signature){for(auto material:asset.materials)if(material)this->retired_materials.push_back(material);asset.materials.fill({});}
						asset.surface_signature=surface_signature;asset.surface_material=surface_material;
						asset.mesh=created.Value();asset.signature=signature.Value();asset.palette=model.palette;asset.geometry=model.catalog?model.catalog:std::make_shared<const Scene::MeshDescriptor>(std::move(model.mesh));
					}if(asset.surface_material)this->indexed_facilities.insert(model.key);else this->indexed_facilities.erase(model.key);selected=&asset;
				}
				auto &asset=*selected;const bool town_ground=town_grounds.contains(model.key);
				const auto inspection=model.inspection_key.IsValid()?model.inspection_key:model.key;
				const bool industry=inspection.category==RenderObjectCategory::Industry,industry_ground=industry && model.key.category==RenderObjectCategory::Tile;
				const bool object=inspection.category==RenderObjectCategory::Object,object_ground=object && model.key.category==RenderObjectCategory::Tile;
				const auto layer=town_ground || scenery_ground?PickLayer::Terrain:industry || object?PickLayer::Structure:model.key.category==RenderObjectCategory::Tile?PickLayer::Infrastructure:PickLayer::Structure;
				const bool town=model.key.category==RenderObjectCategory::House;
				next->push_back({layer==PickLayer::Structure && !town && !industry && !object?Scene::ProxyClass::Station:Scene::ProxyClass::Structure,model.key,transform, {inspection,layer,world_bounds,{model.x,model.y}},town_ground || industry_ground || object_ground || scenery_ground?PickTransparency::None:object?PickTransparency::Structures:town?PickTransparency::Houses:industry || industrial_facilities.contains(model.key)?PickTransparency::Industries:PickTransparency::Buildings,scenery_ground?this->scenery_tiles.at(model.key).aggregate:asset.geometry});
				if(scenery_ground)model.mesh={}; // Compact aggregate/part assets now own all displayed geometry.
			}
		}
		std::map<RenderObjectKey,Asset *> next_vehicles;std::vector<ObjectDescriptor> scenic; ///< Smoke and disasters take no clicks.
		if(this->catalog) {
			const auto built=Frontend::BuildCatalogVehicles(*root,*this->catalog->pack);if(!built)return Failure(ErrorCategory::InvalidData,"invalid catalog vehicles");
			std::vector<InspectionProxyActor> placed;
			for(const auto &vehicle:*built) {
				const auto bounds=Scene::BuildRenderBounds(vehicle.volume?vehicle.volume->bounds:vehicle.model->body.bounds,vehicle.transform);if(!bounds)return Failure(ErrorCategory::InvalidData,"invalid catalog vehicle bounds");
				if(!object_visible(bounds->world))continue;
				auto &asset=this->vehicle_assets[{vehicle.volume?static_cast<const void *>(vehicle.volume.get()):vehicle.model,vehicle.palette}];
				if(!asset.mesh) {
					const auto geometry=vehicle.volume?vehicle.volume:std::make_shared<const Scene::MeshDescriptor>(Frontend::CatalogDescriptor(vehicle.model->body));
					const auto created=this->backend.Meshes()->Create(*geometry,false);if(!created)return created.GetError();
					asset.mesh=created.Value();asset.geometry=geometry;asset.surface_material=this->catalog->materials[vehicle.palette];asset.palette=vehicle.palette;
					if(vehicle.volume){asset.surface_material->mode=Scene::MaterialMode::Transparent;asset.surface_material->own_light=true;}
				}
				next_vehicles.emplace(vehicle.key,&asset);
				if(!vehicle.clickable) {
					if(!asset.materials[0]){const auto created=this->backend.Materials()->Create(*asset.surface_material);if(!created)return created.GetError();asset.materials[0]=created.Value();}
					scenic.push_back({asset.mesh,asset.materials[0],vehicle.key,vehicle.transform,vehicle.volume?Scene::RenderLayer::Transparent:Scene::RenderLayer::OpaqueObjects});continue;
				}
				placed.push_back({Scene::ProxyClass::Vehicle,vehicle.key,vehicle.transform,{vehicle.key,PickLayer::Vehicle,bounds->world,{vehicle.x,vehicle.y}},PickTransparency::None,asset.geometry});
			}
			std::erase_if(*next,[&](const auto &actor){return next_vehicles.contains(actor.key);}); // Their diagnostic shapes.
			next->insert(next->end(),placed.begin(),placed.end());
		}
		std::vector<ObjectDescriptor> objects=std::move(scenic);
		std::map<RenderObjectKey,std::array<std::optional<ObjectDescriptor>,4>> extra_objects;
		std::vector<InspectionProxyActor> visible;
		for(auto &actor:*next) {
			if(!object_visible(actor.pick.bounds))continue;
			actor.pick.render_key=actor.key;
			if(!AdmitVisiblePick(actor.pick,actor.transparency,prefs))continue;
			const bool transparent=actor.transparency!=PickTransparency::None && (prefs.transparency&(1u<<uint8_t(actor.transparency)));
			const uint8_t variant=(transparent?8:0)+(effect && effect->target==actor.pick.key?*palette:0);
			if(!actor.geometry && !this->assets.contains(actor.kind)) {
				const auto proxy=Scene::BuildDiagnosticProxy(actor.kind);if(!proxy)return Failure(ErrorCategory::InvalidData,"invalid inspection proxy class");
				this->capture.reset();this->capture_available=false;
				const auto mesh=this->backend.Meshes()->Create(proxy->mesh,false);if(!mesh)return mesh.GetError();
				this->assets.emplace(actor.kind,Asset{mesh.Value(),{},0,std::make_shared<const Scene::MeshDescriptor>(proxy->mesh),0,{}});
			}
			std::array<Asset *,5> parts{};const auto scenery=this->scenery_tiles.find(actor.key);if(scenery_tiles_live.contains(actor.key))parts=scenery->second.shapes;else if(const auto vehicle=next_vehicles.find(actor.key);vehicle!=next_vehicles.end())parts[0]=vehicle->second;else parts[0]=actor.geometry?&this->facility_assets.at(actor.key):&this->assets.at(actor.kind);
			for(unsigned part=0;part<5;++part){if(!parts[part])continue;auto &asset=*parts[part];if(!asset.materials[variant]) {
				auto material=asset.surface_material?*asset.surface_material:actor.geometry?Scene::MaterialDescriptor{}:Scene::BuildDiagnosticProxy(actor.kind)->material;
				if(actor.geometry)material.roughness=1;
				if(transparent) {material.mode=Scene::MaterialMode::Transparent;material.base_colour[3]=.35f;}
				if(variant%8)material=*ApplyHoverTint(*effect,actor.pick.key,material);
				this->capture.reset();this->capture_available=false;
				const auto created=this->backend.Materials()->Create(material);if(!created)return created.GetError();asset.materials[variant]=created.Value();
			}
			const ObjectDescriptor descriptor{asset.mesh,asset.materials[variant],actor.key,actor.transform,transparent?Scene::RenderLayer::Transparent:Scene::RenderLayer::OpaqueObjects};if(!part)objects.push_back(descriptor);else extra_objects[actor.key][part-1]=descriptor;
			}visible.push_back(actor);
		}
		this->capture.reset();this->capture_available=false;
		const auto submitted=this->registry.Apply(*root,objects,{},++this->preparation);if(!submitted)return submitted;
		const auto failed=[&](Status status){this->scenery_failed=true;this->actors.clear();return status;};
		for(auto &[key,tile]:this->scenery_tiles)for(unsigned edge=0;edge<4;++edge){const auto at=extra_objects.find(key);const auto desired=at==extra_objects.end()?std::optional<ObjectDescriptor>{}:at->second[edge];if(!desired){if(tile.extras[edge])this->retired_scenery_objects.push_back(tile.extras[edge]);tile.extras[edge]={};continue;}const auto &old=tile.descriptors[edge];const bool same=tile.extras[edge] && old.mesh==desired->mesh && old.material==desired->material && old.key==desired->key && old.layer==desired->layer;if(same){if(Scene::BuildObjectMatrix(old.transform)->values!=Scene::BuildObjectMatrix(desired->transform)->values){const auto updated=this->backend.Objects()->Update(tile.extras[edge],*desired);if(!updated)return failed(updated);}}else{const auto created=this->backend.Objects()->Create(*desired);if(!created)return failed(Status(created.GetError()));if(tile.extras[edge])this->retired_scenery_objects.push_back(tile.extras[edge]);tile.extras[edge]=created.Value();}tile.descriptors[edge]=*desired;}
		while(!this->retired_scenery_objects.empty()){const auto removed=this->backend.Objects()->Destroy(this->retired_scenery_objects.back());if(!removed)return failed(removed);this->retired_scenery_objects.pop_back();}
		for(auto it=this->scenery_tiles.begin();it!=this->scenery_tiles.end();)if(!scenery_tiles_live.contains(it->first))it=this->scenery_tiles.erase(it);else ++it;
		while(!this->retired_meshes.empty()){const auto removed=this->backend.Meshes()->Destroy(this->retired_meshes.back());if(!removed)return removed;this->retired_meshes.pop_back();}
		while(!this->retired_materials.empty()){const auto removed=this->backend.Materials()->Destroy(this->retired_materials.back());if(!removed)return removed;this->retired_materials.pop_back();}
		for(auto it=this->facility_assets.begin();it!=this->facility_assets.end();)if(!facility_live.contains(it->first)) {
			const auto removed=this->backend.Meshes()->Destroy(it->second.mesh);if(!removed)return removed;
			for(auto material:it->second.materials)if(material){const auto removed=this->backend.Materials()->Destroy(material);if(!removed)return removed;}
			this->indexed_facilities.erase(it->first);it=this->facility_assets.erase(it);
		}else ++it;
		for(auto it=this->scenery_assets.begin();it!=this->scenery_assets.end();)if(!scenery_live.contains(&it->second)) {
			if(it->second.mesh){const auto removed=this->backend.Meshes()->Destroy(it->second.mesh);if(!removed)return failed(removed);it->second.mesh={};}
			for(auto &material:it->second.materials)if(material){const auto removed=this->backend.Materials()->Destroy(material);if(!removed)return failed(removed);material={};}
			it=this->scenery_assets.erase(it);
		}else ++it;
		for(auto it=this->scenery_aggregates.begin();it!=this->scenery_aggregates.end();)if(!aggregate_live.contains(&it->first))it=this->scenery_aggregates.erase(it);else ++it;
		this->vehicles=std::move(next_vehicles);
		this->actors=std::move(visible);this->source=root;this->epoch=root->world_epoch;this->revision=root->revision;this->diagnostics=enabled;this->transparency=prefs.transparency;this->invisibility=prefs.invisibility;this->voxel_detail=prefs.voxel_detail;this->geometry_view_signature=detail_hash.Value();this->admission=object_frustum;this->admission_matrix=view.object_view_projection;this->hover=effect;this->object_palette=this->object_art?std::optional(*company_palette):std::nullopt;this->capture_available=true;return Status::Ok();
	}
	Backend::Status Clear() {
		const auto admitted=this->thread.Admit("clear inspection proxies");if(!admitted)return admitted;
		this->capture.reset();this->capture_coverage.clear();this->capture_available=false;this->admission.reset();this->admission_matrix.reset();
		this->scenery_failed=true;this->actors.clear();
		if(this->scenery)this->scenery->Clear();
		if(this->towns)this->towns->Clear();
		if(this->industries)this->industries->Clear();
		this->catalog_structures.Clear();
		while(!this->retired_scenery_objects.empty()){const auto removed=this->backend.Objects()->Destroy(this->retired_scenery_objects.back());if(!removed)return removed;this->retired_scenery_objects.pop_back();}
		for(auto &[key,tile]:this->scenery_tiles)for(auto &object:tile.extras)if(object){const auto removed=this->backend.Objects()->Destroy(object);if(!removed)return removed;object={};}
		const auto cleared=this->registry.Clear();if(!cleared)return cleared;
		this->indexed_facilities.clear();
		while(!this->retired_materials.empty()){const auto removed=this->backend.Materials()->Destroy(this->retired_materials.back());if(!removed)return removed;this->retired_materials.pop_back();}
		while(!this->retired_meshes.empty()){const auto removed=this->backend.Meshes()->Destroy(this->retired_meshes.back());if(!removed)return removed;this->retired_meshes.pop_back();}
		this->actors.clear();this->epoch=this->revision=0;
		this->source.reset();this->object_palette.reset();
		this->preparation=0;this->transparency=this->invisibility=0;this->hover.reset();this->diagnostics=false;
		for(auto it=this->assets.begin();it!=this->assets.end();) {
			const auto mesh=this->backend.Meshes()->Destroy(it->second.mesh);if(!mesh)return mesh;
			for(auto material:it->second.materials)if(material) {const auto destroyed=this->backend.Materials()->Destroy(material);if(!destroyed)return destroyed;}
			it=this->assets.erase(it);
		}
		for(auto it=this->facility_assets.begin();it!=this->facility_assets.end();) {
			if(it->second.mesh){const auto removed=this->backend.Meshes()->Destroy(it->second.mesh);if(!removed)return removed;}
			for(auto material:it->second.materials)if(material){const auto removed=this->backend.Materials()->Destroy(material);if(!removed)return removed;}
			it=this->facility_assets.erase(it);
		}
		this->vehicles.clear();
		for(auto it=this->vehicle_assets.begin();it!=this->vehicle_assets.end();) {
			if(it->second.mesh){const auto removed=this->backend.Meshes()->Destroy(it->second.mesh);if(!removed)return removed;it->second.mesh={};}
			for(auto &material:it->second.materials)if(material){const auto removed=this->backend.Materials()->Destroy(material);if(!removed)return removed;material={};}
			it=this->vehicle_assets.erase(it);
		}
		this->scenery_tiles.clear();
		for(auto it=this->scenery_assets.begin();it!=this->scenery_assets.end();) {
			if(it->second.mesh){const auto removed=this->backend.Meshes()->Destroy(it->second.mesh);if(!removed)return removed;it->second.mesh={};}
			for(auto &material:it->second.materials)if(material){const auto removed=this->backend.Materials()->Destroy(material);if(!removed)return removed;material={};}
			it=this->scenery_assets.erase(it);
		}this->scenery_aggregates.clear();this->scenery_failed=false;return Backend::Status::Ok();
	}
	std::vector<std::pair<Backend::MaterialHandle,RenderObjectKey>> IndexedMaterials() const {
		std::vector<std::pair<Backend::MaterialHandle,RenderObjectKey>> out;
		if(!this->thread.Admit("inspection indexed materials") || this->scenery_failed)return out;
		for(const auto key:this->indexed_facilities)if(const auto &asset=this->facility_assets.at(key);!asset.palette)for(auto material:asset.materials)if(material)out.emplace_back(material,key);
		return out;
	}
	struct PaletteMaterial {Backend::MaterialHandle material;RenderObjectKey key;uint8_t palette=0;};
	/** Materials of the drawn vehicles and company buildings with the palette each of them needs. */
	std::vector<PaletteMaterial> PaletteMaterials() const {
		std::vector<PaletteMaterial> out;if(!this->thread.Admit("vehicle materials") || this->scenery_failed)return out;
		std::map<const Asset *,RenderObjectKey> used;for(const auto &[key,asset]:this->vehicles)used.emplace(asset,key);
		for(const auto &[id,asset]:this->vehicle_assets)if(const auto at=used.find(&asset);at!=used.end())for(auto material:asset.materials)if(material)out.push_back({material,at->second,id.second});
		for(const auto key:this->indexed_facilities)if(const auto &asset=this->facility_assets.at(key);asset.palette)for(auto material:asset.materials)if(material)out.push_back({material,key,asset.palette});
		return out;
	}
	std::vector<InspectionProxyView> View() const {
		std::vector<InspectionProxyView> out;if(!this->thread.Admit("inspection proxy view") || this->scenery_failed)return out;
		for(const auto &actor:this->actors)if(auto binding=this->registry.Find(actor.key)) {
			InspectionProxyView view{actor,binding->object,{binding->object}};
			if(const auto tile=this->scenery_tiles.find(actor.key);tile!=this->scenery_tiles.end()) {
				std::copy(tile->second.extras.begin(),tile->second.extras.end(),view.owned_components.begin()+1);
				for(size_t part=0;part<view.owned_components.size();++part)if(view.owned_components[part])view.component_geometry[part]=tile->second.shapes[part]->geometry;
			}else view.component_geometry[0]=actor.geometry?this->Owned(actor.key)->geometry:this->assets.at(actor.kind).geometry;
			out.push_back(std::move(view));
		}
		return out;
	}
	Backend::Result<std::shared_ptr<const InspectionProxyCapture>> Capture(const std::map<uint64_t,std::shared_ptr<const Scene::IndexedCoverage>> &indexed={}) {
		const auto admitted=this->thread.Admit("capture inspection proxies");if(!admitted)return admitted.GetError();
		if(!this->capture_available || this->scenery_failed || !this->source || this->backend.State()!=Backend::LifecycleState::Ready)return Backend::Error(Backend::ErrorCategory::Internal,"inspection capture requires a current Ready scene");
		std::map<uint64_t,std::shared_ptr<const Scene::IndexedCoverage>> consumed;
		std::set<RenderObjectKey> indexed_keys=this->indexed_facilities;for(const auto &[key,asset]:this->vehicles)indexed_keys.insert(key);
		for(const auto key:indexed_keys)if(const auto binding=this->registry.Find(key)) {
			const auto object=this->backend.Objects()->Info(binding->object);if(!object)return object.GetError();const auto material=object.Value().material.Value();
			const auto receipt=indexed.find(material);if(receipt==indexed.end() || !receipt->second)return Backend::Error(Backend::ErrorCategory::InvalidData,"indexed facility coverage receipt missing");consumed.emplace(material,receipt->second);
		}
		if(this->capture && consumed==this->capture_coverage)return this->capture;
		auto captured=std::make_shared<InspectionProxyCapture>();captured->views=this->View();
		size_t facet_count=0;
		for(const auto &view:captured->views)for(size_t part=0;part<view.owned_components.size();++part)if(view.owned_components[part] && view.component_geometry[part])facet_count+=view.component_geometry[part]->indices.size()/3;
		captured->facets.reserve(facet_count);
		for(const auto &view:captured->views) {
			std::array<std::shared_ptr<const Scene::IndexedCoverage>,5> coverage{};
			const auto *asset=this->Owned(view.actor.key);
			if(asset && asset->surface_material) {
				const auto object=this->backend.Objects()->Info(view.object);if(!object)return object.GetError();
				coverage[0]=consumed.at(object.Value().material.Value());
			}
			const auto facets=BuildInspectionFacets(view,coverage);if(!facets)return facets.GetError();
			captured->facets.insert(captured->facets.end(),facets.Value().begin(),facets.Value().end());
		}
		this->capture_coverage=std::move(consumed);this->capture=std::move(captured);return this->capture;
	}
};
}
#endif
