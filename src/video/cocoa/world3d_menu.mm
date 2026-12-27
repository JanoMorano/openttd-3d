/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "world3d_frontend.h"
#include "../../world3d/coordinate.h"
#include "../../world3d/frontend/recovery.h"
#include "../../world3d/ui/menu_presenter.h"
#include "../../world3d/ui/progress_presenter.h"
#include "../../fontcache.h"
#include "../../language.h"
#include "../../strings_func.h"
#include "../../table/strings.h"
#include "../../openttd.h"
#include "../../genworld.h"
#include "../../world3d/frontend/session.h"
#include "../../world3d/frontend/native_simulation.h"
#include "../../world3d/frontend/camera_controller.h"
#include "../../world3d/frontend/world_presenter.h"
#include "../../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../../world3d/frontend/selection.h"
#include "../../world3d/ui/hover_presenter.h"
#include "../../world3d/ui/landscape_toolbar.h"
#include "../../world3d/frontend/terraform_tools.h"
#include "../../world3d/frontend/nature_tools.h"
#include "../../settings_type.h"
#include "../../world3d/ui/views/land_info.h"
#include "../../company_func.h"
#include "../../world3d/frontend/terrain_presenter.h"
#include "../../world3d/frontend/water_presenter.h"
#include "../../world3d/frontend/vegetation_presenter.h"
#include "../../world3d/frontend/road_presenter.h"
#include "../../world3d/backend/ogre_backend.h"
#include "../../world3d/package_root.h"
#include <filesystem>
#include <fstream>
#include <chrono>
#include <bit>
#import <Cocoa/Cocoa.h>
using namespace World3D;
using namespace World3D::UI;
namespace {
void Need(bool ok, const std::string &error) { if (!ok) throw std::runtime_error(error); }
template <typename T> void Need(const T &result) { if (!result) throw std::runtime_error(result.GetError().Message()); }
struct GpuMenu {
	Backend::LifecycleGuard lifecycle;
	Backend::RenderThreadGuard thread;
	Backend::MeshResources meshes;
	Backend::MaterialResources materials;
	Backend::ObjectResources objects;
	UiSceneResources scene;
	explicit GpuMenu(World3DRuntimeOwner &owner) : meshes(lifecycle, thread, &owner), materials(lifecycle, thread, &owner),
		objects(lifecycle, thread, meshes, materials, &owner), scene(meshes, materials, objects, owner)
	{ lifecycle.Completed(Backend::LifecycleCall::Initialize); thread.Claim(); }
};
struct Row { DialogControl control; StringID label; std::string value; UiControlKind kind = UiControlKind::Button; bool enabled = true; };
/** Borrow storage only. Cocoa remains the sole engine/window/present owner. */
class WorldAttachment final : public Backend::IEngineSession {
	World3DRuntimeOwner &owner;
	uint32_t stages = 0;
public:
	explicit WorldAttachment(World3DRuntimeOwner &owner) : owner(owner) {}
	Backend::Status Create(Backend::EngineStage, const Backend::RendererConfig &, const Backend::SurfaceExtent &) override
	{
		World3DRuntimeCounts counts{}; std::string error;
		if (!this->owner.GetCounts(counts,error) || counts.engine!=1 || counts.native_windows!=1)
			return Backend::Failure(Backend::ErrorCategory::Internal,"world attachment requires existing Cocoa owner");
		++this->stages; return Backend::Status::Ok();
	}
	void Destroy(Backend::EngineStage) noexcept override { if(this->stages) --this->stages; }
	Backend::Status Resize(const Backend::SurfaceExtent &) override { return Backend::Failure(Backend::ErrorCategory::Unsupported,"Cocoa owns resize"); }
	Backend::Status RenderFrame() override { return Backend::Failure(Backend::ErrorCategory::Unsupported,"Cocoa owns present"); }
	Backend::Status SetPresenting(bool) override { return Backend::Failure(Backend::ErrorCategory::Unsupported,"Cocoa owns activation"); }
	uint32_t LiveObjectCount() const override { return this->stages; }
	Backend::IMeshStorage *MeshStorage() override { return &this->owner; }
	Backend::IMaterialStorage *MaterialStorage() override { return &this->owner; }
	Backend::ITextureStorage *TextureStorage() override { return &this->owner; }
	Backend::IInstanceStorage *InstanceStorage() override { return &this->owner; }
	Backend::IObjectStorage *ObjectStorage() override { return &this->owner; }
	Backend::IFrameFence *Fence() override { return &this->owner; }
};
struct GpuWorld {
	Backend::OgreRenderBackend backend;
	ConstructionOverlay overlay;
	std::unique_ptr<Frontend::WorldPresenter> presenter;
	explicit GpuWorld(World3DRuntimeOwner &owner) : backend(std::make_unique<WorldAttachment>(owner),{}), overlay(backend) {}
	Backend::Status Clear()
	{
		const auto overlay = this->overlay.Clear(); if (!overlay) return overlay;
		if(this->presenter) { const auto cleared=this->presenter->Clear(); if(!cleared) return cleared; this->presenter.reset(); }
		if(this->backend.Meshes()->LiveCount() || this->backend.Materials()->LiveCount() || this->backend.Objects()->LiveCount() || this->backend.Instances()->LiveCount())
			return Backend::Failure(Backend::ErrorCategory::Internal,"world resources remain after fence retirement");
		return this->backend.State()==Backend::LifecycleState::ShutDown?Backend::Status::Ok():this->backend.Shutdown();
	}
};
StringID GenerationError(GenerationIssue issue)
{
	switch (issue) {
		case GenerationIssue::None: return INVALID_STRING_ID;
		case GenerationIssue::SeedRequired: return STR_V2_M1_SEED_REQUIRED;
		case GenerationIssue::SeedSyntax: return STR_V2_M1_SEED_SYNTAX;
		case GenerationIssue::SeedOverflow: return STR_V2_M1_SEED_OVERFLOW;
		case GenerationIssue::SeedReserved: return STR_V2_M1_SEED_RESERVED;
		default: return STR_V2_M1_FORM_ERROR;
	}
}
}
struct World3DMenu::Impl {
	World3DFrontend &front;
	Frontend::FrontendSession session;
	Content::VoxelPack pack;
	NativeTextSource text;
	std::map<StringID, TextRun> labels;
	const LanguageMetadata *language = nullptr;
	PresentationSettings settings;
	MenuDialogs dialogs;
	MenuState menu;
	uint32_t focused = 200, hovered = 0;
	bool dirty = true;
	std::unique_ptr<GpuMenu> gpu;
	std::shared_ptr<const UiScene> scene;
	PackageRootResolver package;
	std::unique_ptr<GpuWorld> world;
	Frontend::CameraController camera;
	Frontend::WorldInput world_input;
	Frontend::SelectionState selection;
	LandscapeToolbar toolbar;
	Frontend::TerraformTools terraform;
	Frontend::NatureTools nature;
	NativeConstructionPresenter construction;
	std::optional<Frontend::ConstructionIntent> preview_intent;
	std::optional<Frontend::ConstructionResult> last_construction;
	std::optional<Frontend::ConstructionResult> construction_estimate;
	uint64_t construction_commits = 0;
	std::optional<Picking::PickResult> world_hover, world_clicked;
	HoverPresenter hover;
	std::optional<UiInputEvent> world_pointer;
	std::optional<UiView> queued_world_view, presented_world_view;
	std::unique_ptr<GpuMenu> hud;
	std::shared_ptr<const std::vector<Frontend::PresentedPickTriangle>> submitted_geometry;
	std::shared_ptr<const std::vector<Frontend::PresentedPickTriangle>> presented_geometry;
	bool hud_dirty = true, tooltip_visible = false;
	NativeInfoQueries info_queries;
	std::optional<RenderObjectKey> info_key;
	std::string info_title;
	std::vector<std::string> info_rows;
	std::optional<std::pair<RenderObjectKey, uint64_t>> info_identity;
	size_t info_offset = 0;
	Frontend::GenerationTicket camera_ticket = 0;
	std::chrono::steady_clock::time_point last_frame{};
	explicit Impl(World3DFrontend &front) : front(front), session(Frontend::NativeSimulation(), [&front] { return front.Lifecycle().State() == Frontend::SurfaceState::Ready; }) {}
	static uint64_t Milliseconds() { return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count(); }
	void CancelConstruction()
	{
		this->terraform.Cancel(); this->nature.Cancel(); this->preview_intent.reset(); this->construction_estimate.reset(); this->hud_dirty = true;
	}
	bool RouteConstruction(const UiInputResult &input, const std::optional<Picking::PickResult> &hit, std::string &error)
	{
		if (!this->scene || !this->world || !this->session.World()) return true;
		const auto &root = *this->session.World()->snapshot;
		const auto facets = this->world->presenter->PickGeometry(); if (!facets) return true;
		const Frontend::PlacementContext context{root.world_epoch,_local_company.base(),root.width,root.height,
			_settings_game.construction.freeform_edges,_game_mode == GameMode::Editor};
		const auto take = [&](auto update) {
			if (!update) { error = update.GetError().Message(); return false; }
			this->preview_intent = update.Value().preview ? std::optional(update.Value().preview->intent) : std::nullopt;
			if (update.Value().commit) { this->last_construction = std::move(update.Value().commit); ++this->construction_commits; }
			this->hud_dirty = true; return true;
		};
		const auto tool = this->toolbar.Current();
		if (tool.kind <= Frontend::LandscapeTool::Clear)
			return take(this->terraform.Route(input,hit,tool.kind,context,this->scene->stamp,*facets));
		return take(this->nature.Route(input,hit,tool,context,this->scene->stamp,*facets));
	}
	void ObserveHover(std::optional<Picking::PickResult> hit)
	{
		const auto &old = this->hover.Current();
		if (bool(old) != bool(hit) || (old && hit && old->key != hit->key)) this->hud_dirty = true;
		this->world_hover = hit; this->hover.Observe(std::move(hit), Milliseconds());
	}
	void CloseInfo() { this->info_key.reset(); this->info_identity.reset(); this->info_offset = 0; this->info_rows.clear(); this->info_title.clear(); this->hud_dirty = true; }
	void SetInfo(std::string title, std::vector<std::string> rows)
	{
		if (title != this->info_title || rows != this->info_rows) { this->info_title = std::move(title); this->info_rows = std::move(rows); this->info_offset = std::min(this->info_offset, this->info_rows.empty() ? 0 : this->info_rows.size()-1); this->hud_dirty = true; }
	}
	void RefreshInfo(uint64_t epoch)
	{
		if (!this->info_key) return;
		const auto &selected=this->selection.Current();
		if (!selected || selected->key!=*this->info_key) { this->CloseInfo(); return; }
		const auto view=ReadInspectionPresentation(this->info_queries,*this->info_key,epoch);
		if (!view || (this->info_identity && this->info_identity!=view->identity)) { this->CloseInfo(); return; }
		this->info_identity=view->identity; this->SetInfo(view->title,view->rows);
	}
	const TextRun &Label(StringID id)
	{
		if (!this->labels.contains(id)) { const auto copied = this->text.Localized(id, FontSize::Normal); Need(copied); this->labels.emplace(id, copied.Value()); }
		return this->labels.at(id);
	}
	void AddText(UiScene &scene, const TextRun &run, uint32_t id, UiRect rect, float z, float max_height, bool enabled = true)
	{
		const auto built = BuildTextMesh(run, 1, 1.5f, enabled ? std::array<float, 4>{1, 1, 1, 1} : std::array<float, 4>{0.55f, 0.6f, 0.65f, 1}); Need(built);
		if (!built.Value().mesh) return;
		auto mesh = *built.Value().mesh; const auto &b = mesh.bounds;
		const float width = b.max.x - b.min.x, height = b.max.y - b.min.y;
		const float scale = std::min({max_height / height, rect.width / std::max(width, float(run.width)), rect.height / height});
		Scene::RenderTransform transform; transform.scale = {scale, scale, 1};
		transform.translation = {rect.x + (rect.width - width * scale) / 2 - b.min.x * scale,
			float(scene.camera.extent.logical_height) - rect.y - (rect.height - height * scale) / 2 - b.max.y * scale, z};
		const auto bounds = Scene::BuildRenderBounds(b, transform); Need(bool(bounds), "dialog text bounds invalid");
		const size_t index = scene.meshes.size(); scene.meshes.push_back({"dialog_text_" + std::to_string(id), std::move(mesh)});
		scene.elements.push_back({id, index, rect, transform, bounds->world, {}, false, false, false, UiControlKind::Decoration});
	}
	std::vector<Row> Rows()
	{
		const auto &d = this->dialogs;
		if (d.Page() == DialogPage::Settings) {
			const auto &s = d.SettingsValues();
			return {{DialogControl::Scale, STR_V2_M1_UI_SCALE, GetString(s.ui_scale == 1 ? STR_V2_M1_SCALE_ONE : STR_V2_M1_SCALE_TWO)},
				{DialogControl::Motion, STR_V2_M1_REDUCED_MOTION, GetString(s.reduced_motion ? STR_V2_M1_ON : STR_V2_M1_OFF)},
				{DialogControl::Yaw, STR_V2_M1_INITIAL_YAW, std::string(d.Text(DialogControl::Yaw)), UiControlKind::TextField},
				{DialogControl::Pitch, STR_V2_M1_INITIAL_PITCH, std::string(d.Text(DialogControl::Pitch)), UiControlKind::TextField},
				{DialogControl::Fov, STR_V2_M1_INITIAL_FOV, std::string(d.Text(DialogControl::Fov)), UiControlKind::TextField}};
		}
		const auto &f = d.GenerationValues();
		const std::array<StringID, 4> climates{STR_CLIMATE_TEMPERATE_LANDSCAPE, STR_CLIMATE_SUB_ARCTIC_LANDSCAPE, STR_CLIMATE_SUB_TROPICAL_LANDSCAPE, STR_CLIMATE_TOYLAND_LANDSCAPE};
		return {{DialogControl::Climate, STR_V2_M1_CLIMATE, GetString(climates.at(f.landscape))},
			{DialogControl::Width, STR_V2_M1_WIDTH, std::to_string(f.width)}, {DialogControl::Height, STR_V2_M1_HEIGHT, std::to_string(f.height)},
			{DialogControl::SeedMode, STR_V2_M1_SEED_MODE, GetString(f.seed_mode == Frontend::SeedMode::Automatic ? STR_V2_M1_AUTOMATIC : STR_V2_M1_EXACT)},
			{DialogControl::Seed, STR_V2_M1_SEED, std::string(d.Text(DialogControl::Seed)), UiControlKind::TextField, f.seed_mode == Frontend::SeedMode::Exact},
			{DialogControl::Road, STR_V2_M1_ROAD, GetString(f.include_road_example ? STR_V2_M1_ON : STR_V2_M1_OFF)}};
	}
	UiScene BuildDialog(Backend::SurfaceExtent extent, Frontend::SceneStamp stamp)
	{
		const bool settings = this->dialogs.Page() == DialogPage::Settings;
		const uint32_t root = ControlId(settings ? DialogControl::Settings : DialogControl::Generation);
		const auto rows = this->Rows(); const float w = extent.logical_width, h = extent.logical_height;
		const float width = std::min(w - 64, 840.0f), height = std::min(h - 64, 600.0f), x = (w - width) / 2, y = (h - height) / 2;
		const float row_h = (height - 166) / rows.size(), left = width * 0.43f;
		std::vector<UiControl> controls{{root, "panel", {UiAnchor::TopLeft, x, y, width, height, 0, 6}, true, false, true, UiControlKind::Panel}};
		for (size_t i = 0; i < rows.size(); ++i) {
			const auto &r = rows[i]; const bool focus = r.enabled && ControlId(r.control) == this->focused;
			controls.push_back({ControlId(r.control), "button", {UiAnchor::TopLeft, x + left, y + 62 + row_h * i, width - left - 20, row_h - 6,
				float(focus ? 18 : 12), 8}, r.enabled, focus, false, r.kind, root});
		}
		const auto apply = settings ? DialogControl::Apply : DialogControl::Start, cancel = settings ? DialogControl::Cancel : DialogControl::Back;
		for (int i : {0, 1}) {
			const uint32_t id = ControlId(i == 0 ? apply : cancel);
			controls.push_back({id, "button", {UiAnchor::TopLeft, x + 24 + (width / 2) * i, y + height - 58, width / 2 - 48, 32,
				float(this->focused == id ? 18 : 12), 8}, true, this->focused == id, false, UiControlKind::Button, root});
		}
		const auto built = BuildUiScene(this->pack, extent, stamp, controls); Need(built); auto scene = built.Value();
		for (auto &e : scene.elements) {
			auto mesh = scene.meshes[e.mesh_index]; mesh.model = "dialog_control_" + std::to_string(e.id);
			ReflowMenuBevel(mesh.descriptor, e.logical_bounds);
			const float shade = e.kind == UiControlKind::Panel ? 1 : !e.enabled ? 0.42f : e.focused ? 1 : e.id == this->hovered ? 0.95f : 0.78f;
			for (auto &c : mesh.descriptor.colours) for (size_t i = 0; i < 3; ++i) c[i] *= shade;
			e.mesh_index = scene.meshes.size(); scene.meshes.push_back(std::move(mesh));
		}
		this->AddText(scene, this->Label(settings ? STR_V2_M1_SETTINGS : STR_V2_M1_LANDSCAPE_PREVIEW), root + 10000, {x + 20, y + 8, width - 40, 40}, 10, 22.0f * this->settings.ui_scale);
		for (size_t i = 0; i < rows.size(); ++i) {
			const auto &r = rows[i]; const uint32_t id = ControlId(r.control);
			this->AddText(scene, this->Label(r.label), id + 10000, {x + 16, y + 62 + row_h * i, left - 28, row_h - 6}, 12, 14.0f * this->settings.ui_scale);
			std::string value = r.value;
			if (r.kind == UiControlKind::TextField && r.enabled && this->focused == id) value.insert(this->dialogs.Caret(r.control), "|");
			const auto text = this->text.Copy(value, FontSize::Normal); Need(text);
			this->AddText(scene, text.Value(), id + 20000, {x + left + 8, y + 64 + row_h * i, width - left - 36, row_h - 10}, 29, 16.0f * this->settings.ui_scale, r.enabled);
		}
		const auto issue = settings ? SettingsPresenter::ErrorLabel(this->dialogs.SettingsProblem()) : GenerationError(this->dialogs.GenerationProblem());
		if (issue != INVALID_STRING_ID) this->AddText(scene, this->Label(issue), root + 30000, {x + 20, y + height - 100, width - 40, 30}, 12, 12.0f * this->settings.ui_scale);
		this->AddText(scene, this->Label(settings ? STR_V2_M1_APPLY : STR_MAPGEN_GENERATE), root + 40000, {x + 32, y + height - 55, width / 2 - 64, 24}, 29, 16.0f * this->settings.ui_scale);
		this->AddText(scene, this->Label(settings ? STR_V2_M1_CANCEL : STR_V2_M1_BACK), root + 40001, {x + width / 2 + 32, y + height - 55, width / 2 - 64, 24}, 29, 16.0f * this->settings.ui_scale);
		return scene;
	}
	UiScene BuildProgress(Backend::SurfaceExtent extent, Frontend::SceneStamp stamp)
	{
		const auto p = this->ProgressView(); const bool end = p.finished || p.aborted || p.error;
		const auto heading = p.error ? STR_V2_M1_GENERATION_FAILED : p.finished ? STR_V2_M1_NATIVE_READY : p.aborted ? STR_V2_M1_GENERATION_CANCELLED : GetGeneratingWorldProgressLabel(static_cast<GenWorldProgress>(p.stage));
		const auto percent = this->text.Copy(GetString(STR_GENERATION_PROGRESS, p.percent), FontSize::Normal); Need(percent);
		const auto steps = this->text.Copy(GetString(STR_GENERATION_PROGRESS_NUM, p.completed, p.total), FontSize::Normal); Need(steps);
		ProgressText labels{this->Label(heading), percent.Value(), steps.Value(), this->Label(end ? STR_V2_M1_BACK_MENU : STR_V2_M1_CANCEL), {}};
		if (p.error || p.aborted) labels.notice = this->Label(p.error ? STR_V2_M1_GENERATION_ERROR_MENU : STR_V2_M1_GENERATION_CANCELLED);
		if(p.error) {const auto original=this->text.Copy(p.error->Message(),FontSize::Normal);Need(original);labels.notice=original.Value();}
		else if (p.finished) labels.notice = this->Label(STR_V2_M1_WORLD_VIEW_PENDING);
		const auto built = ProgressPresenter(this->pack, labels, extent, stamp, this->settings.ui_scale, this->focused, this->hovered).Present(p); Need(built); return built.Value();
	}
	Frontend::GenerationProgress ProgressView() const
	{
		auto value = this->session.Progress(); if (this->session.CurrentPhase() == Frontend::Phase::Error && this->session.LastError()) value.error = this->session.LastError();
		return value;
	}
	void ReturnMenuView(StringID notice)
	{
		this->dialogs.Handle({UiActionKind::Cancel, ControlId(DialogControl::Generation)});
		this->menu.notice = notice; this->focused = 200; this->hovered = 0; this->dirty = true;
	}
	std::string ReadWorldAsset(const char *name)
	{
		std::filesystem::path path; std::string error;
		Need(this->package.Resolve(std::string("Resources/World3D/")+name,path,error),error);
		const auto size=std::filesystem::file_size(path); Need(size>0 && size<=64*1024*1024,"world asset exceeds byte bound");
		std::ifstream file(path,std::ios::binary); std::string bytes(size,'\0'); Need(bool(file.read(bytes.data(),bytes.size())),"world asset read failed"); return bytes;
	}
	void PrepareWorld(Backend::SurfaceExtent extent, Frontend::SceneStamp current, std::string &error)
	{
		const auto latest=Snapshot::LatestTickSnapshot();
		const auto &previous=this->session.World();
		if(latest && previous && previous->snapshot && latest->world_epoch==previous->snapshot->world_epoch && latest->revision>=previous->snapshot->revision)
			Need(this->session.ObserveWorldSnapshot(latest));
		const auto &accepted=this->session.World(); Need(accepted && accepted->snapshot,"world phase lacks completed snapshot");
		const auto &root=*accepted->snapshot;
		this->selection.Refresh(root);
		this->RefreshInfo(root.world_epoch);
		if(this->camera_ticket!=accepted->ticket) {
			this->toolbar.Reset(); this->CancelConstruction();
			float top=0, center=0;
			for(const auto &[key,chunk]:*root.chunks) { (void)key; for(const auto &tile:*chunk.terrain) {
				top=std::max(top,(tile.base_height+2)*World3D::Coordinate::HEIGHT_SCALE);
				if(tile.x==root.width/2 && tile.y==root.height/2) center=tile.base_height*World3D::Coordinate::HEIGHT_SCALE;
			} }
			const CameraDomain domain{{{0,0,0},{float(root.width-1),top,float(root.height-1)}},float(extent.logical_width)/extent.logical_height};
			auto state=InitialCameraState(domain); Need(bool(state),"initial world camera rejected"); state->target.y=center;
			state->yaw=this->settings.initial_yaw; state->pitch=this->settings.initial_pitch; state->fov=this->settings.initial_fov;
			Need(this->camera.Start(*state,domain,extent),"world camera settings rejected"); this->camera_ticket=accepted->ticket; this->last_frame={};
		}
		const auto old_frame=this->camera.Frame(current.surface_generation); Need(bool(old_frame),"world camera absent");
		if(old_frame->extent!=extent) Need(this->camera.Resize(extent),"world camera resize rejected");
		const auto now=std::chrono::steady_clock::now();
		if(this->last_frame!=std::chrono::steady_clock::time_point{}) this->camera.Advance(std::chrono::duration<double>(now-this->last_frame).count(),
			([NSEvent modifierFlags]&NSEventModifierFlagShift)!=0,this->front.Lifecycle().CaptureAllowed());
		this->last_frame=now;
		if(this->gpu) { Need(this->gpu->scene.Clear()); this->gpu.reset(); }
		if(!this->world) {
			const auto terrain=Frontend::ReadTerrainAppearance(this->ReadWorldAsset("terrain.vox.json")); Need(terrain);
			const auto water=Frontend::ReadWaterAppearance(this->ReadWorldAsset("water.vox.json")); Need(water);
			const auto mapping=this->ReadWorldAsset("trees.mapping.json");
			const std::array<std::string,3> packs{this->ReadWorldAsset("trees-lod0.pack.json"),this->ReadWorldAsset("trees-lod1.pack.json"),this->ReadWorldAsset("trees-lod2.pack.json")};
			const auto trees=Frontend::ReadVegetationAppearance(mapping,{packs[0],packs[1],packs[2]}); Need(trees);
			const auto road=Frontend::ReadRoadAppearance(this->ReadWorldAsset("road.vox.json")); Need(road);
			auto world=std::make_unique<GpuWorld>(this->front.Resources()); Need(world->backend.Initialize(extent));
			Landscape::TerrainPainter paint=[art=terrain.Value()](const auto &input,const auto &raw,uint8_t climate) {
				const auto styled=Frontend::PaintVoxelTerrain(input,raw,climate,art); return styled?Frontend::MaskWetTerrain(input,*styled):styled;
			};
			Landscape::WaterPainter wet{[art=water.Value()](const auto &input){return Frontend::BuildVoxelWater(input,art);},Frontend::VoxelWaterMaterial()};
			Scene::MaterialDescriptor material; material.roughness=1;
			Landscape::VegetationPainter forest{[art=trees.Value()](const auto &input,uint8_t climate){return Frontend::BuildVoxelVegetation(input,climate,*art);},trees.Value()->models,material};
			Landscape::RoadPainter pavement{[art=road.Value()](const auto &input){return Frontend::BuildVoxelRoads(input,art);},Landscape::RoadProxyMaterial()};
			world->presenter=std::make_unique<Frontend::WorldPresenter>(world->backend,std::move(paint),std::move(wet),std::move(forest),std::move(pavement));
			this->world=std::move(world); Need(this->front.Resources().SetLandscape(true,error),error);
		}
		const auto frame=this->camera.Frame(current.surface_generation); Need(bool(frame),"world frame rejected");
		Need(this->world->presenter->SetHover(this->hover.Tint()));
		if(this->world->presenter->Ticket()==accepted->ticket) Need(this->world->presenter->Refresh(accepted->snapshot,*frame));
		else Need(this->world->presenter->Present(*accepted,*frame));
		const auto &state=this->camera.State(); const auto &p=frame->matrices.position;
		const bool tooltip = this->toolbar.Current().kind == Frontend::LandscapeTool::None && this->hover.TooltipReady(Milliseconds());
		if (tooltip != this->tooltip_visible) { this->tooltip_visible = tooltip; this->hud_dirty = true; }
		const auto geometry = this->world->presenter->PickGeometry(); Need(bool(geometry), "displayed world picking geometry unavailable");
		const bool replace = this->hud_dirty || !this->scene || !this->scene->world_hud || (this->preview_intent && geometry != this->submitted_geometry);
		if (replace) {
			const auto caption = this->text.Localized(this->hover.TintEnabled() ? STR_V2_W39_HOVER_ON : STR_V2_W39_HOVER_OFF, FontSize::Normal); Need(caption);
			std::optional<TextRun> tip;
			if (tooltip && this->hover.Current()) {
				const auto tile = this->hover.Current()->tile;
				const auto chunk = root.chunks->find({tile.x / 16, tile.y / 16}); Need(chunk != root.chunks->end() && chunk->second.terrain, "hover tile absent in accepted root");
				const auto &tiles = *chunk->second.terrain; const auto at = std::find_if(tiles.begin(), tiles.end(), [&](const auto &t) { return t.x == tile.x && t.y == tile.y; });
				Need(at != tiles.end(), "hover coordinates absent in accepted root");
				const auto copied = this->text.Copy(GetString(STR_LAND_AREA_INFORMATION_LANDINFO_COORDS, tile.x, tile.y, at->base_height), FontSize::Normal); Need(copied); tip = copied.Value();
			}
			auto built = BuildWorldHud(this->pack, extent, {current.surface_generation, current.scene_revision + 1, root.world_epoch}, caption.Value(), tip, this->settings.ui_scale); Need(built);
			if (!this->info_key) {
				const std::array<StringID,8> ids{STR_V2_W40_RAISE,STR_V2_W40_LOWER,STR_V2_W40_LEVEL,STR_V2_W40_CLEAR,STR_V2_W40_TREES,STR_V2_W40_CANAL,STR_V2_W40_RIVER,STR_V2_W40_SEA};
				std::array<TextRun,8> labels; for (size_t i=0; i<ids.size(); ++i) labels[i] = this->Label(ids[i]);
				Need(AppendLandscapeToolbar(built.Value(),this->pack,this->toolbar,labels,_game_mode == GameMode::Editor,this->settings.ui_scale));
			}
			if (this->preview_intent) {
				const auto preview = this->construction.Query(*this->preview_intent,built.Value().stamp,*geometry); Need(preview);
				this->construction_estimate = preview.Value().query;
				std::vector<TextRun> lines; for (const auto &line : preview.Value().lines) { const auto run = this->text.Copy(line,FontSize::Normal); Need(run); lines.push_back(run.Value()); }
				Need(AppendConstructionPanel(built.Value(),this->pack,preview.Value(),lines,this->settings.ui_scale,136));
				Need(this->world->overlay.Replace(preview.Value()));
			} else Need(this->world->overlay.Clear());
			if (this->info_key) {
				InfoPanelText content; const auto title = this->text.Copy(this->info_title, FontSize::Normal); Need(title); content.title = title.Value();
				content.close = this->Label(STR_GOAL_QUESTION_BUTTON_CLOSE);
				for (const auto &row : this->info_rows) { const auto copied = this->text.Copy(row, FontSize::Normal); Need(copied); content.rows.push_back(copied.Value()); }
				Need(AppendInfoPanel(built.Value(), this->pack, content, this->settings.ui_scale, this->info_offset));
			}
			if (!this->hud) this->hud = std::make_unique<GpuMenu>(this->front.Resources());
			Need(this->hud->scene.Replace(built.Value())); this->scene = std::make_shared<const UiScene>(built.Value()); this->hud_dirty = false;
		} else if (geometry != this->submitted_geometry) {
			auto scene = std::make_shared<UiScene>(*this->scene); scene->stamp = {current.surface_generation, current.scene_revision + 1, root.world_epoch}; this->scene = std::move(scene);
		}
		if (replace || geometry != this->submitted_geometry) Need(this->front.PublishScene(this->scene->stamp.scene_revision, root.world_epoch, error), error);
		const World3DRuntimeCamera native{current.surface_generation,{p.x,p.y,p.z},{state.target.x,state.target.y,state.target.z},state.fov,state.near_plane,state.far_plane,
			{0,0,extent.logical_width,extent.logical_height},{0,0,extent.drawable_width,extent.drawable_height}};
		Need(this->front.SetCamera(native,error),error);
		if (replace || geometry != this->submitted_geometry) Need(this->front.QueueUiScene(this->scene,error),error);
		this->submitted_geometry = geometry; this->world_input.QueueFrame(this->scene->stamp, *frame, geometry);
		this->queued_world_view = UiView{p, state.target, state.fov, state.near_plane, state.far_plane};
	}
};
World3DMenu::World3DMenu(World3DFrontend &front) : impl(std::make_unique<Impl>(front)) {}
World3DMenu::~World3DMenu() { this->impl->session.Stop(); std::string ignored; this->ReleaseResources(ignored); }
bool World3DMenu::Presented(Frontend::SceneStamp stamp, std::string &error)
{
	auto &v = *this->impl;
	if (v.session.CurrentPhase() != Frontend::Phase::World || !v.front.Lifecycle().CaptureAllowed()) { v.world_input.Reset(); return true; }
	if (!v.world_input.CommitPresented(stamp)) { error = "world picking frame does not match native presentation"; return false; }
	v.presented_geometry = v.submitted_geometry;
	v.presented_world_view = v.queued_world_view;
	if (v.world_pointer && v.scene) {
		UiInputResult routed; if (!v.front.RouteUiInput(*v.world_pointer, stamp, routed, error)) return false;
		v.ObserveHover(v.world_input.PickPresented(routed, stamp));
	}
	return true;
}
void World3DMenu::RendererFailed(World3D::Frontend::FrontendLifecycle &lifecycle)
{
	World3D::Frontend::QuiesceAfterRendererFailure(&this->impl->session, lifecycle);
}
bool World3DMenu::Start(const char *executable, std::string &error)
{
	try {
		Need(PackageRootResolver::FromExecutable(executable,this->impl->package,error),error);
		const auto path = std::filesystem::path(executable).parent_path().parent_path() / "Resources/World3D/menu.pack.json";
		Need(std::filesystem::is_regular_file(std::filesystem::symlink_status(path)), "installed M1 menu pack missing or linked");
		const auto size = std::filesystem::file_size(path); Need(size > 0 && size <= 64 * 1024 * 1024, "installed menu pack exceeds byte bound");
		std::ifstream file(path, std::ios::binary); std::string bytes(size, '\0'); Need(bool(file.read(bytes.data(), bytes.size())), "installed menu pack read failed");
		const auto pack = ReadUiVoxelPack(bytes); Need(pack); this->impl->pack = pack.Value(); Need(this->impl->session.Start()); return true;
	} catch (const std::exception &e) { error = e.what(); return false; }
}
bool World3DMenu::Prepare(std::string &error)
{
	try {
		auto &v = *this->impl; const auto extent = v.front.Lifecycle().Extent(); const auto current = v.front.Lifecycle().Stamp();
		const auto before_phase = v.session.CurrentPhase(); const auto before_progress = v.session.Progress(); const auto pumped = v.session.Pump();
		if (!pumped && v.session.CurrentPhase() != Frontend::Phase::Error && pumped.GetError().Category() != Backend::ErrorCategory::InvalidData) Need(pumped);
		if (before_phase != v.session.CurrentPhase()) {
			if (v.session.CurrentPhase() == Frontend::Phase::Menu) v.ReturnMenuView(STR_V2_M1_GENERATION_CANCELLED);
			else if (v.session.CurrentPhase() == Frontend::Phase::World || v.session.CurrentPhase() == Frontend::Phase::Error) v.focused = 602;
		}
		const auto &progress = v.session.Progress();
		if(v.session.CurrentPhase()==Frontend::Phase::World) { v.PrepareWorld(extent,current,error); return true; }
		if (before_phase != v.session.CurrentPhase() || before_progress.stage != progress.stage || before_progress.percent != progress.percent ||
			before_progress.completed != progress.completed || before_progress.total != progress.total) v.dirty = true;
		if (v.language != _current_language) { v.language = _current_language; v.labels.clear(); v.dirty = true; }
		if (!v.dirty && v.scene && v.scene->stamp.surface_generation == current.surface_generation) return true;
		Need(extent.logical_width >= 640 && extent.logical_height >= 400, "M1 menu requires at least 640x400 logical content");
		const Frontend::SceneStamp stamp{current.surface_generation, current.scene_revision + 1, 0};
		UiScene scene;
		if (v.session.CurrentPhase() != Frontend::Phase::Menu) scene = v.BuildProgress(extent, stamp);
		else if (v.dialogs.Page() == DialogPage::None) {
			for (auto id : MenuPresenter::RequiredTextIds()) v.Label(id);
			if (v.menu.notice != INVALID_STRING_ID) v.Label(v.menu.notice);
			v.menu.focused = v.focused; v.menu.hovered = v.hovered;
			const auto built = MenuPresenter(v.pack, v.labels, extent, stamp, v.settings.ui_scale).Present(Frontend::Phase::Menu, v.menu); Need(built); scene = built.Value();
		} else scene = v.BuildDialog(extent, stamp);
		if (!v.gpu) v.gpu = std::make_unique<GpuMenu>(v.front.Resources());
		Need(v.gpu->scene.Replace(scene)); Need(v.front.PublishScene(stamp.scene_revision, 0, error), error);
		const auto &c = scene.view;
		const World3DRuntimeCamera camera{stamp.surface_generation, {c.position.x, c.position.y, c.position.z}, {c.target.x, c.target.y, c.target.z}, c.vertical_fov,
			c.near_plane, c.far_plane, {0, 0, extent.logical_width, extent.logical_height}, {0, 0, extent.drawable_width, extent.drawable_height}};
		Need(v.front.SetCamera(camera, error), error); v.scene = std::make_shared<UiScene>(std::move(scene));
		Need(v.front.QueueUiScene(v.scene, error), error); v.dirty = false; return true;
	} catch (const std::exception &e) { error = e.what(); return false; }
}
void World3DMenu::SynchronizeInput()
{
	auto &v = *this->impl; if (!v.scene) return;
	// Keep an explicit closing/opening focus intent until its view has actually presented.
	if (std::none_of(v.scene->elements.begin(), v.scene->elements.end(), [&](const auto &e) { return e.id == v.focused; })) return;
	const uint32_t focus = v.front.UiFocused(), hover = v.front.UiHovered();
	if (focus != 0 && focus != v.focused) { v.focused = focus; v.dirty = true; }
	if (hover != v.hovered) { v.hovered = hover; v.dirty = true; }
}
bool World3DMenu::Input(const UiInputEvent &event, std::string &error)
{
	auto &v = *this->impl;
	if (!v.front.SurfaceChanged(error)) return false;
	if (!v.scene || !v.front.Lifecycle().CaptureAllowed()) return true;
	UiInputResult routed; if (!v.front.RouteUiInput(event, v.scene->stamp, routed, error)) return false;
	if(v.session.CurrentPhase()==Frontend::Phase::World) {
		const bool had_tool = v.toolbar.Current().kind != Frontend::LandscapeTool::None;
		if (v.toolbar.Route(routed,_game_mode == GameMode::Editor)) {
			v.CancelConstruction(); v.CloseInfo();
			if (routed.cancel_world) { v.world_input.Reset(); v.camera.Cancel(); }
			return true;
		}
		if (v.info_key && event.kind == UiEventKind::Scroll && routed.consumed && !routed.world &&
			(v.front.UiHovered() == InfoPanelControl || v.front.UiHovered() == InfoCloseControl)) {
			const size_t old = v.info_offset;
			const size_t capacity = InfoPageRows(v.scene->camera.extent, v.settings.ui_scale);
			if (event.scroll_y > 0 && v.info_offset) --v.info_offset;
			else if (event.scroll_y < 0 && capacity && v.info_offset + capacity < v.info_rows.size()) ++v.info_offset;
			v.hud_dirty |= old != v.info_offset; return true;
		}
		if (v.info_key && ((event.kind == UiEventKind::KeyDown && event.key == UiKey::Escape && !event.repeat) ||
			(routed.action && routed.action->kind == UiActionKind::Activate && routed.action->target == InfoCloseControl))) {
			v.CloseInfo(); v.camera.Cancel(); return true;
		}
		if (routed.action && routed.action->kind == UiActionKind::Activate && routed.action->target == HoverToggleControl) {
			v.hover.SetTintEnabled(!v.hover.TintEnabled()); v.hud_dirty = true; return true;
		}
		if (event.kind == UiEventKind::Move || event.kind == UiEventKind::Down) { v.world_pointer = event; v.world_pointer->kind = UiEventKind::Move; v.world_pointer->button = UiButton::None; }
		if (routed.cancel_world) { v.world_input.Reset(); v.ObserveHover({}); }
		else if (event.kind == UiEventKind::Move || (event.kind == UiEventKind::Down && event.button == UiButton::Left)) {
			v.ObserveHover(v.world_input.PickPresented(routed, v.scene->stamp));
			if (event.kind == UiEventKind::Down && !v.camera.Captured() && !had_tool) {
				v.world_clicked = v.world_hover;
				v.selection.Route(routed, v.world_clicked, *v.session.World()->snapshot);
				if (!routed.consumed && !routed.action && !routed.cancel_world && routed.world) {
					v.info_key = v.selection.Current() ? std::optional(v.selection.Current()->key) : std::nullopt;
					v.info_identity.reset(); v.info_offset = 0;
					v.hud_dirty = true;
				}
			}
		}
		if (had_tool) {
			if (v.camera.Captured() || event.kind == UiEventKind::Scroll || event.kind == UiEventKind::KeyDown ||
				(event.kind == UiEventKind::Down && event.button != UiButton::Left)) v.CancelConstruction();
			else if (!v.RouteConstruction(routed,v.world_input.PickPresented(routed,v.scene->stamp),error)) return false;
		}
		if(v.camera.Input(routed)==Frontend::CameraIntent::ReturnMenu) {
			if(!this->ReleaseResources(error)) return false;
			const auto returned=v.session.ReturnToMenu(); if(!returned) { error=returned.GetError().Message(); return false; }
			v.camera_ticket=0; v.ReturnMenuView(STR_V2_M1_RETURNED_MENU);
		}
		return true;
	}
	this->SynchronizeInput(); if (!routed.action) return true;
	if (v.session.CurrentPhase() != Frontend::Phase::Menu) {
		const auto intent = ProgressPresenter::Resolve(v.ProgressView(), *routed.action); if (!intent) return true;
		const bool failed = v.session.CurrentPhase() == Frontend::Phase::Error;
		const auto result = *intent == ProgressIntent::Cancel ? v.session.CancelGeneration() : v.session.ReturnToMenu();
		if (!result) { error = result.GetError().Message(); return false; }
		v.ReturnMenuView(*intent == ProgressIntent::Cancel ? STR_V2_M1_GENERATION_CANCELLED : failed ? STR_V2_M1_GENERATION_ERROR_MENU : STR_V2_M1_RETURNED_MENU);
		return true;
	}
	if (v.dialogs.Page() == DialogPage::None) {
		const auto intent = MenuPresenter::Resolve(Frontend::Phase::Menu, v.menu, *routed.action); if (!intent) return true;
		if (*intent == MenuIntent::Quit) { HandleExitGameRequest(); return true; }
		if (*intent == MenuIntent::OpenSettings) { v.dialogs.OpenSettings(v.settings, 204); v.focused = ControlId(DialogControl::Scale); }
		else { v.dialogs.OpenGeneration(200); v.focused = ControlId(DialogControl::Climate); }
		v.hovered = 0; v.dirty = true; return true;
	}
	const auto outcome = v.dialogs.Handle(*routed.action); v.dirty = true;
	if (outcome) {
		if (outcome->generation) {
			v.menu.notice = INVALID_STRING_ID; const auto accepted = v.session.BeginLandscape(*outcome->generation);
			if (!accepted && v.session.CurrentPhase() != Frontend::Phase::Error) { error = accepted.GetError().Message(); return false; }
		}
		if (outcome->settings) v.settings = *outcome->settings;
		v.focused = outcome->generation ? v.session.CurrentPhase() == Frontend::Phase::Error ? 602 : 601 : outcome->return_focus; v.hovered = 0;
	}
	return true;
}
bool World3DMenu::ReleaseResources(std::string &error)
{
	auto &v = *this->impl; bool ok = true;
	v.camera.Cancel(); v.last_frame={}; v.world_input.Reset(); v.world_hover.reset(); v.world_clicked.reset(); v.selection.Clear();
	v.toolbar.Reset(); v.CancelConstruction();
	v.presented_geometry.reset();
	v.CloseInfo();
	v.hover.Reset(); v.world_pointer.reset(); v.queued_world_view.reset(); v.presented_world_view.reset(); v.submitted_geometry.reset(); v.hud_dirty = true; v.tooltip_visible = false;
	if (v.hud) { const auto status = v.hud->scene.Clear(); if (!status) { error = status.GetError().Message(); return false; } v.hud.reset(); }
	if(v.world) {
		const auto cleared=v.world->Clear(); if(!cleared) { error=cleared.GetError().Message(); return false; }
		v.world.reset(); if(!v.front.Resources().SetLandscape(false,error)) return false;
	}
	if (v.gpu) { const auto result = v.gpu->scene.Clear(); if (!result) { error = result.GetError().Message(); ok = false; } v.gpu.reset(); }
	v.scene.reset(); v.dirty = true; return ok;
}
std::shared_ptr<const UiScene> World3DMenu::Scene() const { return this->impl->scene; }
DialogPage World3DMenu::Page() const { return this->impl->dialogs.Page(); }
Frontend::Phase World3DMenu::CurrentPhase() const { return this->impl->session.CurrentPhase(); }
std::optional<Frontend::GeneratedWorld> World3DMenu::AcceptedWorld() const { return this->impl->session.World(); }
std::optional<UiView> World3DMenu::WorldView() const { return this->impl->presented_world_view; }
StringID World3DMenu::Notice() const { return this->impl->menu.notice; }
const World3D::UI::PresentationSettings &World3DMenu::Settings() const { return this->impl->settings; }
void World3DMenu::CancelNavigation() { this->impl->camera.Cancel(); this->impl->last_frame={}; this->impl->world_input.Reset(); this->impl->world_hover.reset(); this->impl->hover.Reset(); this->impl->world_pointer.reset(); this->impl->toolbar.Reset(); this->impl->CancelConstruction(); this->impl->hud_dirty = true; }
World3D::Frontend::PlacementTool World3DMenu::LandscapeTool() const { return this->impl->toolbar.Current(); }
uint64_t World3DMenu::ConstructionCommits() const { return this->impl->construction_commits; }
std::optional<World3D::Frontend::ConstructionResult> World3DMenu::LastConstruction() const { return this->impl->last_construction; }
std::optional<World3D::Frontend::ConstructionResult> World3DMenu::ConstructionEstimate() const { return this->impl->construction_estimate; }
std::optional<World3D::Picking::PickTile> World3DMenu::ConstructionTarget() const
{
	if (!this->impl->preview_intent) return {};
	return std::visit([](const auto &action) { if constexpr (std::is_same_v<std::decay_t<decltype(action)>,Frontend::TerraformIntent>) return action.tile; else return action.end; },this->impl->preview_intent->action);
}
uint64_t World3DMenu::DisplayedTerrainHash(World3D::Picking::PickTile tile) const
{
	if (!this->impl->presented_geometry) return 0;
	uint64_t hash=14695981039346656037ULL; bool found=false;
	for (const auto &facet : *this->impl->presented_geometry) if (facet.visible && facet.layer==Picking::PickLayer::Terrain && facet.tile==tile) {
		found=true; for (const auto &p : facet.positions) for (const float coordinate : {p.x,p.y,p.z}) hash=(hash^std::bit_cast<uint32_t>(coordinate))*1099511628211ULL;
	}
	return found ? hash : 0;
}
World3D::Landscape::LandscapeSceneStats World3DMenu::WorldStatistics() const { return this->impl->world?this->impl->world->presenter->Statistics():Landscape::LandscapeSceneStats{}; }
uint64_t World3DMenu::DisplayedGeometryHash(World3D::Picking::PickTile tile) const
{
	if (!this->impl->presented_geometry) return 0;
	uint64_t hash=14695981039346656037ULL; bool found=false;
	for (const auto &facet : *this->impl->presented_geometry) if (facet.visible && facet.tile==tile) {
		found=true; hash=(hash^uint32_t(facet.layer))*1099511628211ULL;
		for (const auto &p : facet.positions) for (const float coordinate : {p.x,p.y,p.z}) hash=(hash^std::bit_cast<uint32_t>(coordinate))*1099511628211ULL;
	}
	return found ? hash : 0;
}
