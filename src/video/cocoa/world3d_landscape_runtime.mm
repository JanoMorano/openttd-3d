/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "../../world3d/coordinate.h"
#include "world3d_landscape_runtime.h"
#include "world3d_runtime_owner.h"
#include "world3d_opengfx_atlas.h"
#include "../../world3d/backend/indexed_material_publication.h"
#include "../../world3d/backend/ogre_backend.h"
#include "../../world3d/frontend/render_guard.h"
#include "../../world3d/frontend/terrain_presenter.h"
#include "../../world3d/frontend/water_presenter.h"
#include "../../world3d/frontend/vegetation_presenter.h"
#include "../../world3d/frontend/road_presenter.h"
#include "../../world3d/frontend/rail_presenter.h"
#include "../../world3d/frontend/bridge_presenter.h"
#include "../../world3d/frontend/catalog_ground.h"
#include "../../world3d/frontend/catalog_infrastructure.h"
#include "../../world3d/frontend/signal_presenter.h"
#include "../../world3d/frontend/cloud_presenter.h"
#include "../../world3d/frontend/title_presenter.h"
#include "../../world3d/frontend/sun_light.h"
#include "../../world3d/frontend/scenery_presenter.h"
#include "../../debug.h"
#include "../../settings_type.h"
#include "../../palette_func.h"
#include "../../world3d/frontend/original_placement.h"
#include "../../timer/timer_game_tick.h"
#include "../../world3d/package_root.h"
#include <fstream>
#if defined(__APPLE__)
#import <Cocoa/Cocoa.h>
#else
#include "world3d_platform.h"
#endif
#include "../../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../../world3d/picking/selection_focus.h"
#include "../../world3d/picking/vehicle_inspection.h"
#include "../../window_func.h"
#include "../../window_gui.h"
#include "../../strings_func.h"
#include "../../table/strings.h"
#include "../../safeguards.h"
namespace {
using namespace World3D::Backend;
/** Lifecycle of the resource attachment only. Cocoa retains presentation ownership. */
class BorrowedCompositor final : public IEngineSession {
	World3DRuntimeOwner &owner;uint32_t stages=0;
public:
	explicit BorrowedCompositor(World3DRuntimeOwner &owner):owner(owner) {}
	Status Create(EngineStage,const RendererConfig &,const SurfaceExtent &) override {
		World3DRuntimeCounts counts{};std::string error;
		if(!this->owner.GetCounts(counts,error) || counts.engine!=1 || counts.native_windows!=1)return Failure(ErrorCategory::Internal,"landscape requires existing Cocoa compositor");
		++this->stages;return Status::Ok();
	}
	void Destroy(EngineStage) noexcept override { if(this->stages)--this->stages; }
	Status Resize(const SurfaceExtent &) override { return Failure(ErrorCategory::Unsupported,"Cocoa owns surface recreation"); }
	Status RenderFrame() override { return Failure(ErrorCategory::Unsupported,"Cocoa owns presentation"); }
	Status SetPresenting(bool) override { return Failure(ErrorCategory::Unsupported,"Cocoa owns activation"); }
	uint32_t LiveObjectCount() const override { return this->stages; }
	IMeshStorage *MeshStorage() override { return &this->owner; }
	IMaterialStorage *MaterialStorage() override { return &this->owner; }
	ITextureStorage *TextureStorage() override { return &this->owner; }
	IInstanceStorage *InstanceStorage() override { return &this->owner; }
	IObjectStorage *ObjectStorage() override { return &this->owner; }
	IFrameFence *Fence() override { return &this->owner; }
};
}
struct World3DLandscapeRuntime::Impl {
	World3DRuntimeOwner &owner;
	World3D::Backend::OgreRenderBackend backend;
	std::unique_ptr<World3D::Landscape::LandscapeScene> scene;
	std::unique_ptr<World3D::Picking::InspectionProxyScene> proxies;
	World3D::Landscape::ChunkSelectionBand scenery_selection; ///< Retains the banded selection while the exact view stays inside it.
	std::unique_ptr<World3D::Frontend::SignalPresenter> devices;
	/** Signals of one map chunk as clickable triangles; one signal changing its light must not rebuild those of the whole map. */
	struct DeviceChunk {std::vector<World3D::Frontend::SignalPart> parts;std::shared_ptr<const World3D::Landscape::TerrainMesh> geometry;};
	std::map<std::pair<uint32_t,uint32_t>,DeviceChunk> device_chunks;
	std::shared_ptr<const World3D::Picking::InspectionProxyCapture> presented_capture;
	std::span<const World3D::Picking::InspectionProxyView> PresentedProxies() const { return this->presented_capture?std::span<const World3D::Picking::InspectionProxyView>(this->presented_capture->views):std::span<const World3D::Picking::InspectionProxyView>{}; }
	std::shared_ptr<const World3D::Frontend::VegetationAppearance> vegetation;
	std::vector<World3D::Landscape::LandscapeBatchView> tree_views;
	std::vector<std::shared_ptr<const World3D::Picking::InstancedPicker>> tree_geometry;
	World3D::UI::NativeConstructionPresenter placement_query;
	std::unique_ptr<World3D::UI::ConstructionOverlay> placement_overlay;
	std::optional<World3D::UI::ConstructionPreview> placement_preview;
	TimerGameTick::TickCounter placement_tick=0;
	uint64_t placement_uploads=0;
	bool placement_under=false;
	World3D::Picking::TerrainInspection inspection;
	World3D::Picking::InspectionInput input;
	std::optional<World3D::Picking::InspectionTooltip> published_tooltip;
	uint64_t camera_revision=0;
	uint64_t epoch;
	World3D::Vec3 eye;
	std::shared_ptr<const World3D::Snapshot::WorldSnapshot> prepared_source;
	std::shared_ptr<const World3D::Snapshot::GrassSpriteSource> grass_source;
	World3D::Backend::TextureHandle grass_indices,grass_palette;
	World3D::Backend::TextureHandle catalog_indices;
	/** Settings that the materials are made from; another choice builds the world again. */
	struct Look {uint8_t quality=_settings_client.gui.world3d_texture_quality;bool clouds=_settings_client.gui.world3d_clouds,shine=_settings_client.gui.world3d_water_reflections;bool operator==(const Look &) const=default;};
	const Look look;
	std::unique_ptr<World3D::Frontend::CloudPresenter> clouds;
	std::unique_ptr<World3D::Frontend::TitlePresenter> title; ///< Only behind the main menu.
	World3D::Frontend::WaterLevel water_level;
	std::array<World3D::Backend::TextureHandle,16> catalog_palettes{}; ///< One recoloured palette per company colour.
	std::array<uint64_t,16> catalog_palette_revisions{};
	std::optional<World3D::Snapshot::PaletteSample> grass_sample;
	std::map<uint64_t,std::shared_ptr<const World3D::Scene::IndexedCoverage>> grass_publications;
	std::map<uint64_t,World3D::Backend::IndexedMaterialPublication> grass_native_publications;
	bool MatchesSource(const World3D::Snapshot::WorldSnapshot &root) const {
		return root.world_epoch==this->epoch && (!this->grass_source || (root.indexed_source_epoch==this->grass_source->source_epoch && root.presentation && root.presentation->climate==this->grass_source->climate && root.grass_source && (root.grass_source==this->grass_source || *root.grass_source==*this->grass_source)));
	}
	bool ReadyForPresent() const {
		if(!this->grass_source)return true;
		const auto stamp=World3D::Snapshot::CurrentIndexedSourceStamp();
		return this->prepared_source && this->MatchesSource(*this->prepared_source) && stamp.graphics_ready && stamp.world_epoch==this->epoch && stamp.source_epoch==this->grass_source->source_epoch && stamp.graphics_epoch==this->grass_source->graphics_epoch && World3D::Snapshot::ReadIndexedPalette(stamp.source_epoch).has_value();
	}
	World3D::Backend::Status CommitGrass() {
		using namespace World3D;
		if(!this->grass_source)return Backend::Status::Ok();
		if(!this->ReadyForPresent())return Backend::Failure(Backend::ErrorCategory::InvalidData,"grass presentation source is stale");
		const auto sample=Snapshot::ReadIndexedPalette(this->grass_source->source_epoch);
		if(!sample)return Backend::Failure(Backend::ErrorCategory::InvalidData,"native grass palette unavailable");
		const bool changed=!this->grass_sample || this->grass_sample->palette_revision!=sample->palette_revision;
		Snapshot::PartPaletteContext context;context.source_epoch=sample->source_epoch;context.draw_mode=Snapshot::IndexedDrawMode::Normal;
		for(size_t i=0;i<context.remap.size();++i)context.remap[i]=uint8_t(i);
		if(changed) {
			const auto lut=Scene::ResolveIndexedPalette(*sample,context);if(!lut)return lut.GetError();
			const auto updated=this->backend.Textures()->Update(this->grass_palette,{256,1,Scene::TextureFormat::RGBA8_sRGB,{lut.Value().rgba.begin(),lut.Value().rgba.end()}});if(!updated)return updated;
			this->grass_native_publications.clear();
		}
		std::set<uint64_t> live;
		std::set<uint64_t> live_native;
		const auto publish=[&](Backend::MaterialHandle material,RenderObjectKey key,Snapshot::PartPaletteContext context)->Backend::Status {
			if(!live.insert(material.Value()).second)return Backend::Status::Ok();
			const auto native=this->backend.Materials()->NativeTokenForSubmission(material);if(!native)return native.GetError();
			live_native.insert(native.Value());
			auto receipt=this->grass_native_publications.find(native.Value());
			if(receipt==this->grass_native_publications.end()) {
				context.key=key;
				const auto created=Backend::BuildIndexedMaterialPublication(*this->backend.Materials(),*this->backend.Textures(),material,*sample,context,this->grass_source->source_epoch);if(!created)return created.GetError();
				const auto published=this->owner.PublishIndexedMaterialCoverage(created.Value().native_material,sample->source_epoch,sample->palette_revision,context.remap_revision);if(!published)return published;
				receipt=this->grass_native_publications.emplace(native.Value(),created.Value()).first;
			}
			this->grass_publications[material.Value()]=receipt->second.coverage;
			return Backend::Status::Ok();
		};
		for(const auto &view:this->scene->View())if(view.ready && view.grass_gpu && view.grass_geometry && !view.grass_geometry->faces.empty()){const auto status=publish(view.grass_gpu->material,view.grass_geometry->faces.front().owner,context);if(!status)return status;}
		if(this->catalog_indices) {
			// Any tile may name a material that the whole map shares.
			const RenderObjectKey ground=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0);
			for(const auto &view:this->scene->View())for(const size_t part:{1,2})if(view.ready && view.gpu[part] && view.geometry[part] && !view.geometry[part]->faces.empty()){const auto status=publish(view.gpu[part]->material,view.geometry[part]->faces.front().owner,context);if(!status)return status;}
			for(const auto material:this->scene->TreeMaterials())if(material){const auto status=publish(material,ground,context);if(!status)return status;}
			if(this->devices && this->devices->Picture()){const auto status=publish(this->devices->Picture(),ground,context);if(!status)return status;}
		}
		for(const auto &[material,key]:this->proxies->IndexedMaterials()){const auto status=publish(material,key,context);if(!status)return status;}
		for(const auto &[material,key,palette]:this->proxies->PaletteMaterials()) {
			auto recolour=context;
			if(palette) {
				// The native company recolour changes exactly the eight shades of the first company colour.
				recolour.draw_mode=Snapshot::IndexedDrawMode::ColourRemap;recolour.remap_revision=palette;
				for(uint8_t shade=0;shade<8;++shade)recolour.remap[0xC6+shade]=GetColourGradient(static_cast<Colours>(palette-1),static_cast<Shade>(shade)).p;
				if(auto &revision=this->catalog_palette_revisions[palette-1];revision!=sample->palette_revision) {
					const auto lut=Scene::ResolveIndexedPalette(*sample,recolour);if(!lut)return lut.GetError();
					const auto updated=this->backend.Textures()->Update(this->catalog_palettes[palette-1],{256,1,Scene::TextureFormat::RGBA8_sRGB,{lut.Value().rgba.begin(),lut.Value().rgba.end()}});if(!updated)return updated;
					revision=sample->palette_revision;
				}
			}
			const auto status=publish(material,key,recolour);if(!status)return status;
		}
		std::erase_if(this->grass_publications,[&](const auto &entry){return !live.contains(entry.first);});
		std::erase_if(this->grass_native_publications,[&](const auto &entry){return !live_native.contains(entry.first);});
		this->grass_sample=*sample;
		return this->ReadyForPresent()?Backend::Status::Ok():Backend::Failure(Backend::ErrorCategory::InvalidData,"grass source changed during publication");
	}
	void CloseTooltip() {
		auto *main=FindWindowById(WindowClass::MainWindow,0);
		if(this->published_tooltip && main)if(auto *tip=FindWindowById(WindowClass::ToolTips,0);tip && tip->parent==main)tip->Close();
		this->published_tooltip.reset();
	}
	Impl(World3DRuntimeOwner &owner,const World3D::Backend::SurfaceExtent &extent,std::shared_ptr<const World3D::Snapshot::WorldSnapshot> root):owner(owner),backend(std::make_unique<BorrowedCompositor>(owner),{}),epoch(root->world_epoch),prepared_source(root) {
		const auto ready=this->backend.Initialize(extent);if(!ready)throw std::runtime_error(ready.GetError().DebugMessage());
		std::string error;if(!owner.SetLandscape(true,error))throw std::runtime_error(error);
		std::optional<World3D::Frontend::RailFacilityAppearance> facility_art;
		std::optional<World3D::Frontend::RoadFacilityAppearance> road_facility_art;
		std::optional<World3D::Frontend::WaterAirFacilityAppearance> water_air_facility_art;
		std::optional<World3D::Frontend::TownAppearance> town_art;
		std::optional<World3D::Frontend::IndustryAppearance> industry_art;
		std::optional<World3D::Frontend::ObjectAppearance> object_art;
		std::optional<World3D::Frontend::SceneryAppearance> scenery_art;
		std::shared_ptr<const World3D::Frontend::FacilitySurfaceAtlas> facility_surfaces;
		std::shared_ptr<const World3D::Frontend::CatalogArt> catalog_art;
		const char *no_trees=std::getenv("WORLD3D_DIAGNOSTIC_NO_TREES");
#if defined(__APPLE__)
		const bool render_trees=!(no_trees && std::string_view(no_trees)=="1") && ![[NSBundle.mainBundle objectForInfoDictionaryKey:@"World3DDiagnosticNoTrees"] boolValue];
		const std::string executable=NSBundle.mainBundle.executablePath.fileSystemRepresentation;
#else
		const bool render_trees=!(no_trees && std::string_view(no_trees)=="1");
		const std::string executable=World3DExecutablePath();
#endif
		try {
			if (World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled()) {
				using namespace World3D;
				PackageRootResolver package;
				if(!PackageRootResolver::FromExecutable(executable,package,error)) throw std::runtime_error(error);
				const auto stamp=Snapshot::CurrentIndexedSourceStamp();
				if(!root->grass_source || !root->presentation || !stamp.graphics_ready || stamp.world_epoch!=root->world_epoch || stamp.source_epoch!=root->indexed_source_epoch || stamp.graphics_epoch!=root->grass_source->graphics_epoch || root->presentation->climate!=root->grass_source->climate)throw std::runtime_error("native grass source does not match world");
				const auto atlas=LoadOpenGfxAtlas(package);if(!atlas)throw std::runtime_error(atlas.GetError().DebugMessage());
				const auto patch=AdmitGrassAtlas(atlas.Value(),*root->grass_source,root->indexed_source_epoch);if(!patch)throw std::runtime_error(patch.GetError().DebugMessage());
				this->grass_source=root->grass_source;
				const auto indices=this->backend.Textures()->Create(atlas.Value().indices,false);if(!indices)throw std::runtime_error(indices.GetError().DebugMessage());this->grass_indices=indices.Value();
				// Initial zero LUT cannot be presented; Commit requires the sole native palette delivery.
				const auto lut=this->backend.Textures()->Create({256,1,Scene::TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(1024)},true);if(!lut)throw std::runtime_error(lut.GetError().DebugMessage());this->grass_palette=lut.Value();
				Scene::MaterialDescriptor grass_material;grass_material.roughness=1;grass_material.texture=this->grass_indices;grass_material.palette_texture=this->grass_palette;
				Landscape::GrassTerrainPainter grass{this->grass_source,patch.Value().uv_rect,grass_material};
				const auto read=[&](const char *name) {
					std::filesystem::path path;
					if(!package.Resolve(std::string("Resources/World3D/")+name,path,error)) throw std::runtime_error(error);
					const auto size=std::filesystem::file_size(path);
					if(!size || size>192*1024*1024) throw std::runtime_error("voxel world asset exceeds byte bound");
					std::ifstream file(path,std::ios::binary);std::string bytes(size,'\0');
					if(!file.read(bytes.data(),bytes.size())) throw std::runtime_error("voxel world asset read failed");
					return bytes;
				};
				const auto terrain=Frontend::ReadTerrainAppearance(read("terrain.vox.json"));
				const auto water=Frontend::ReadWaterAppearance(read("water.vox.json"));
				std::shared_ptr<const Frontend::VegetationAppearance> trees;
				if(render_trees) {const std::array<std::string,3> packs{read("trees-lod0.pack.json"),read("trees-lod1.pack.json"),read("trees-lod2.pack.json")};const auto loaded=Frontend::ReadVegetationAppearance(read("trees.mapping.json"),{packs[0],packs[1],packs[2]});if(!loaded)throw std::runtime_error("packaged tree appearance rejected");trees=loaded.Value();}
				const auto road=Frontend::ReadRoadAppearance(read("road.vox.json"));
				const auto rail=Frontend::ReadRailAppearance(read("rail.vox.json"));
				const auto bridge=Frontend::ReadBridgeAppearance(read("bridges.vox.json"));
				const auto facilities=Frontend::ReadRailFacilityAppearance(read("rail-facilities.vox.json"));
				const auto road_facilities=Frontend::ReadRoadFacilityAppearance(read("road-facilities.vox.json"));
				const auto water_air_facilities=Frontend::ReadWaterAirFacilityAppearance(read("water-air-facilities.vox.json"));
				const auto towns=Frontend::ReadTownAppearance(read("towns.vox.json"));
				const auto industries=Frontend::ReadIndustryAppearance(read("industries.vox.json"));
				const auto objects=Frontend::ReadObjectAppearance(read("objects.vox.json"));
				const auto scenery=Frontend::ReadSceneryAppearance(read("scenery.vox.json"));
				if(!terrain || !water || !road || !rail || !bridge || !facilities || !road_facilities || !water_air_facilities || !towns || !industries || !objects || !scenery) throw std::runtime_error("packaged voxel world appearance rejected");
				facility_art=facilities.Value();
				road_facility_art=road_facilities.Value();
				water_air_facility_art=water_air_facilities.Value();
				town_art=towns.Value();
				industry_art=industries.Value();
				object_art=objects.Value();
				const auto surfaces=AdmitFacilityAtlas(atlas.Value(),object_art->surfaces,grass_material);if(!surfaces)throw std::runtime_error(surfaces.GetError().DebugMessage());
				facility_surfaces=std::make_shared<const Frontend::FacilitySurfaceAtlas>(surfaces.Value());
				scenery_art=scenery.Value();
				Scene::TextureDescriptor picture_set;std::string models="catalog.pack";
				if(this->look.quality) {
					// Medium is Ultra without its largest step, so two files serve three qualities.
					const bool high=this->look.quality==2;std::filesystem::path path;
					if(package.Resolve(std::string("Resources/World3D/")+(high?"catalog-hires-15x.tex":"catalog-hires-2x.tex"),path,error)) {
						const auto loaded=Content::ReadCatalogPictures(path,this->look.quality==1?1:0);if(!loaded)throw std::runtime_error(loaded.GetError().DebugMessage());
						picture_set=loaded.Value();models="catalog-hires.pack";
					} else Debug(Facility::Driver,Severity::Error,"[world3d] 32-bit textures are not installed, the original ones are used");
				}
				const auto pack=Content::ReadCatalogPack(read(models.c_str()));if(!pack)throw std::runtime_error(pack.GetError().DebugMessage());
				const auto catalog=std::make_shared<Frontend::CatalogArt>();catalog->pack=pack.Value();
				const auto pictures=this->backend.Textures()->Create(picture_set.bytes.empty()?pack.Value()->indices:picture_set,false);picture_set={};if(!pictures)throw std::runtime_error(pictures.GetError().DebugMessage());this->catalog_indices=pictures.Value();
				// The pictures already contain their shading, so the world light must not add another one.
				Scene::MaterialDescriptor picture;picture.mode=Scene::MaterialMode::Emissive;picture.roughness=1;picture.cloud_shadow=this->look.clouds;picture.water_shine=this->look.shine;picture.texture=this->catalog_indices;picture.palette_texture=this->grass_palette;
				catalog->materials[0]=picture;
				for(size_t i=0;i<this->catalog_palettes.size();++i) {
					const auto colour=this->backend.Textures()->Create({256,1,Scene::TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(1024)},true);if(!colour)throw std::runtime_error(colour.GetError().DebugMessage());
					this->catalog_palettes[i]=picture.palette_texture=colour.Value();catalog->materials[i+1]=picture;
				}
				catalog_art=catalog;
				if(trees && !(trees=Frontend::CatalogVegetation(*trees,*catalog->pack)))throw std::runtime_error("catalog trees rejected");
				this->vegetation=trees;
				Landscape::TerrainPainter paint=[art=terrain.Value()](const auto &input,const auto &raw,uint8_t climate) {
					const auto styled=Frontend::PaintVoxelTerrain(input,raw,climate,art);const auto wet=styled?Frontend::MaskWetTerrain(input,*styled):styled;return wet?Frontend::MaskCatalogTunnelPortals(input,*wet):wet;
				};
				const auto ground=Frontend::CatalogGround::Of(catalog->pack);if(!ground)throw std::runtime_error("catalog ground rejected");
				grass.material=catalog->materials[0];grass.partition=[ground](const auto &input,const auto &mesh,uint8_t climate){return ground->Terrain(input,mesh,climate);};
				Landscape::WaterPainter wet{[art=water.Value(),ground](const auto &input){const auto shape=Frontend::BuildVoxelWater(input,art);return shape?ground->Water(input,*shape):shape;},catalog->materials[0]};
				const auto &material=catalog->materials[0];
				std::optional<Landscape::VegetationPainter> forest;
				if(trees)forest=Landscape::VegetationPainter{[art=trees](const auto &input,uint8_t climate){return Frontend::BuildVoxelVegetation(input,climate,*art);},trees->models,material};
				Landscape::RoadPainter pavement{[pack=catalog->pack](const auto &input){return Frontend::BuildCatalogInfrastructure(input,*pack);},material};
				this->scene=std::make_unique<Landscape::LandscapeScene>(this->backend,std::move(root),256,std::move(paint),std::move(wet),std::move(forest),std::move(pavement),std::move(grass),render_trees);
			} else this->scene=std::make_unique<World3D::Landscape::LandscapeScene>(this->backend,std::move(root),256,World3D::Landscape::TerrainPainter{},std::optional<World3D::Landscape::WaterPainter>{},std::optional<World3D::Landscape::VegetationPainter>{},std::optional<World3D::Landscape::RoadPainter>{},std::optional<World3D::Landscape::GrassTerrainPainter>{},render_trees);
			this->proxies=std::make_unique<World3D::Picking::InspectionProxyScene>(this->backend,World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled(),std::move(facility_art),std::move(road_facility_art),std::move(water_air_facility_art),std::move(town_art),std::move(industry_art),std::move(object_art),std::move(scenery_art),std::move(facility_surfaces),catalog_art);
			if(World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled()) {
				this->placement_overlay=std::make_unique<World3D::UI::ConstructionOverlay>(this->backend);
				this->devices=std::make_unique<World3D::Frontend::SignalPresenter>(this->backend,catalog_art);
				if(this->look.clouds)this->clouds=std::make_unique<World3D::Frontend::CloudPresenter>(this->backend);
			}
		}
		catch(...) { std::string ignored;owner.SetLight(0,{},ignored);owner.SetLandscape(false,error);throw; }
	}
	~Impl() {
		this->CloseTooltip();
		this->placement_overlay.reset();
		this->devices.reset();
		this->clouds.reset();
		this->title.reset();
		this->proxies.reset();this->scene.reset();this->grass_publications.clear();this->grass_native_publications.clear();
		if(this->grass_palette)this->backend.Textures()->Destroy(this->grass_palette);
		if(this->grass_indices)this->backend.Textures()->Destroy(this->grass_indices);
		for(const auto palette:this->catalog_palettes)if(palette)this->backend.Textures()->Destroy(palette);
		if(this->catalog_indices)this->backend.Textures()->Destroy(this->catalog_indices);
		std::string error;this->owner.SetLight(0,{},error);
		this->backend.Shutdown();this->owner.SetLandscape(false,error);
	}
};
World3DLandscapeRuntime::World3DLandscapeRuntime(World3DRuntimeOwner &owner,const World3D::Backend::SurfaceExtent &extent,std::shared_ptr<const World3D::Snapshot::WorldSnapshot> root):impl(std::make_unique<Impl>(owner,extent,std::move(root))) {}
World3DLandscapeRuntime::~World3DLandscapeRuntime()=default;
World3D::Backend::Status World3DLandscapeRuntime::Prepare(std::shared_ptr<const World3D::Snapshot::WorldSnapshot> root,const World3D::CameraMatrices &camera,bool inspection) {
	if(!root || !this->impl->MatchesSource(*root))return World3D::Backend::Failure(World3D::Backend::ErrorCategory::InvalidData,"landscape source changed before preparation");
	this->impl->prepared_source=root;
	const auto effect=this->impl->input.Highlight();const auto hover=this->impl->scene->SetHover(effect);if(!hover)return hover;
	/* Reuse the established live-edit fence: changed displayed batches must
	 * match this native tick before its next frame. Initial streaming stays async. */
	const auto prepared=World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled()?this->impl->scene->UpdateEdits(root,camera):this->impl->scene->Prepare(root,camera);if(!prepared)return prepared;
	World3D::Frontend::DevicePalette palette;
	for(unsigned i=0;i<palette.size();++i) {
		const auto colour=_cur_palette.palette[GetColourGradient(static_cast<Colours>(i),Shade::Normal).p];
		palette[i]={colour.r/255.f,colour.g/255.f,colour.b/255.f,1};
		for(unsigned c=0;c<3;++c){auto &v=palette[i][c];v=v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);}
	}
	if(this->impl->devices) {
		const auto milliseconds=std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
		const auto updated=this->impl->devices->Update(*root,palette,milliseconds);if(!updated)return updated;
	}
	const bool menu_world=_game_mode==GameMode::Menu && World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled();
	if(this->impl->clouds && menu_world)this->impl->clouds->Clear(); // They would cover the name; their shadows and reflections stay.
	else if(this->impl->clouds) {
		const auto drifted=this->impl->clouds->Update(std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(),camera.position,float(root->width),float(root->height));if(!drifted)return drifted;
	}
	if(menu_world) {
		if(!this->impl->title)this->impl->title=std::make_unique<World3D::Frontend::TitlePresenter>(this->impl->backend);
		const Window *menu=FindWindowById(WindowClass::SelectGame,0);const float height=float(_screen.height),top=std::clamp(menu?menu->top/height:.18f,.08f,.3f); // The name fills the room above the menu.
		const auto placed=this->impl->title->Update(camera,{top*.5f,top*.62f,.8f*_screen.width/height});if(!placed)return placed;
	} else this->impl->title.reset();
	this->impl->eye=camera.position;
	World3D::Frontend::GeometryView geometry_view;geometry_view.camera=camera.position;geometry_view.object_view_projection=camera.view_projection;
	// Admit a tenth of the clip volume beyond the exact view so panning reuses the built set instead of rebuilding every frame.
	geometry_view.admission_margin=.1;
	const auto *visible=this->impl->scenery_selection.Select(camera,World3D::ClipDepth::ZeroToOne,root->width,root->height,0,World3D::Coordinate::MAX_WORLD_HEIGHT,geometry_view.admission_margin);
	if(!visible)return World3D::Backend::Failure(World3D::Backend::ErrorCategory::InvalidData,"scenery camera selection rejected");
	geometry_view.scenery_chunks.emplace();
	for(const auto &chunk:*visible)geometry_view.scenery_chunks->emplace(chunk.key.x,chunk.key.y);
	const auto actors=this->impl->proxies->Update(root,inspection,effect,&palette,geometry_view);if(!actors)return actors;
	if(this->impl->placement_overlay) {
		const auto intent=World3D::Frontend::ReadOriginalPlacementIntent(root->world_epoch);
		const auto &shown=this->impl->inspection.Frame();
		if(!intent || !shown.source || shown.source->world_epoch!=root->world_epoch) {
			if(this->impl->placement_preview) {const auto cleared=this->impl->placement_overlay->Clear();if(!cleared)return cleared;this->impl->placement_preview.reset();}
		} else {
			const auto uploads=this->impl->scene->Statistics().uploads;
#if defined(__APPLE__)
			const bool under=([NSEvent modifierFlags]&NSEventModifierFlagOption)!=0;
#else
			const bool under=World3DAltPressed();
#endif
			const auto &old=this->impl->placement_preview;
			if(!old || old->intent!=*intent || old->stamp.surface_generation!=shown.generation || old->stamp.scene_revision!=root->revision || this->impl->placement_tick!=TimerGameTick::counter || this->impl->placement_uploads!=uploads || this->impl->placement_under!=under) {
				std::vector<World3D::Frontend::PresentedPickTriangle> facets;
				for(const auto &view:this->impl->scene->View())if(view.ready)for(const auto &geometry:{view.geometry[0],view.geometry[1],view.geometry[2],view.grass_geometry})if(geometry) {
					const auto &mesh=*geometry;
					for(size_t face=0;face<mesh.faces.size();++face)if(!mesh.faces[face].wall) {
						const auto &source=mesh.faces[face];World3D::Frontend::PresentedPickTriangle triangle;
						if(source.role==World3D::Landscape::SurfaceRole::Bridge && !World3D::Picking::AdmitBridgeLevel(*root->presentation,under))continue;
						triangle.key=source.owner;triangle.tile={source.x,source.y};triangle.layer=World3D::Picking::PickLayer::Terrain;
						for(unsigned corner=0;corner<3;++corner)triangle.positions[corner]=mesh.vertices[mesh.indices[face*3+corner]].position;
						facets.push_back(triangle);
					}
				}
				const auto preview=this->impl->placement_query.Query(*intent,{shown.generation,root->revision,root->world_epoch},facets);
				if(!preview)return preview.GetError();
				const auto placed=this->impl->placement_overlay->Replace(preview.Value());if(!placed)return placed;
				this->impl->placement_preview=preview.Value();this->impl->placement_tick=TimerGameTick::counter;this->impl->placement_uploads=uploads;this->impl->placement_under=under;
			}
		}
	}
	return World3D::Backend::Status::Ok();
}
World3D::Backend::Status World3DLandscapeRuntime::Commit() {
	const auto status=this->impl->scene->Commit();if(!status)return status;
	if(this->impl->catalog_indices) {
		std::optional<float> level;
		if(this->impl->look.shine) {
			std::vector<std::shared_ptr<const World3D::Landscape::TerrainMesh>> water;
			for(const auto &view:this->impl->scene->View())if(view.ready && view.gpu[1])water.push_back(view.geometry[1]);
			level=this->impl->water_level.Update(water,this->impl->eye);
		}
		std::string error;if(!this->impl->owner.SetLight(_settings_client.gui.world3d_shadows,level,error))return World3D::Backend::Failure(World3D::Backend::ErrorCategory::Internal,error);
	}
	return this->impl->CommitGrass();
}
World3D::Landscape::LandscapeSceneStats World3DLandscapeRuntime::Statistics() const { return this->impl->scene->Statistics(); }
const World3D::Picking::TerrainInspectionFrame &World3DLandscapeRuntime::InspectionFrame() const {return this->impl->inspection.Frame();}
World3DInspectionFeedback World3DLandscapeRuntime::InspectionFeedback() const {return {this->impl->input.Hover(),this->impl->input.Tooltip(),this->impl->inspection.Selected(),bool(this->impl->input.Highlight())};}
const std::optional<World3D::UI::ConstructionPreview> &World3DLandscapeRuntime::ConstructionPreview() const {return this->impl->placement_preview;}
uint64_t World3DLandscapeRuntime::Epoch() const { return this->impl->epoch; }
bool World3DLandscapeRuntime::MatchesSource(const World3D::Snapshot::WorldSnapshot &root) const {return this->impl->look==Impl::Look{} && this->impl->MatchesSource(root);}
bool World3DLandscapeRuntime::ReadyForPresent() const {return this->impl->ReadyForPresent();}
void World3DLandscapeRuntime::CaptureInspection(World3D::Picking::TerrainInspectionFrame frame) {
	const auto &old=this->impl->inspection.Frame();
	if(!old.source || old.camera.view_projection.values!=frame.camera.view_projection.values || old.extent!=frame.extent || old.generation!=frame.generation ||
		std::tie(old.viewport.left,old.viewport.top,old.viewport.width,old.viewport.height)!=std::tie(frame.viewport.left,frame.viewport.top,frame.viewport.width,frame.viewport.height))++this->impl->camera_revision;
	if(World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled()) {
		const auto captured=this->impl->proxies->Capture(this->impl->grass_publications);
		if(!captured)throw std::runtime_error(captured.GetError().DebugMessage());
		this->impl->presented_capture=captured.Value();
		frame.exact_objects=true;
		frame.shared_object_facets=std::shared_ptr<const std::vector<World3D::Picking::InspectionFacet>>(captured.Value(),&captured.Value()->facets);
	} else {
		auto captured=std::make_shared<World3D::Picking::InspectionProxyCapture>();
		captured->views=this->impl->proxies->View();
		this->impl->presented_capture=std::move(captured);
	}
	const auto views=this->impl->scene->View();
	for(const auto &view:views)if(view.ready)for(size_t part=0;part<3;++part)if(view.gpu[part] && view.geometry[part])frame.meshes.push_back(view.geometry[part]);
	for(const auto &view:views)if(view.ready && view.grass_gpu && view.grass_geometry) {
		const auto receipt=this->impl->grass_publications.find(view.grass_gpu->material.Value());
		if(receipt==this->impl->grass_publications.end())throw std::runtime_error("presented grass coverage receipt missing");
		frame.indexed_terrain.push_back({view.grass_geometry,receipt->second});
	}
	if(this->impl->devices) {
		const auto shown=[](const auto &a,const auto &b){return a.key==b.key && a.slot==b.slot && a.model==b.model && a.instance.transform==b.instance.transform;};
		std::map<std::pair<uint32_t,uint32_t>,std::vector<const World3D::Frontend::SignalPart *>> chunks;const uint32_t width=frame.source->width;
		for(const auto &part:this->impl->devices->View())chunks[{uint32_t(part.key.authoritative_id%width/16),uint32_t(part.key.authoritative_id/width/16)}].push_back(&part);
		std::erase_if(this->impl->device_chunks,[&](const auto &entry){return !chunks.contains(entry.first);});
		const auto &cube=this->impl->devices->Geometry();
		for(const auto &[address,parts]:chunks) {
			auto &chunk=this->impl->device_chunks[address];
			if(!chunk.geometry || !std::ranges::equal(parts,chunk.parts,[&](const auto *a,const auto &b){return shown(*a,b);})) {
				auto geometry=std::make_shared<World3D::Landscape::TerrainMesh>();chunk.parts.clear();
				for(const auto *each:parts) {
					const auto &part=*each;chunk.parts.push_back(part);
					for(size_t face=0,count=part.model?part.model->body.indices.size():cube.indices.size();face<count;face+=3) {
						std::array<World3D::Vec3,3> points;const auto &m=part.instance.transform;
						for(unsigned c=0;c<3;++c){const auto p=part.model?part.model->body.vertices[part.model->body.indices[face+c]].position:cube.positions[cube.indices[face+c]];points[c]={m[0]*p.x+m[1]*p.y+m[2]*p.z+m[3],m[4]*p.x+m[5]*p.y+m[6]*p.z+m[7],m[8]*p.x+m[9]*p.y+m[10]*p.z+m[11]};}
						const auto a=points[0],b=points[1],c=points[2];const World3D::Vec3 u{b.x-a.x,b.y-a.y,b.z-a.z},v{c.x-a.x,c.y-a.y,c.z-a.z};
						const auto normal=World3D::Landscape::PackTerrainNormal({u.y*v.z-u.z*v.y,u.z*v.x-u.x*v.z,u.x*v.y-u.y*v.x});if(!normal && part.model)continue;if(!normal)throw std::runtime_error("invalid displayed device face");
						geometry->faces.push_back({part.key,uint32_t(part.key.authoritative_id%width),uint32_t(part.key.authoritative_id/width),World3D::Landscape::UnpackTerrainNormal(*normal)->y<.1f});
						for(const auto p:points){World3D::Landscape::TerrainVertex vertex;vertex.position=p;vertex.normal=*normal;vertex.uv={p.x,p.z};vertex.tint={255,255,255,255};geometry->indices.push_back(uint32_t(geometry->vertices.size()));geometry->vertices.push_back(vertex);}
					}
				}
				chunk.geometry=std::move(geometry);
			}
			if(!chunk.geometry->indices.empty())frame.meshes.push_back(chunk.geometry);
		}
	}
	if(this->impl->vegetation) {
		bool same=views.size()==this->impl->tree_views.size();
		for(size_t i=0;same && i<views.size();++i) {
			const auto &a=views[i], &b=this->impl->tree_views[i];
			same=a.batch==b.batch && a.ready==b.ready && a.data==b.data && a.tree_lod==b.tree_lod && a.tree_batches==b.tree_batches;
		}
		if(!same) {
			this->impl->tree_geometry.clear();
			for(const auto &view:views)if(view.ready)for(size_t group=0;group<view.tree_batches.size();++group) {
				if(!view.tree_batches[group])continue;
				const auto instances=this->impl->backend.Instances()->Info(view.tree_batches[group]);
				if(!instances)throw std::runtime_error("displayed tree instance batch missing");
				std::vector<World3D::Picking::InstancedPicker::Instance> trees;
				for(const auto &instance:instances.Value().instances) {
					const World3D::RenderObjectKey key{World3D::RenderObjectCategory(instance.object_id[0]),instance.object_id[1],uint64_t(instance.object_id[2])|uint64_t(instance.object_id[3])<<32};
					trees.push_back({key,{key.authoritative_id%frame.source->width,key.authoritative_id/frame.source->width},instance.transform});
				}
				auto picker=World3D::Picking::InstancedPicker::Build(this->impl->vegetation->models.at(group/4).at(view.tree_lod),std::move(trees));if(!picker)throw std::runtime_error("displayed trees cannot be picked");
				this->impl->tree_geometry.push_back(std::make_shared<const World3D::Picking::InstancedPicker>(std::move(*picker)));
			}
			this->impl->tree_views=views;
		}
		frame.instanced=this->impl->tree_geometry;
	}
	this->impl->inspection.Present(std::move(frame));
	const auto selected=this->impl->inspection.Selected();
	if(selected && selected->key.category==World3D::RenderObjectCategory::Vehicle)this->impl->inspection.RefreshSelection(this->impl->epoch,[&](World3D::RenderObjectKey key)->std::optional<World3D::Picking::PickBound> {
		if(World3D::Snapshot::CurrentSourceKey(key.category,key.authoritative_id)!=key)return {};
		for(const auto &proxy:this->impl->PresentedProxies())if(proxy.actor.pick.key==key)return proxy.actor.pick;
		return {};
	});
}
std::vector<World3D::Picking::InspectionProxyView> World3DLandscapeRuntime::InspectionProxies() const {const auto views=this->impl->PresentedProxies();return {views.begin(),views.end()};}
std::optional<World3D::Bounds3> World3DLandscapeRuntime::SelectionBounds() const {
	std::vector<World3D::Picking::PickBound> actors;for(const auto &proxy:this->impl->PresentedProxies())actors.push_back(proxy.actor.pick);
	return World3D::Picking::SelectionFocusBounds(this->impl->inspection.Selected(),actors,[&](World3D::RenderObjectKey key)->std::optional<World3D::RenderObjectKey> {
		if(World3D::Snapshot::CurrentSourceKey(key.category,key.authoritative_id)!=key)return {};
		return key.category==World3D::RenderObjectCategory::Vehicle?World3D::Picking::ResolveVehiclePrimaryKey(key,this->impl->epoch):std::optional(key);
	});
}
std::optional<World3D::Picking::PickResult> World3DLandscapeRuntime::PickScene(World3D::Backend::DrawablePoint point,const World3D::Backend::SurfaceExtent &extent,uint32_t width,uint32_t height,uint64_t generation,
	const std::shared_ptr<const World3D::Snapshot::WorldSnapshot> &current,bool under) const {
	std::vector<World3D::Picking::PickBound> bounds;
	for(const auto &proxy:this->impl->PresentedProxies())if(current && current->presentation && World3D::Picking::AdmitVisiblePick(proxy.actor.pick,proxy.actor.transparency,*current->presentation,under))bounds.push_back(proxy.actor.pick);
	return this->impl->inspection.Pick(point,extent,width,height,generation,current,{World3D::Backend::PointerConsumer::World},false,bounds,under);
}
void World3DLandscapeRuntime::SelectScene(const World3D::Picking::PickResult &hit,bool valid) {
	this->impl->inspection.ClearSelection();
	if(valid && hit.route_surface){this->impl->inspection.SelectRoute(this->impl->epoch,hit);return;}
	if(valid)for(const auto &proxy:this->impl->PresentedProxies())if(proxy.actor.pick.key==hit.key && proxy.actor.pick.tile==hit.tile) {
		this->impl->inspection.SelectPresentedBound(this->impl->epoch,hit,proxy.actor.pick);break;
	}
}
std::optional<World3D::Picking::PickTile> World3DLandscapeRuntime::InspectTerrain(World3D::Backend::DrawablePoint point,const World3D::Backend::SurfaceExtent &extent,uint32_t width,uint32_t height,uint64_t generation,
	const std::shared_ptr<const World3D::Snapshot::WorldSnapshot> &current,bool under) {
	return this->impl->inspection.Click(point,extent,width,height,generation,current,{World3D::Backend::PointerConsumer::World},false,under);
}

