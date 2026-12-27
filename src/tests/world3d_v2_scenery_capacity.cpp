/* OpenTTD-3D, GNU GPL version 2. CPU resource reservation; never starts a GPU. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/backend/ogre_backend.h"
#include "../world3d/frontend/native_simulation.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/frontend/terrain_presenter.h"
#include "../world3d/frontend/water_presenter.h"
#include "../world3d/frontend/vegetation_presenter.h"
#include "../world3d/frontend/road_presenter.h"
#include "../world3d/frontend/rail_presenter.h"
#include "../world3d/frontend/bridge_presenter.h"
#include "../world3d/frontend/signal_presenter.h"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/landscape/vs1_preview.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/snapshot/content_hash.h"
#include "../clear_map.h"
#include "../industry_type.h"
#include "../palette_func.h"
#include "../settings_type.h"
#include "../tile_cmd.h"
#include "world3d_v2_info_fixture.h"
#include "world3d_v2_scenery_witness_fixture.h"
#include "../world3d/math/camera_navigation.h"
#include "../world3d/math/camera_limits.h"
#include "../world3d/math/camera_animator.h"
#include "../world3d/backend/camera_rotate.h"
#include "../landscape.h"
#include <bit>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <thread>

extern std::string _config_file;
using namespace World3D;
using namespace World3D::Backend;
namespace {
using Json = nlohmann::json;

/** Existing IEngineSession/FailingChunkSession pattern, with a delayed CPU fence. */
class CapacitySession final : public IEngineSession, public IMeshStorage, public IMaterialStorage,
	public IObjectStorage, public IInstanceStorage, public IFrameFence {
	struct Mesh { MeshInfo info; uint64_t bytes, hypothetical_bytes; bool eligible; };
	struct Object { uint64_t mesh, material; ObjectDescriptor descriptor; };
	struct Batch { uint64_t mesh, material; Scene::InstanceBatch descriptor; };
	std::map<uint64_t, Mesh> meshes;
	std::set<uint64_t> materials;
	std::map<uint64_t, Object> objects;
	std::map<uint64_t, Batch> batches;
	uint64_t serial = 0, bytes = 0, hypothetical_bytes = 0, instances = 0;
	size_t eligible_meshes = 0;
	FrameProgress frames{1, 0};
	static uint64_t Cost(const Scene::MeshDescriptor &mesh) { return uint64_t(mesh.positions.size()) * 80 + uint64_t(mesh.indices.size()) * 4; }
	// Hypothesis only: immutable private surface/authored uploads, strict bits incl +/-0.
	static uint64_t CompactCost(const Scene::MeshDescriptor &mesh)
	{
		std::set<std::array<uint32_t,17>> vertices;
		for (auto index : mesh.indices) {
			std::array<uint32_t,17> key{}; size_t slot = 0; const auto number = [&](float v) { key[slot++] = std::bit_cast<uint32_t>(v); };
			for (auto p : {mesh.positions[index],mesh.normals[index]}) { number(p.x); number(p.y); number(p.z); }
			if (mesh.tangents.empty()) slot += 4; else for (auto v : mesh.tangents[index]) number(v);
			for (auto v : mesh.uv0[index]) number(v); for (auto v : mesh.colours[index]) number(v); number(mesh.company_mask[index]); vertices.insert(key);
		}
		return uint64_t(vertices.size()) * 80 + uint64_t(mesh.indices.size()) * 4;
	}

	void Observe()
	{
		this->peak_bytes = std::max(this->peak_bytes, this->bytes);
		this->peak_hypothetical_bytes = std::max(this->peak_hypothetical_bytes, this->hypothetical_bytes);
		this->peak_eligible_meshes = std::max(this->peak_eligible_meshes, this->eligible_meshes);
		this->peak_meshes = std::max(this->peak_meshes, this->meshes.size());
		this->peak_objects = std::max(this->peak_objects, this->objects.size());
		this->peak_instances = std::max(this->peak_instances, this->instances);
		this->peak_primitives = std::max(this->peak_primitives, uint64_t(this->objects.size()) + this->instances);
	}
	bool Referenced(uint64_t token, bool material) const
	{
		for (const auto &[id, object] : this->objects) if ((material ? object.material : object.mesh) == token) return true;
		for (const auto &[id, batch] : this->batches) if ((material ? batch.material : batch.mesh) == token) return true;
		return false;
	}
public:
	bool compact_phase = false;
	uint64_t peak_hypothetical_bytes = 0, eligible_creates = 0;
	size_t peak_eligible_meshes = 0;
	uint64_t peak_bytes = 0, peak_instances = 0, peak_primitives = 0, creates = 0, destroys = 0, idle_waits = 0;
	size_t peak_meshes = 0, peak_objects = 0;
	IMeshStorage *MeshStorage() override { return this; }
	IMaterialStorage *MaterialStorage() override { return this; }
	IObjectStorage *ObjectStorage() override { return this; }
	IInstanceStorage *InstanceStorage() override { return this; }
	IFrameFence *Fence() override { return this; }
	Status Create(EngineStage, const RendererConfig &, const SurfaceExtent &) override { return Status::Ok(); }
	void Destroy(EngineStage) noexcept override {}
	Status Resize(const SurfaceExtent &) override { return Status::Ok(); }
	Status RenderFrame() override { ++this->frames.submitted; return Status::Ok(); }
	Status SetPresenting(bool) override { return Status::Ok(); }
	uint32_t LiveObjectCount() const override { return uint32_t(this->meshes.size() + this->materials.size() + this->objects.size() + this->batches.size()); }
	Result<FrameProgress> Progress() override { return this->frames; }
	Status WaitIdle() override { ++this->idle_waits; this->frames.completed = this->frames.submitted; return Status::Ok(); }
	void NextSubmission() { ++this->frames.submitted; }
	Result<uint64_t> CreateNativeMesh(const Scene::MeshDescriptor &mesh, bool dynamic) override
	{
		const auto token = ++this->serial; const auto cost = Cost(mesh); const bool eligible = this->compact_phase && !dynamic;
		const auto hypothetical = eligible ? CompactCost(mesh) : cost;
		this->meshes.emplace(token, Mesh{DescribeMesh(mesh, dynamic), cost, hypothetical, eligible}); this->bytes += cost; this->hypothetical_bytes += hypothetical;
		if (eligible) { ++this->eligible_meshes; ++this->eligible_creates; } ++this->creates; this->Observe(); return token;
	}
	Status UpdateNativeMesh(uint64_t token, const Scene::MeshDescriptor &mesh) override
	{
		auto found = this->meshes.find(token); if (found == this->meshes.end()) return Failure(ErrorCategory::InvalidData, "capacity stale mesh update");
		this->bytes -= found->second.bytes; this->hypothetical_bytes -= found->second.hypothetical_bytes; if (found->second.eligible) --this->eligible_meshes;
		const auto cost = Cost(mesh); found->second = {DescribeMesh(mesh, true), cost, cost, false}; this->bytes += cost; this->hypothetical_bytes += cost; this->Observe(); return Status::Ok();
	}
	Status DestroyNativeMesh(uint64_t token) override
	{
		auto found = this->meshes.find(token);
		if (found == this->meshes.end() || this->Referenced(token, false)) return Failure(ErrorCategory::InvalidData, "capacity stale or bound mesh destroy");
		this->bytes -= found->second.bytes; this->hypothetical_bytes -= found->second.hypothetical_bytes; if (found->second.eligible) --this->eligible_meshes; this->meshes.erase(found); ++this->destroys; return Status::Ok();
	}
	Result<MeshInfo> NativeMeshInfo(uint64_t token) override
	{
		const auto found = this->meshes.find(token); if (found == this->meshes.end()) return Error(ErrorCategory::InvalidData, "capacity stale mesh info"); return found->second.info;
	}
	Result<uint64_t> CreateNativeMaterial(const Scene::MaterialDescriptor &) override { const auto token = ++this->serial; this->materials.insert(token); return token; }
	Status DestroyNativeMaterial(uint64_t token) override
	{
		if (this->Referenced(token, true) || !this->materials.erase(token)) return Failure(ErrorCategory::InvalidData, "capacity stale or bound material destroy"); return Status::Ok();
	}
	Result<uint64_t> CreateNativeObject(uint64_t mesh, uint64_t material, const ObjectDescriptor &descriptor) override
	{
		if (!this->meshes.contains(mesh) || !this->materials.contains(material)) return Error(ErrorCategory::InvalidData, "capacity object assets missing");
		const auto token = ++this->serial; this->objects.emplace(token, Object{mesh, material, descriptor}); this->Observe(); return token;
	}
	Status UpdateNativeObject(uint64_t token, const ObjectDescriptor &descriptor) override
	{
		const auto found = this->objects.find(token); if (found == this->objects.end()) return Failure(ErrorCategory::InvalidData, "capacity stale object update"); found->second.descriptor = descriptor; return Status::Ok();
	}
	Status DestroyNativeObject(uint64_t token) override { return this->objects.erase(token) ? Status::Ok() : Failure(ErrorCategory::InvalidData, "capacity stale object destroy"); }
	Result<uint64_t> CreateNativeInstances(uint64_t mesh, uint64_t material, const Scene::InstanceBatch &batch) override
	{
		if (!this->meshes.contains(mesh) || !this->materials.contains(material)) return Error(ErrorCategory::InvalidData, "capacity instance assets missing");
		const auto token = ++this->serial; this->batches.emplace(token, Batch{mesh, material, batch}); this->instances += batch.instances.size(); this->Observe(); return token;
	}
	Status UpdateNativeInstances(uint64_t token, const Scene::InstanceBatch &batch) override
	{
		const auto found = this->batches.find(token); if (found == this->batches.end()) return Failure(ErrorCategory::InvalidData, "capacity stale instance update");
		this->instances -= found->second.descriptor.instances.size(); found->second.descriptor = batch; this->instances += batch.instances.size(); this->Observe(); return Status::Ok();
	}
	Status DestroyNativeInstances(uint64_t token) override
	{
		const auto found = this->batches.find(token); if (found == this->batches.end()) return Failure(ErrorCategory::InvalidData, "capacity stale instance destroy");
		this->instances -= found->second.descriptor.instances.size(); this->batches.erase(found); return Status::Ok();
	}
	Json State() const
	{
		return {{"mesh_bytes", this->bytes}, {"peak_mesh_bytes", this->peak_bytes}, {"hypothetical_mesh_bytes", this->hypothetical_bytes}, {"peak_hypothetical_mesh_bytes", this->peak_hypothetical_bytes}, {"hypothetical_eligible_meshes", this->eligible_meshes}, {"hypothetical_peak_eligible_meshes", this->peak_eligible_meshes}, {"hypothetical_eligible_creates", this->eligible_creates}, {"meshes", this->meshes.size()}, {"materials", this->materials.size()}, {"objects", this->objects.size()}, {"instance_batches", this->batches.size()}, {"instances", this->instances}, {"primitives", this->objects.size() + this->instances}, {"submitted", this->frames.submitted}, {"completed", this->frames.completed}};
	}
	void CheckIntegrity(const IRenderBackend &backend) const
	{
		uint64_t sum = 0, hypothetical = 0, eligible = 0, count = 0; for (const auto &[token, mesh] : this->meshes) { sum += mesh.bytes; hypothetical += mesh.hypothetical_bytes; eligible += mesh.eligible; CHECK(mesh.hypothetical_bytes <= mesh.bytes); CHECK((mesh.eligible || mesh.hypothetical_bytes == mesh.bytes)); }
		for (const auto &[token, batch] : this->batches) { CHECK(this->meshes.contains(batch.mesh)); CHECK(this->materials.contains(batch.material)); count += batch.descriptor.instances.size(); }
		for (const auto &[token, object] : this->objects) { CHECK(this->meshes.contains(object.mesh)); CHECK(this->materials.contains(object.material)); }
		CHECK(sum == this->bytes); CHECK(hypothetical == this->hypothetical_bytes); CHECK(eligible == this->eligible_meshes); CHECK(count == this->instances);
		/* Backend facade counts are checked separately by the owner (non-const API). */
		CHECK(backend.State() == LifecycleState::Ready);
	}
};