void World3DLandscapeRuntime::UpdateInput(uint64_t now,World3D::Picking::InspectionInputFrame frame,const World3D::Backend::PointerCaptureController &capture,
	const World3D::Backend::SurfaceExtent &extent,uint32_t width,uint32_t height,uint64_t generation,const std::shared_ptr<const World3D::Snapshot::WorldSnapshot> &current) {
	using namespace World3D;
	const auto &presented=this->impl->inspection.Frame();frame.sample.scene_revision=presented.source?presented.source->revision:0;frame.sample.camera_revision=this->impl->camera_revision;
	const auto canvas=Backend::GuiCanvasCoordinates(extent,width,height);
	if(!canvas || !current || current->world_epoch!=this->impl->epoch)frame.blocked=true;
	this->impl->input.Update(now,frame,capture,[&](Backend::LogicalPoint point)->std::optional<Picking::PickResult> {
		if(!canvas)return {};const auto hit=this->PickScene(Backend::ToDrawable(point,*canvas),extent,width,height,generation,current,frame.under);
		return hit && Snapshot::CurrentSourceKey(hit->key.category,hit->key.authoritative_id)==hit->key?hit:std::nullopt;
	},[&](RenderObjectKey key){return Picking::ReadInspectionTooltip(key,this->impl->epoch);});
	const auto &next=this->impl->input.Tooltip();auto *main=FindWindowById(WindowClass::MainWindow,0);auto *tip=FindWindowById(WindowClass::ToolTips,0);
	if(!next || !main) {this->impl->CloseTooltip();return;}
	if(tip && tip->parent!=main) {this->impl->published_tooltip.reset();return;}
	if(next!=this->impl->published_tooltip || !tip) {GuiShowTooltips(main,GetEncodedString(STR_JUST_RAW_STRING,next->text),TooltipCloseCondition::None);this->impl->published_tooltip=next;}
}
void World3DLandscapeRuntime::ToggleHover() {this->impl->input.ToggleHighlight();}