std::string CapacityBytes(const std::filesystem::path &relative)
{
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / relative, std::ios::binary); REQUIRE(file); return {std::istreambuf_iterator<char>(file), {}};
}

void RunTotalCapacity(uint8_t climate, GenworldMaxHeight terrain_type, bool witness = false)
{
	const char *output = std::getenv("WORLD3D_TOTAL_CAPACITY_OUTPUT"); REQUIRE(output);
	const auto config = std::filesystem::path(output).parent_path() / "missing-total-capacity-config.cfg"; REQUIRE_FALSE(std::filesystem::exists(config));
	AutoRestoreBackup config_restore(_config_file, config.string()); AutoRestoreBackup newgame_restore(_settings_newgame); AutoRestoreBackup game_restore(_settings_game);
	InfoFixture fixture; REQUIRE(VideoDriver::GetInstance()->GetName() == "null"); REQUIRE_FALSE(Frontend::ProcessRenderGuard().VoxelEnabled());
	REQUIRE(Frontend::ProcessRenderGuard().EnableVoxelMode(true)); _settings_newgame.difficulty.terrain_type = terrain_type; _settings_newgame.game_creation.snow_coverage = 50;
	Frontend::NativeSimulationPort port; REQUIRE(port.RequestLandscape(1, {Frontend::SeedMode::Exact, 1, 8, 8, climate, false, Frontend::GenerationProfile::FullGame})); REQUIRE(port.PumpGameOwner());
	const auto world = port.TakeCompletedWorld(); REQUIRE(world); auto root = world->snapshot; REQUIRE(root); REQUIRE(root->presentation); REQUIRE(root->width == 256); REQUIRE(root->height == 256); REQUIRE(root->presentation->climate == climate);
	const auto terrain = Frontend::ReadTerrainAppearance(CapacityBytes("assets/world3d/v2/m1/terrain.vox.json")); REQUIRE(terrain);
	const auto water = Frontend::ReadWaterAppearance(CapacityBytes("assets/world3d/v2/m1/water.vox.json")); REQUIRE(water);
	const auto a = CapacityBytes("build/v2/W37-007/packs/trees-lod0.pack.json"), b = CapacityBytes("build/v2/W37-007/packs/trees-lod1.pack.json"), c = CapacityBytes("build/v2/W37-007/packs/trees-lod2.pack.json");
	const auto trees = Frontend::ReadVegetationAppearance(CapacityBytes("build/v2/W37-007/packs/trees.mapping.json"), {a,b,c}); REQUIRE(trees);
	const auto road = Frontend::ReadRoadAppearance(CapacityBytes("assets/world3d/v2/roads/road.vox.json")); REQUIRE(road);
	const auto rail = Frontend::ReadRailAppearance(CapacityBytes("assets/world3d/v2/rail/base.vox.json")); REQUIRE(rail);
	const auto bridge = Frontend::ReadBridgeAppearance(CapacityBytes("assets/world3d/v2/bridges/base.vox.json")); REQUIRE(bridge);
	const auto rail_facilities = Frontend::ReadRailFacilityAppearance(CapacityBytes("assets/world3d/v2/facilities/rail.vox.json")); REQUIRE(rail_facilities);
	const auto road_facilities = Frontend::ReadRoadFacilityAppearance(CapacityBytes("assets/world3d/v2/facilities/road.vox.json")); REQUIRE(road_facilities);
	const auto water_air = Frontend::ReadWaterAirFacilityAppearance(CapacityBytes("assets/world3d/v2/facilities/water-air.vox.json")); REQUIRE(water_air);
	const auto towns = Frontend::ReadTownAppearance(CapacityBytes("assets/world3d/v2/structures/towns.vox.json")); REQUIRE(towns);
	const auto industries = Frontend::ReadIndustryAppearance(CapacityBytes("assets/world3d/v2/structures/industries.vox.json")); REQUIRE(industries);
	const auto objects = Frontend::ReadObjectAppearance(CapacityBytes("assets/world3d/v2/structures/objects.vox.json")); REQUIRE(objects);
	const auto scenery = Frontend::ReadSceneryAppearance(CapacityBytes("assets/world3d/v2/scenery/base.vox.json")); REQUIRE(scenery);
	std::vector<SceneryWitness::Site> sites;
	if (witness) {
		sites = SceneryWitness::Select(*root,scenery.Value(),*trees.Value(),climate);
		SceneryWitness::Isolate(sites); REQUIRE(Snapshot::PublishAfterGameTick()); root = Snapshot::LatestTickSnapshot(); REQUIRE(root);
	}
	const auto original_map = InfoMapBytes(); const auto original_hash = Snapshot::HashContent(*root); Snapshot::ContentHasher map_hash; for (auto word : original_map) map_hash.Add(word);

	Frontend::DevicePalette palette; for (unsigned i = 0; i < palette.size(); ++i) { const auto colour = _cur_palette.palette[GetColourGradient(static_cast<Colours>(i), Shade::Normal).p]; palette[i] = {colour.r/255.f,colour.g/255.f,colour.b/255.f,1}; for (unsigned channel = 0; channel < 3; ++channel) { auto &v = palette[i][channel]; v = v <= .04045f ? v/12.92f : std::pow((v+.055f)/1.055f,2.4f); } }
	Landscape::TerrainPainter paint = [art=terrain.Value()](const auto &input, const auto &raw, uint8_t climate) { const auto styled = Frontend::PaintVoxelTerrain(input,raw,climate,art); const auto wet = styled ? Frontend::MaskWetTerrain(input,*styled) : styled; return wet ? Frontend::MaskVoxelTunnelPortals(input,*wet) : wet; };
	Landscape::WaterPainter wet{[art=water.Value()](const auto &input) { return Frontend::BuildVoxelWater(input,art); }, Frontend::VoxelWaterMaterial()};
	Scene::MaterialDescriptor material; material.roughness = 1;
	Landscape::VegetationPainter forest{[art=trees.Value()](const auto &input, uint8_t climate) { return Frontend::BuildVoxelVegetation(input,climate,*art); }, trees.Value()->models, material};
	Landscape::RoadPainter pavement{[r=road.Value(), l=rail.Value(), b=bridge.Value()](const auto &input)->std::optional<Landscape::RoadProxy> { auto out = Frontend::BuildVoxelInfrastructure(input,r,l); const auto structures = Frontend::BuildVoxelStructures(input,b,r,l); if (!out || !structures) return {}; const auto offset = uint32_t(out->mesh.vertices.size()); out->mesh.vertices.insert(out->mesh.vertices.end(),structures->vertices.begin(),structures->vertices.end()); for (auto index : structures->indices) out->mesh.indices.push_back(offset+index); out->mesh.faces.insert(out->mesh.faces.end(),structures->faces.begin(),structures->faces.end()); return out; }, Landscape::RoadProxyMaterial()};
	const CameraDomain domain{{{0,0,0},{float(root->width),witness ? MAX_TILE_HEIGHT*Coordinate::HEIGHT_SCALE : 66.f,float(root->height)}},witness ? 800.f/600 : 1.f};
	auto state = InitialCameraState(domain); REQUIRE(state);
	if (!witness) { state->pitch = 85; state->fov = 80; state->distance = 1024; }
	// Same terrain sampling, pixel clamp and clearance order as StrategyLimitedDomain.
	const auto limit = [&](CameraState &candidate) {
		return LimitStrategyCamera(candidate,domain,[&](float x,float z)->std::optional<float> {
			const int px = int(std::clamp(x,0.f,float(root->width-1))*TILE_SIZE), py = int(std::clamp(z,0.f,float(root->height-1))*TILE_SIZE);
			return GetSlopePixelZ(px,py)*Coordinate::HEIGHT_SCALE/TILE_HEIGHT;
		});
	};
	auto initial_domain = witness ? limit(*state) : std::optional(domain); REQUIRE(initial_domain);
	auto camera = BuildCameraMatrices(*state,*initial_domain); REQUIRE(camera);
	CameraState desired = *state, presented = *state; CameraAnimator animator;
	const auto visible = Landscape::SelectVisibleChunks(*camera,ClipDepth::ZeroToOne,256,256,0,66); REQUIRE(visible);
	const auto coverage = Landscape::SelectCoverageBatches(*visible,256,256,256); REQUIRE(coverage);
	const bool camera_complete = visible->size() == 256 && std::all_of(visible->begin(),visible->end(),[](const auto &v) { return v.in_frustum; }) && coverage->size() == 256 && std::all_of(coverage->begin(),coverage->end(),[](const auto &v) { return v.span == 1; });

	auto owned_session = std::make_unique<CapacitySession>(); auto &ledger = *owned_session; OgreRenderBackend backend(std::move(owned_session),{}); REQUIRE(backend.Initialize(witness ? SurfaceExtent{800,600,800,600} : SurfaceExtent{640,640,640,640}));
	Landscape::LandscapeScene landscape(backend,root,256,std::move(paint),std::move(wet),std::move(forest),std::move(pavement)); REQUIRE(backend.Meshes()->LiveCount() == 42);
	Picking::InspectionProxyScene inspection(backend,true,rail_facilities.Value(),road_facilities.Value(),water_air.Value(),towns.Value(),industries.Value(),objects.Value(),scenery.Value()); Frontend::SignalPresenter signals(backend);
	const char *mode = std::getenv("OPENTTD_WORLD3D_INSPECTION_FIXTURE"); const bool diagnostic = Picking::InspectionFixtureEnabled(mode ? mode : "",Landscape::vs1_preview.Active());
	Json stages = Json::array(); stages.push_back({{"phase","preloaded42"},{"resources",ledger.State()}});
	const auto check = [&] { ledger.CheckIntegrity(backend); CHECK(ledger.LiveObjectCount() == backend.Meshes()->LiveCount()+backend.Materials()->UniqueCount()+backend.Objects()->LiveCount()+backend.Instances()->LiveCount()); };
	const auto frame = [&](const auto &snapshot)->Status {
		if (witness) ledger.NextSubmission();
		// Original-GUI Cocoa Prepare owns this exact live-edit barrier/order.
		ledger.compact_phase = true; auto status = landscape.UpdateEdits(snapshot,*camera); ledger.compact_phase = false; if (!status) return status;
		status = signals.Update(*snapshot,palette,0); if (!status) return status;
		ledger.compact_phase = !diagnostic; status = inspection.Update(snapshot,diagnostic,{},&palette); ledger.compact_phase = false; if (!status) return status;
		ledger.compact_phase = true; status = landscape.Commit(); ledger.compact_phase = false; return status;
	};
	const auto ready = [&] { const auto stats = landscape.Statistics(); return stats.render_batches && stats.ready_batches == stats.render_batches && !stats.pending_jobs; };
	const auto settle = [&](const auto &snapshot)->Status {
		const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(120);
		for (;;) {
			const auto status = frame(snapshot); if (!status) return status;
			if (ready()) break;
			if (std::chrono::steady_clock::now() >= deadline) return Failure(ErrorCategory::Internal,"CPU capacity initial settle timeout");
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		check(); return Status::Ok();
	};
	auto diagnostic_status = settle(root); const bool initial_settled = bool(diagnostic_status);
	stages.push_back({{"phase",initial_settled ? "initial_settled" : "initial_incomplete"},{"resources",ledger.State()}}); CHECK(InfoMapBytes() == original_map); CHECK(Snapshot::HashContent(*root) == original_hash);
	const auto views = landscape.View(); const bool details_complete = camera_complete && views.size() == 256 && std::all_of(views.begin(),views.end(),[](const auto &v) { return v.ready && v.batch.span == 1; }) && landscape.Statistics().detailed_resident == 256;
	std::optional<TileIndex> field; for (auto tile : Map::Iterate()) if (IsTileType(tile,TileType::Clear) && GetClearGround(tile) == ClearGround::Fields && !IsSnowTile(tile) && (GetIndustryIndexOfField(tile) != IndustryID::Invalid() || GetFieldType(tile) < 7)) { field = tile; break; }
	bool transitioned = false; if (!witness && field && initial_settled) { const auto before = GetFieldType(*field); for (unsigned loop = 0; loop < 8; ++loop) _tile_type_procs[TileType::Clear]->tile_loop_proc(*field); REQUIRE(Snapshot::PublishAfterGameTick()); const auto changed = Snapshot::LatestTickSnapshot(); REQUIRE(changed); REQUIRE(changed->world_epoch == root->world_epoch); REQUIRE(changed->revision > root->revision); const auto after_map = InfoMapBytes(); const auto after_hash = Snapshot::HashContent(*changed); transitioned = IsTileType(*field,TileType::Clear) && GetClearGround(*field) == ClearGround::Fields && GetFieldType(*field) != before; ledger.NextSubmission(); diagnostic_status = settle(changed); CHECK(InfoMapBytes() == after_map); CHECK(Snapshot::HashContent(*changed) == after_hash); stages.push_back({{"phase",diagnostic_status ? "field_after8_native_loops" : "field_replacement_incomplete"},{"field_before",before},{"field_after",GetFieldType(*field)},{"resources",ledger.State()}}); }
	Json sequence = Json::array(); unsigned witness_poses = 0, witness_fields = 0; size_t expected_poses = 0;
	for (const auto &site : sites) expected_poses += 4 + (!site.tree && site.kind == unsigned(Snapshot::GroundClass::Fields) ? 4 : 0);
	const auto state_json = [](const CameraState &v) { return Json{{"target",{v.target.x,v.target.y,v.target.z}},{"yaw",v.yaw},{"pitch",v.pitch},{"distance",v.distance},{"fov",v.fov},{"near",v.near_plane},{"far",v.far_plane}}; };
	const auto record = [&](std::string_view phase,size_t site,unsigned pose,size_t lod) {
		Json selected = Json::array(), batches = Json::array();
		const auto visible = Landscape::SelectVisibleChunks(*camera,ClipDepth::ZeroToOne,root->width,root->height,0,66); REQUIRE(visible);
		for (const auto &v : *visible) selected.push_back({{"x",v.key.x},{"y",v.key.y},{"in_frustum",v.in_frustum}});
		for (const auto &v : landscape.View()) batches.push_back({{"x",v.batch.origin.x},{"y",v.batch.origin.y},{"span",v.batch.span},{"ready",v.ready}});
		sequence.push_back({{"phase",phase},{"site",site},{"pose",pose},{"tree_lod",lod},{"revision",root->revision},{"desired",state_json(desired)},{"presented",state_json(presented)},{"view_projection",camera->view_projection.values},{"visible_with_halo",selected},{"actual_batches_with_prefetch",batches},{"resources",ledger.State()}});
	};
	if (witness && initial_settled) {
		record("initial_strategy32",0,0,0);
		auto source_map = original_map; auto source_hash = original_hash;
		for (size_t index = 0; index < sites.size() && diagnostic_status; ++index) {
			const auto &site = sites[index]; const bool is_field = !site.tree && site.kind == unsigned(Snapshot::GroundClass::Fields);
			for (unsigned pass = 0; pass < (is_field ? 2u : 1u) && diagnostic_status; ++pass) {
				for (unsigned pose = 0; pose < 4 && diagnostic_status; ++pose) {
					const auto bounds = SceneryWitness::Bounds(root,site,inspection.View(),*trees.Value(),*camera);
					// Center uses the previous desired yaw; the native fixture rotates afterwards.
					REQUIRE(CenterCameraOnBounds(desired,domain,bounds.bounds));
					auto rotation_domain = limit(desired); REQUIRE(rotation_domain);
					CameraRotateController rotate; PointerCaptureController capture; const SurfaceExtent extent{800,600,800,600}; const LogicalPoint anchor{400,300};
					REQUIRE(rotate.Begin(desired,*rotation_domain,extent,anchor,{PointerConsumer::World},true,capture));
					rotation_domain = limit(desired); REQUIRE(rotation_domain);
					REQUIRE(rotate.Update(desired,*rotation_domain,extent,{anchor.x-4*(pose*90.f-desired.yaw),anchor.y-4*(55-desired.pitch)},capture)); rotate.End(capture); REQUIRE(limit(desired));
					const auto deadline = std::chrono::steady_clock::now()+std::chrono::seconds(120);
					for (;;) {
						const auto limited = limit(desired); REQUIRE(limited);
						REQUIRE(animator.Advance(presented,desired,*limited,.05,_settings_client.gui.world3d_camera_smoothing));
						REQUIRE(limit(presented)); auto frame_state = presented; const auto frame_domain = limit(frame_state); REQUIRE(frame_domain);
						camera = BuildCameraMatrices(frame_state,*frame_domain); REQUIRE(camera);
						diagnostic_status = frame(root);
						if (!diagnostic_status) { record("steering_incomplete",index,pose,bounds.tree_lod); break; }
						const auto shown_bounds = SceneryWitness::Bounds(root,site,inspection.View(),*trees.Value(),*camera);
						record(pass ? "field_transition_steering" : "steering",index,pose,shown_bounds.tree_lod);
						const bool at_pose = std::abs(desired.distance-presented.distance)<=.01f && std::hypot(desired.target.x-presented.target.x,desired.target.y-presented.target.y,desired.target.z-presented.target.z)<=.01f && std::abs(std::remainder(desired.yaw-presented.yaw,360.f))<=.01f && std::abs(desired.pitch-presented.pitch)<=.01f;
						if (at_pose && ready()) { ++witness_poses; record(pass ? "field_transition_ready" : "pose_ready",index,pose,shown_bounds.tree_lod); check(); break; }
						if (std::chrono::steady_clock::now()>=deadline) { diagnostic_status=Failure(ErrorCategory::Internal,"CPU witness camera/stream settle timeout"); break; }
						std::this_thread::sleep_for(std::chrono::milliseconds(1));
					}
				}
				CHECK(InfoMapBytes()==source_map); CHECK(Snapshot::HashContent(*root)==source_hash);
				if (is_field && pass==0 && diagnostic_status) {
					const auto tile=TileIndex{site.key.authoritative_id}; REQUIRE(IsTileType(tile,TileType::Clear)); REQUIRE(GetClearGround(tile)==ClearGround::Fields); const auto before=GetFieldType(tile);
					for (unsigned loop=0;loop<8;++loop) _tile_type_procs[TileType::Clear]->tile_loop_proc(tile);
					REQUIRE(IsTileType(tile,TileType::Clear)); REQUIRE(GetClearGround(tile)==ClearGround::Fields); REQUIRE(GetFieldType(tile)!=before);
					REQUIRE(Snapshot::PublishAfterGameTick()); const auto previous=root; root=Snapshot::LatestTickSnapshot(); REQUIRE(root); REQUIRE(root->world_epoch==previous->world_epoch); REQUIRE(root->revision>previous->revision);
					const auto &rows=*root->chunks->at({TileX(tile)/16,TileY(tile)/16}).terrain; const auto copied=std::ranges::find(rows,site.key,&Snapshot::TerrainRecord::key); REQUIRE(copied!=rows.end()); REQUIRE(copied->field_type==GetFieldType(tile)+1);
					source_map=InfoMapBytes(); source_hash=Snapshot::HashContent(*root); transitioned=true; ++witness_fields;
					diagnostic_status=settle(root); record("field_after8_native_loops",index,0,0);
					CHECK(InfoMapBytes()==source_map); CHECK(Snapshot::HashContent(*root)==source_hash);
				}
			}
		}
	}

	const std::string failure = diagnostic_status ? "" : diagnostic_status.GetError().DebugMessage();
	const bool retirement_bound = !diagnostic_status && diagnostic_status.GetError().Category() == ErrorCategory::Unsupported && (diagnostic_status.GetError().Message() == "retirement queue full" || diagnostic_status.GetError().Message() == "GPU retirement backpressure");
	const auto before_clear = ledger.State(); REQUIRE(signals.Clear()); REQUIRE(inspection.Clear()); REQUIRE(landscape.Clear()); check(); CHECK(ledger.LiveObjectCount() == 0); CHECK(ledger.creates == ledger.destroys); stages.push_back({{"phase","epoch_clear"},{"world_epoch",root->world_epoch},{"resources",ledger.State()}}); REQUIRE(backend.Shutdown());
	Json report{{"scope","CPU callbacks only; original FullGame seed1/256/snow50, complete Inspection+Landscape+Signals on one backend"},{"climate",climate},{"terrain",uint8_t(terrain_type)},{"map_hash",map_hash.Value()},{"snapshot_hash",original_hash},{"snapshot_company_count",root->presentation->companies.size()},{"company_scope","Null video; no native startup company scope or native map identity proof"},{"proof_status","NO_TOTAL_PROOF_FOR_NATIVE: native root/company identity, hover/placement and native frame admission are not witnessed"},{"cpu_allworld_camera_complete",camera_complete},{"cpu_all256_details_complete",details_complete},{"cpu_native_field_transition",transitioned},{"world_cache_limit",256},{"tree_preloaded_meshes",42},{"capture_formula","80V+4I per live successful mesh token; callback high-water includes transient create-before-destroy"},{"retirement_scope","Completion held until source WaitIdle; no modeled Metal lag. Explicit epoch clear; no new-world generation/reinit proof"},{"signal_clock_ms",0},{"diagnostics_enabled",diagnostic},{"excluded","GUI textures; inactive placement/hover variants; actual Metal allocation and admission"},{"peak_mesh_bytes",ledger.peak_bytes},{"peak_meshes",ledger.peak_meshes},{"peak_objects",ledger.peak_objects},{"peak_instances",ledger.peak_instances},{"peak_primitives",ledger.peak_primitives},{"mesh_byte_limit",128u*1024u*1024u},{"peak_mesh_bytes_within_limit",ledger.peak_bytes <= 128u*1024u*1024u},{"object_limit",65535},{"peak_objects_within_limit",ledger.peak_objects <= 65535},{"primitive_limit",65535},{"peak_primitives_within_limit",ledger.peak_primitives <= 65535},{"instance_limit",1024u*1024u},{"peak_instances_within_limit",ledger.peak_instances <= 1024u*1024u},{"creates",ledger.creates},{"destroys",ledger.destroys},{"source_idle_waits",ledger.idle_waits},{"before_clear",before_clear},{"stages",stages}};
	report["diagnostic_status"] = failure.empty() ? "CPU_SCENARIO_COMPLETED" : failure;
	report["source_retirement_bound_reached"] = retirement_bound;
	report["cpu_scope_complete"] = bool(diagnostic_status) && details_complete && transitioned;
	report["native_comparison_scope"] = "Pre-isolation root: native Select clears House/Trees through original commands near witnesses. Full settings/GRF/script fingerprint and native root hashes are not established; no-company is not the only difference.";
	report["peak_mesh_count_within_limit"] = ledger.peak_meshes <= 65535;
	report["hypothetical_peak_mesh_bytes"] = ledger.peak_hypothetical_bytes;
	report["hypothetical_peak_mesh_bytes_within_limit"] = ledger.peak_hypothetical_bytes <= 128u*1024u*1024u;
	report["hypothetical_eligible_creates"] = ledger.eligible_creates; report["hypothetical_peak_eligible_meshes"] = ledger.peak_eligible_meshes;
	report["hypothetical_metric_scope_complete"] = !diagnostic;
	report["hypothetical_metric_scope"] = "Strict17tuple unique referenced vertices (including sign0), 80V+4I, immutable Creates only during Landscape UpdateEdits/Commit and non-diagnostic Inspection.Update.42tree preloads, Signal/device phase, all dynamic Creates/Updates remain actual. Tangent presence remains per mesh; scenery already indexed is unchanged. Diagnostic Inspection remains actual and makes metric scope incomplete. This is a phase-scoped hypothetical cost, no uploaded buffer or renderer change, no native proof/retry authorization.";

	if (witness) {
		report["scope"]="CPU_WITNESS_SEQUENCE: post-original-isolation root; initial strategy32 plus selected sites/four yaw/field8loops on one counted backend";
		report["proof_status"]="CPU_WITNESS_SEQUENCE; conditional native root/settings/viewport/timing scope, not whole-native proof or retry authorization";
		report["cpu_scope_complete"]=bool(diagnostic_status) && witness_poses==expected_poses;
		report["witness_poses"]=witness_poses; report["expected_witness_poses"]=expected_poses; report["witness_field_transitions"]=witness_fields;
		report["cpu_sequence"]=std::move(sequence); report["final_snapshot_hash"]=Snapshot::HashContent(*root);
		report["camera_input"]={{"logical_extent",{800,600}},{"drawable_extent",{800,600}},{"nominal_viewport",{0,0,800,600}},{"center_aspect",800.f/600},{"projection_aspect",800.f/600},{"smoothing",bool(_settings_client.gui.world3d_camera_smoothing)},{"steering_max_dt",.05},{"initial",state_json(*state)}};
		report["native_comparison_scope"]="Shared exact Select/isolation/bounds and original field callback. CPU uses nominal full800x600 viewport and fresh initial camera per climate; actual Cocoa viewport, native startup/company/settings/GRF/scripts/root identity, async timing/prefetch and cross-world handoff are not witnessed. Wall-clock Landscape prefetch remains real CPU timing; fixed .05 steering is representative, not a formal all-path bound.";
		Json selected=Json::array(); for (const auto &site:sites) selected.push_back({{"tile",site.key.authoritative_id},{"tree",site.tree},{"kind",site.kind},{"snowy",site.snowy},{"group",site.group}}); report["witness_sites"]=std::move(selected);
	}

	std::ofstream file(output); REQUIRE(file); file << report.dump(2) << '\n'; REQUIRE(file.good());
	std::printf("W44-005 CPU total capacity climate=%u peakBytes=%llu peakPrimitives=%llu all256=%u fieldTransition=%u nativeTotalProof=0 status=%s output=%s\n",unsigned(climate),static_cast<unsigned long long>(ledger.peak_bytes),static_cast<unsigned long long>(ledger.peak_primitives),unsigned(details_complete),unsigned(transitioned),failure.empty() ? "completed" : failure.c_str(),output); std::fflush(stdout);
	// Expected queue saturation is a diagnostic limitation, never a total proof.
	// Any other engine failure still fails the test after writing evidence/cleanup.
	const bool expected_status = bool(diagnostic_status) || retirement_bound; INFO(failure); CHECK(expected_status);
}
}

// Exactly one literal case per fresh process: the render guard is monotonic.
TEST_CASE("diagnostic W44-005 total capacity Temperate Flat", "[.world3d-total-capacity]") { RunTotalCapacity(0,GenworldMaxHeight::Flat); }
TEST_CASE("diagnostic W44-005 total capacity Arctic Hilly", "[.world3d-total-capacity]") { RunTotalCapacity(1,GenworldMaxHeight::Hilly); }
TEST_CASE("diagnostic W44-005 total capacity Tropic Flat", "[.world3d-total-capacity]") { RunTotalCapacity(2,GenworldMaxHeight::Flat); }
TEST_CASE("diagnostic W44-005 total capacity Toyland Flat", "[.world3d-total-capacity]") { RunTotalCapacity(3,GenworldMaxHeight::Flat); }

TEST_CASE("diagnostic W44-005 witness capacity Temperate Flat", "[.world3d-witness-capacity]") { RunTotalCapacity(0,GenworldMaxHeight::Flat,true); }
TEST_CASE("diagnostic W44-005 witness capacity Arctic Hilly", "[.world3d-witness-capacity]") { RunTotalCapacity(1,GenworldMaxHeight::Hilly,true); }
TEST_CASE("diagnostic W44-005 witness capacity Tropic Flat", "[.world3d-witness-capacity]") { RunTotalCapacity(2,GenworldMaxHeight::Flat,true); }
TEST_CASE("diagnostic W44-005 witness capacity Toyland Flat", "[.world3d-witness-capacity]") { RunTotalCapacity(3,GenworldMaxHeight::Flat,true); }