std::optional<World3D::RenderObjectKey> World3DLandscapeRuntime::Navigate(World3D::Picking::SelectionAction action) {
	using namespace World3D;using namespace World3D::Picking;
	const auto &frame=this->impl->inspection.Frame();if(!frame.source || frame.source->world_epoch!=this->impl->epoch)return {};
	const auto live=[&](RenderObjectKey key){return Snapshot::CurrentSourceKey(key.category,key.authoritative_id)==key;};
	const auto &selected=this->impl->inspection.Selected();const auto current=selected && live(selected->key)?std::optional(selected->key):std::nullopt;
	if(action==SelectionAction::Activate || action==SelectionAction::Focus)return SelectionNavigationTarget({},current,action);
	std::map<RenderObjectKey,PickBound> bounds;
	const auto expand=[](Bounds3 &a,Vec3 p) {a.min={std::min(a.min.x,p.x),std::min(a.min.y,p.y),std::min(a.min.z,p.z)};a.max={std::max(a.max.x,p.x),std::max(a.max.y,p.y),std::max(a.max.z,p.z)};};
	auto terrain_meshes=frame.meshes;for(const auto &part:frame.indexed_terrain)terrain_meshes.push_back(part.mesh);
	for(const auto &mesh:terrain_meshes)for(size_t face=0;face<mesh->faces.size();++face) {
		const auto &owner=mesh->faces[face];const auto p=mesh->vertices[mesh->indices[face*3]].position;
		auto [at,added]=bounds.emplace(owner.owner,PickBound{owner.owner,PickLayer::Terrain,{p,p},{owner.x,owner.y}});
		for(size_t corner=0;corner<3;++corner)expand(at->second.bounds,mesh->vertices[mesh->indices[face*3+corner]].position);
	}
	for(const auto &proxy:this->impl->PresentedProxies()) {
		auto bound=proxy.actor.pick;
		if(bound.key.category==RenderObjectCategory::Vehicle) {const auto primary=ResolveVehiclePrimaryKey(bound.key,this->impl->epoch);if(!primary)continue;bound.key=*primary;}
		const auto [at,added]=bounds.emplace(bound.key,bound);
		if(!added) {if(bound.layer>at->second.layer)at->second=bound;else {expand(at->second.bounds,bound.bounds.min);expand(at->second.bounds,bound.bounds.max);}}
	}
	std::vector<SelectionNavigationItem> items;for(const auto &[key,bound]:bounds)if(live(key))if(const auto point=SelectionScreenPoint(frame.camera,bound.bounds,frame.viewport))items.push_back({key,*point});
	const auto next=SelectionNavigationTarget(items,current,action);if(!next)return {};
	if(!this->impl->inspection.SelectKey(this->impl->epoch,*next,[&](RenderObjectKey key)->std::optional<PickBound>{const auto at=bounds.find(key);return at!=bounds.end() && live(key)?std::optional(at->second):std::nullopt;}))return {};
	return next;
}
