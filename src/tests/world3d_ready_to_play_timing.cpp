/* OpenTTD-3D, GNU GPL version 2. CPU preparation diagnostic; never starts a GPU. */
#include "../stdafx.h"
#include "../world3d/coordinate.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../core/random_func.hpp"
#include "../genworld.h"
#include "../ai/ai.hpp"
#include "../game/game.hpp"
#include "../world3d/frontend/generation_readiness.h"
#include "../progress.h"
#include "../landscape.h"
#include "../palette_func.h"
#include "../world3d/backend/ogre_backend.h"
#include "../world3d/frontend/catalog_infrastructure.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/frontend/terrain_presenter.h"
#include "../world3d/frontend/water_presenter.h"
#include "../world3d/frontend/vegetation_presenter.h"
#include "../world3d/frontend/road_presenter.h"
#include "../world3d/frontend/rail_presenter.h"
#include "../world3d/frontend/bridge_presenter.h"
#include "../world3d/frontend/signal_presenter.h"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/math/camera_limits.h"
#include "../world3d/package_root.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/scene/instance_batch.h"
#include "../world3d/snapshot/content_hash.h"
#include "world3d_v2_info_fixture.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <sys/resource.h>
#include <sys/utsname.h>
#include <thread>
#if defined(__APPLE__)
#include <mach/mach.h>
#include <sys/sysctl.h>
#endif

extern std::string _config_file;
extern void MakeNewgameSettingsLive();
using namespace World3D;
using namespace World3D::Backend;
namespace {
using Json = nlohmann::json;
using Clock = std::chrono::steady_clock;

/** Same resource seams as CapacitySession; no retained vertex bytes or hypothetical compaction. */
class ReadyTimingSession final : public IEngineSession, public IMeshStorage, public IMaterialStorage, public IObjectStorage, public IInstanceStorage, public IFrameFence {
	std::map<uint64_t,MeshInfo> meshes;
	std::set<uint64_t> materials;
	std::map<uint64_t,std::array<uint64_t,2>> objects,batches;
	std::array<std::map<uint64_t,size_t>,2> references;
	uint64_t serial=0;
	bool Bound(uint64_t token,bool material) const {
		return this->references[material?1:0].contains(token);
	}
	void Bind(const std::array<uint64_t,2> &assets) {for(unsigned i=0;i<2;++i)++this->references[i][assets[i]];}
	void Unbind(const std::array<uint64_t,2> &assets) {for(unsigned i=0;i<2;++i){auto &counts=this->references[i];const auto at=counts.find(assets[i]);if(!--at->second)counts.erase(at);}}
public:
	std::array<uint64_t,4> creates{},updates{},destroys{};
	uint64_t waits=0;
	IMeshStorage *MeshStorage() override {return this;}
	IMaterialStorage *MaterialStorage() override {return this;}
	IObjectStorage *ObjectStorage() override {return this;}
	IInstanceStorage *InstanceStorage() override {return this;}
	IFrameFence *Fence() override {return this;}
	Status Create(EngineStage,const RendererConfig &,const SurfaceExtent &) override {return Status::Ok();}
	void Destroy(EngineStage) noexcept override {}
	Status Resize(const SurfaceExtent &) override {return Status::Ok();}
	Status RenderFrame() override {return Failure(ErrorCategory::Unsupported,"CPU diagnostic cannot present");}
	Status SetPresenting(bool) override {return Status::Ok();}
	uint32_t LiveObjectCount() const override {return uint32_t(this->meshes.size()+this->materials.size()+this->objects.size()+this->batches.size());}
	Result<FrameProgress> Progress() override {return FrameProgress{1,1};}
	Status WaitIdle() override {++this->waits;return Status::Ok();}
	Result<uint64_t> CreateNativeMesh(const Scene::MeshDescriptor &mesh,bool dynamic) override {const auto id=++this->serial;this->meshes.emplace(id,DescribeMesh(mesh,dynamic));++this->creates[0];return id;}
	Status UpdateNativeMesh(uint64_t id,const Scene::MeshDescriptor &mesh) override {const auto found=this->meshes.find(id);if(found==this->meshes.end())return Failure(ErrorCategory::InvalidData,"unknown diagnostic mesh");found->second=DescribeMesh(mesh,true);++this->updates[0];return Status::Ok();}
	Status DestroyNativeMesh(uint64_t id) override {if(this->Bound(id,false) || !this->meshes.erase(id))return Failure(ErrorCategory::InvalidData,"bound or unknown diagnostic mesh");++this->destroys[0];return Status::Ok();}
	Result<MeshInfo> NativeMeshInfo(uint64_t id) override {const auto found=this->meshes.find(id);if(found==this->meshes.end())return Error(ErrorCategory::InvalidData,"unknown diagnostic mesh");return found->second;}
	Result<uint64_t> CreateNativeMaterial(const Scene::MaterialDescriptor &) override {const auto id=++this->serial;this->materials.insert(id);++this->creates[1];return id;}
	Status DestroyNativeMaterial(uint64_t id) override {if(this->Bound(id,true) || !this->materials.erase(id))return Failure(ErrorCategory::InvalidData,"bound or unknown diagnostic material");++this->destroys[1];return Status::Ok();}
	Result<uint64_t> CreateNativeObject(uint64_t mesh,uint64_t material,const ObjectDescriptor &) override {if(!this->meshes.contains(mesh) || !this->materials.contains(material))return Error(ErrorCategory::InvalidData,"diagnostic object assets missing");const auto id=++this->serial;const std::array assets{mesh,material};this->objects.emplace(id,assets);this->Bind(assets);++this->creates[2];return id;}
	Status UpdateNativeObject(uint64_t id,const ObjectDescriptor &) override {if(!this->objects.contains(id))return Failure(ErrorCategory::InvalidData,"unknown diagnostic object");++this->updates[2];return Status::Ok();}
	Status DestroyNativeObject(uint64_t id) override {const auto at=this->objects.find(id);if(at==this->objects.end())return Failure(ErrorCategory::InvalidData,"unknown diagnostic object");this->Unbind(at->second);this->objects.erase(at);++this->destroys[2];return Status::Ok();}
	Result<uint64_t> CreateNativeInstances(uint64_t mesh,uint64_t material,const Scene::InstanceBatch &) override {if(!this->meshes.contains(mesh) || !this->materials.contains(material))return Error(ErrorCategory::InvalidData,"diagnostic instance assets missing");const auto id=++this->serial;const std::array assets{mesh,material};this->batches.emplace(id,assets);this->Bind(assets);++this->creates[3];return id;}
	Status UpdateNativeInstances(uint64_t id,const Scene::InstanceBatch &) override {if(!this->batches.contains(id))return Failure(ErrorCategory::InvalidData,"unknown diagnostic instances");++this->updates[3];return Status::Ok();}
	Status DestroyNativeInstances(uint64_t id) override {const auto at=this->batches.find(id);if(at==this->batches.end())return Failure(ErrorCategory::InvalidData,"unknown diagnostic instances");this->Unbind(at->second);this->batches.erase(at);++this->destroys[3];return Status::Ok();}
	Json State() const {return {{"live",{this->meshes.size(),this->materials.size(),this->objects.size(),this->batches.size()}},{"creates",this->creates},{"updates",this->updates},{"destroys",this->destroys},{"idle_waits",this->waits}};}
};
uint64_t ReadyMapHash()
{
	Snapshot::ContentHasher hash;hash.Add(Map::SizeX());hash.Add(Map::SizeY());
	for (auto tile:Map::Iterate()) {hash.Add(tile.type());hash.Add(tile.height());hash.Add(tile.m1());hash.Add(tile.m2());hash.Add(tile.m3());hash.Add(tile.m4());hash.Add(tile.m5());hash.Add(tile.m6());hash.Add(tile.m7());hash.Add(tile.m8());}
	return hash.Value();
}
uint64_t ReadyRss()
{
#if defined(__APPLE__)
	mach_task_basic_info_data_t info{};mach_msg_type_number_t count=MACH_TASK_BASIC_INFO_COUNT;
	return task_info(mach_task_self(),MACH_TASK_BASIC_INFO,reinterpret_cast<task_info_t>(&info),&count)==KERN_SUCCESS?info.resident_size:0;
#else
	rusage info{};return getrusage(RUSAGE_SELF,&info)==0?uint64_t(info.ru_maxrss)*1024:0;
#endif
}
Json ReadyStats(const Landscape::LandscapeSceneStats &v)
{
	return {{"mandatory",v.mandatory_chunks},{"batches",v.render_batches},{"ready",v.ready_batches},{"proxies",v.proxy_batches},{"pending",v.pending_jobs},{"resident",v.detailed_resident},{"builds",v.component_builds},{"uploads",v.component_uploads},{"upload_batches",v.uploads},{"uploaded_bytes",v.uploaded_bytes},{"presentation_uploads",v.presentation_uploads},{"validations",v.chunk_validations},{"source_revision",v.source_revision}};
}
}

TEST_CASE("W44-010 CPU ledger retains binding lifetime checks for shared objects and batches")
{
	ReadyTimingSession ledger;const auto geometry=Scene::BuildDiagnosticProxy(Scene::ProxyClass::Structure);REQUIRE(geometry);
	const auto mesh=ledger.CreateNativeMesh(geometry->mesh,false),unused=ledger.CreateNativeMesh(geometry->mesh,false);
	const auto material=ledger.CreateNativeMaterial({}),other=ledger.CreateNativeMaterial({});REQUIRE(mesh);REQUIRE(unused);REQUIRE(material);REQUIRE(other);
	REQUIRE_FALSE(ledger.CreateNativeObject(0,material.Value(),{}));REQUIRE_FALSE(ledger.CreateNativeInstances(mesh.Value(),0,{}));
	const auto object=ledger.CreateNativeObject(mesh.Value(),material.Value(),{}),shared=ledger.CreateNativeObject(mesh.Value(),other.Value(),{}),batch=ledger.CreateNativeInstances(mesh.Value(),material.Value(),{});REQUIRE(object);REQUIRE(shared);REQUIRE(batch);
	REQUIRE_FALSE(ledger.DestroyNativeMesh(mesh.Value()));REQUIRE_FALSE(ledger.DestroyNativeMaterial(material.Value()));
	REQUIRE(ledger.DestroyNativeMesh(unused.Value()));REQUIRE_FALSE(ledger.DestroyNativeMesh(unused.Value()));
	REQUIRE(ledger.DestroyNativeObject(object.Value()));REQUIRE_FALSE(ledger.DestroyNativeObject(object.Value()));
	REQUIRE_FALSE(ledger.DestroyNativeMesh(mesh.Value()));REQUIRE_FALSE(ledger.DestroyNativeMaterial(material.Value()));
	REQUIRE(ledger.DestroyNativeInstances(batch.Value()));REQUIRE_FALSE(ledger.DestroyNativeInstances(batch.Value()));
	REQUIRE(ledger.DestroyNativeMaterial(material.Value()));REQUIRE_FALSE(ledger.DestroyNativeMesh(mesh.Value()));
	REQUIRE_FALSE(ledger.DestroyNativeMaterial(other.Value()));REQUIRE(ledger.DestroyNativeObject(shared.Value()));
	REQUIRE(ledger.DestroyNativeMesh(mesh.Value()));REQUIRE(ledger.DestroyNativeMaterial(other.Value()));
	CHECK(ledger.LiveObjectCount()==0);CHECK(ledger.creates==ledger.destroys);
}

TEST_CASE("W44-010 native generated world CPU ready and quiet frame timing", "[.world3d-ready-timing]")
{
	namespace fs=std::filesystem;
	const char *temporary=std::getenv("TMPDIR"),*output=std::getenv("WORLD3D_READY_TIMING_OUTPUT"),*executable=std::getenv("WORLD3D_READY_PACKAGE_EXECUTABLE");
	REQUIRE(temporary);REQUIRE(output);REQUIRE(executable);
	const auto workspace=fs::canonical(fs::path(__FILE__).parent_path().parent_path().parent_path()),scratch=fs::canonical(temporary);
	const auto inside=[](const fs::path &parent,const fs::path &child){const auto relative=child.lexically_relative(parent);return !relative.empty() && !relative.is_absolute() && *relative.begin()!="..";};
	REQUIRE(inside(workspace/"build/v2",scratch));const fs::path report(output);REQUIRE(report.is_absolute());REQUIRE(fs::canonical(report.parent_path())==scratch);REQUIRE_FALSE(fs::exists(report));
	uint8_t bits=9;if(const char *size=std::getenv("WORLD3D_READY_MAP_LOG2")){REQUIRE((std::string_view(size)=="9" || std::string_view(size)=="10" || std::string_view(size)=="11"));bits=uint8_t(std::stoi(size));}
	const char *motion_option=std::getenv("WORLD3D_READY_MOTION");const bool motion=motion_option && std::string_view(motion_option)=="1";
	const char *builders_option=std::getenv("WORLD3D_READY_BUILDERS");const bool builders=builders_option && std::string_view(builders_option)=="1";if(builders)REQUIRE(bits==11);
	std::unique_ptr<FILE,decltype(&std::fclose)> file(std::fopen(report.c_str(),"wx"),&std::fclose);REQUIRE(file);
	const auto started=Clock::now();const auto elapsed=[&]{return std::chrono::duration<double,std::milli>(Clock::now()-started).count();};
	ReadyTimingSession *ledger=nullptr;Landscape::LandscapeScene *landscape=nullptr;
	const auto write=[&](Json row){row["elapsed_ms"]=elapsed();row["rss_bytes"]=ReadyRss();if(ledger)row["resources"]=ledger->State();if(landscape)row["landscape"]=ReadyStats(landscape->Statistics());const auto bytes=row.dump()+"\n";REQUIRE(std::fwrite(bytes.data(),1,bytes.size(),file.get())==bytes.size());REQUIRE(std::fflush(file.get())==0);};
	const auto stage=[&](std::string_view name,int frame,auto &&work){write({{"event","begin"},{"stage",name},{"frame",frame}});REQUIRE(elapsed()<30000);const auto begin=Clock::now();const auto status=work();const double ms=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();write({{"event","end"},{"stage",name},{"frame",frame},{"ms",ms},{"ok",bool(status)},{"error",status?"":status.GetError().DebugMessage()}});REQUIRE(status);REQUIRE(elapsed()<30000);return ms;};
	utsname machine{};REQUIRE(uname(&machine)==0);Json host{{"os",machine.sysname},{"os_release",machine.release},{"machine",machine.machine},{"hardware_threads",std::thread::hardware_concurrency()}};
#if defined(__APPLE__)
	char model[128]{},processor[128]{};size_t model_size=sizeof(model),processor_size=sizeof(processor);uint64_t memory=0;size_t memory_size=sizeof(memory);
	if(sysctlbyname("hw.model",model,&model_size,nullptr,0)==0)host["model"]=model;
	if(sysctlbyname("machdep.cpu.brand_string",processor,&processor_size,nullptr,0)==0)host["processor"]=processor;
	if(sysctlbyname("hw.memsize",&memory,&memory_size,nullptr,0)==0)host["physical_memory_bytes"]=memory;
#endif
	write({{"event","environment"},{"host",host},{"map_log2",bits},{"package_executable",executable},{"motion",motion},{"scope",motion?"CPU preparation and camera/pick subset; no GUI, GPU, present, expanded tree/device capture, placement, hover input or native edits":"CPU preparation subset; no GUI, GPU, present, expanded tree/device capture, placement, hover input or picking query"},{"fence","metadata-only session reports immediate completion"},{"budget_ms",4},{"deadline_ms",30000}});
	const auto config=scratch/"ready-timing-empty.cfg";REQUIRE_FALSE(fs::exists(config));
	AutoRestoreBackup config_restore(_config_file,config.string());AutoRestoreBackup save_config(_save_config,false);AutoRestoreBackup game(_settings_game),newgame(_settings_newgame);AutoRestoreBackup client(_settings_client);AutoRestoreBackup switch_mode(_switch_mode);AutoRestoreBackup random(_random),interactive(_interactive_random);
	InfoFixture fixture;REQUIRE(VideoDriver::GetInstance()->GetName()=="null");REQUIRE(Frontend::ProcessRenderGuard().EnableVoxelMode(true));Snapshot::StopTickSnapshotSource();
	struct NativeCleanup { ~NativeCleanup(){GeneratedWorldReadiness().Cancel(GeneratedWorldReadiness().PendingWorld(Snapshot::CurrentIndexedSourceStamp().world_epoch));SetModalProgress(false);AI::Uninitialize(false);Game::Uninitialize(false);} } native_cleanup;
	_settings_client.gui.world3d_geometry_detail=1;_settings_newgame.game_creation.world_presentation=WorldPresentation::Classic;_settings_newgame.game_creation.map_x=_settings_newgame.game_creation.map_y=bits;_settings_newgame.game_creation.generation_seed=1;_settings_newgame.game_creation.landscape=LandscapeType::Temperate;_game_mode=GameMode::Menu;_switch_mode=SwitchMode::None;MakeNewgameSettingsLive();
	const double generation_ms=stage("original_full_game",-1,[&]{SwitchToMode(SwitchMode::NewGame);return Status::Ok();});REQUIRE_FALSE(IsGeneratingWorldAborted());REQUIRE(_game_mode==GameMode::Normal);REQUIRE(Map::SizeX()==(1u<<bits));REQUIRE(Map::SizeY()==(1u<<bits));Snapshot::StopTickSnapshotSource();
	const auto map_before=ReadyMapHash();const std::array<uint32_t,2> random_before{_random.state[0],_random.state[1]},interactive_before{_interactive_random.state[0],_interactive_random.state[1]};
	std::shared_ptr<const Snapshot::WorldSnapshot> root;const double snapshot_ms=stage("publish_snapshot",-1,[&]{root=Snapshot::PublishAfterGameTick();return root?Status::Ok():Failure(ErrorCategory::InvalidData,"snapshot missing");});REQUIRE(root->presentation);REQUIRE(root->presentation->climate==0);REQUIRE(root->presentation->voxel_detail==1);const auto snapshot_before=Snapshot::HashContent(*root);
	const auto &creation=_settings_game.game_creation;const auto &difficulty=_settings_game.difficulty;write({{"event","settings"},{"width",root->width},{"height",root->height},{"seed",creation.generation_seed},{"climate",uint8_t(creation.landscape)},{"geometry_detail",root->presentation->voxel_detail},{"land_generator",creation.land_generator},{"terrain_type",uint8_t(difficulty.terrain_type)},{"towns",difficulty.number_towns},{"industry_density",uint8_t(difficulty.industry_density)},{"sea_lakes",difficulty.quantity_sea_lakes},{"tree_placer",uint8_t(creation.tree_placer)},{"rivers",creation.amount_of_rivers},{"snow_coverage",creation.snow_coverage},{"map_hash",map_before},{"snapshot_hash",snapshot_before},{"rng",random_before},{"interactive_rng",interactive_before}});
	PackageRootResolver package;std::string error;REQUIRE(PackageRootResolver::FromExecutable(executable,package,error));Json assets=Json::array();
	const auto read=[&](const char *name){fs::path path;REQUIRE(package.Resolve(std::string("Resources/World3D/")+name,path,error));const auto size=fs::file_size(path);REQUIRE(size>0);REQUIRE(size<=256*1024*1024);std::ifstream input(path,std::ios::binary);REQUIRE(input);std::string bytes(size,'\0');REQUIRE(bool(input.read(bytes.data(),bytes.size())));Snapshot::ContentHasher hash;for(unsigned char value:bytes)hash.Add(value);assets.push_back({{"name",name},{"path",path.string()},{"bytes",size},{"content_hash",hash.Value()}});return bytes;};
	const char *no_trees=std::getenv("WORLD3D_DIAGNOSTIC_NO_TREES");const bool render_trees=!(no_trees && std::string_view(no_trees)=="1");
	write({{"event","render_options"},{"trees",render_trees},{"height_scale",Coordinate::HEIGHT_SCALE}});
	std::optional<Frontend::TerrainAppearance> terrain;std::optional<Frontend::WaterAppearance> water;std::shared_ptr<const Frontend::VegetationAppearance> trees;std::optional<Frontend::RoadAppearance> road;std::optional<Frontend::RailAppearance> rail;std::optional<Frontend::BridgeAppearance> bridge;
	std::optional<Frontend::RailFacilityAppearance> rail_facilities;std::optional<Frontend::RoadFacilityAppearance> road_facilities;std::optional<Frontend::WaterAirFacilityAppearance> water_air;std::optional<Frontend::TownAppearance> towns;std::optional<Frontend::IndustryAppearance> industries;std::optional<Frontend::ObjectAppearance> objects;std::optional<Frontend::SceneryAppearance> scenery;
	stage("packaged_assets",-1,[&]{
		const auto t=Frontend::ReadTerrainAppearance(read("terrain.vox.json"));const auto w=Frontend::ReadWaterAppearance(read("water.vox.json"));REQUIRE(t);REQUIRE(w);terrain=t.Value();water=w.Value();
		if(render_trees){const std::array packs{read("trees-lod0.pack.json"),read("trees-lod1.pack.json"),read("trees-lod2.pack.json")};const auto v=Frontend::ReadVegetationAppearance(read("trees.mapping.json"),{packs[0],packs[1],packs[2]});REQUIRE(v);trees=v.Value();}
		const auto r=Frontend::ReadRoadAppearance(read("road.vox.json"));const auto l=Frontend::ReadRailAppearance(read("rail.vox.json"));const auto b=Frontend::ReadBridgeAppearance(read("bridges.vox.json"));REQUIRE(r);REQUIRE(l);REQUIRE(b);road=r.Value();rail=l.Value();bridge=b.Value();
		const auto rf=Frontend::ReadRailFacilityAppearance(read("rail-facilities.vox.json"));const auto df=Frontend::ReadRoadFacilityAppearance(read("road-facilities.vox.json"));const auto wa=Frontend::ReadWaterAirFacilityAppearance(read("water-air-facilities.vox.json"));const auto ta=Frontend::ReadTownAppearance(read("towns.vox.json"));const auto ia=Frontend::ReadIndustryAppearance(read("industries.vox.json"));const auto oa=Frontend::ReadObjectAppearance(read("objects.vox.json"));const auto sa=Frontend::ReadSceneryAppearance(read("scenery.vox.json"));REQUIRE(rf);REQUIRE(df);REQUIRE(wa);REQUIRE(ta);REQUIRE(ia);REQUIRE(oa);REQUIRE(sa);rail_facilities=rf.Value();road_facilities=df.Value();water_air=wa.Value();towns=ta.Value();industries=ia.Value();objects=oa.Value();scenery=sa.Value();return Status::Ok();
	});write({{"event","assets"},{"files",assets}});
	const SurfaceExtent extent{1280,800,1280,800};const Backend::OverlayRect viewport{0,0,1280,800};
	const CameraDomain domain{{{0,0,0},{float(root->width),MAX_TILE_HEIGHT*Coordinate::HEIGHT_SCALE,float(root->height)}},float(viewport.width)/viewport.height};auto camera_state=InitialCameraState(domain);REQUIRE(camera_state);
	const auto sample_ground=[&](float x,float z)->std::optional<float>{const int px=int(std::clamp(x,0.f,float(root->width-1))*TILE_SIZE),py=int(std::clamp(z,0.f,float(root->height-1))*TILE_SIZE);return GetSlopePixelZ(px,py)*Coordinate::HEIGHT_SCALE/TILE_HEIGHT;};
	const auto initial_ground=sample_ground(camera_state->target.x,camera_state->target.z);REQUIRE(initial_ground);camera_state->target.y=*initial_ground;
	const auto limited=LimitStrategyCamera(*camera_state,domain,sample_ground);REQUIRE(limited);const auto camera=BuildCameraMatrices(*camera_state,*limited);REQUIRE(camera);Frontend::GeometryView geometry_view;geometry_view.camera=camera->position;geometry_view.object_view_projection=camera->view_projection;
	const auto visible=Landscape::SelectVisibleChunks(*camera,ClipDepth::ZeroToOne,root->width,root->height,0,World3D::Coordinate::MAX_WORLD_HEIGHT);REQUIRE(visible);geometry_view.scenery_chunks.emplace();for(const auto &chunk:*visible)geometry_view.scenery_chunks->emplace(chunk.key.x,chunk.key.y);
	write({{"event","camera"},{"target",{camera_state->target.x,camera_state->target.y,camera_state->target.z}},{"position",{camera->position.x,camera->position.y,camera->position.z}},{"yaw",camera_state->yaw},{"pitch",camera_state->pitch},{"distance",camera_state->distance},{"fov",camera_state->fov},{"extent",{extent.logical_width,extent.logical_height,extent.drawable_width,extent.drawable_height}},{"view_projection",camera->view_projection.values}});
	write({{"event","scenery_admission"},{"selected_chunks",geometry_view.scenery_chunks->size()},{"world_chunks",root->chunks->size()},{"policy","same current camera and halo as terrain; whole snapshot retained"}});
	Frontend::DevicePalette palette;
	for(unsigned i=0;i<palette.size();++i){const auto colour=_cur_palette.palette[GetColourGradient(static_cast<Colours>(i),Shade::Normal).p];palette[i]={colour.r/255.f,colour.g/255.f,colour.b/255.f,1};for(unsigned c=0;c<3;++c){auto &v=palette[i][c];v=v<=.04045f?v/12.92f:std::pow((v+.055f)/1.055f,2.4f);}}
	if(builders){
		const auto profile=[&](std::string_view family,auto &&build){
			write({{"event","builder_begin"},{"family",family}});REQUIRE(elapsed()<30000);const auto begin=Clock::now();const auto models=build();const double ms=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();REQUIRE(models);
			size_t vertices=0,indices=0;for(const auto &model:*models){vertices+=model.mesh.positions.size();indices+=model.mesh.indices.size();}
			write({{"event","builder_profile"},{"family",family},{"ms",ms},{"models",models->size()},{"vertices",vertices},{"indices",indices},{"budget_ms",4},{"rendered",false}});
			fmt::print("W44-010 builder={} elapsed_ms={:.6f} models={} vertices={} indices={} budget_ms=4\n",family,ms,models->size(),vertices,indices);std::fflush(stdout);CHECK(ms<=4);REQUIRE(elapsed()<30000);
		};
		profile("town",[&]{return Frontend::BuildVoxelTowns(*root,*towns,geometry_view);});
		profile("industry",[&]{return Frontend::BuildVoxelIndustries(*root,*industries,geometry_view);});
		profile("object",[&]{return Frontend::BuildVoxelObjects(*root,*objects,palette,geometry_view);});
		CHECK(ReadyMapHash()==map_before);CHECK(Snapshot::HashContent(*root)==snapshot_before);CHECK((std::array<uint32_t,2>{_random.state[0],_random.state[1]}==random_before));CHECK((std::array<uint32_t,2>{_interactive_random.state[0],_interactive_random.state[1]}==interactive_before));
		write({{"event","builders_complete"},{"pipeline_started",false},{"rendered",false}});return;
	}
	auto session=std::make_unique<ReadyTimingSession>();ledger=session.get();OgreRenderBackend backend(std::move(session),{});REQUIRE(backend.Initialize(extent));
	std::unique_ptr<Landscape::LandscapeScene> owned_landscape;
	std::shared_ptr<Frontend::CatalogArt> catalog;
	if(const char *option=std::getenv("WORLD3D_READY_CATALOG");option && std::string_view(option)=="1") {
		const auto pack=Content::ReadCatalogPack(read("catalog.pack"));REQUIRE(pack);catalog=std::make_shared<Frontend::CatalogArt>();catalog->pack=pack.Value();
		// Textures stay out: this test has no GPU, only the number of distinct materials matters.
		for(size_t i=0;i<catalog->materials.size();++i){auto &material=catalog->materials[i];material.mode=Scene::MaterialMode::Emissive;material.base_colour={float(i)/32,1,1,1};}
		// Every structure of the world in view at once, first built and then kept.
		Frontend::CatalogStructures structures;size_t count=0;const auto prepare=[&]{const auto begin=Clock::now();const auto models=structures.Prepare(*root,*catalog->pack,[](const auto &){return true;});const double ms=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();REQUIRE(models);count=models->size();return ms;};
		const double first_ms=prepare(),kept_ms=prepare();write({{"event","catalog"},{"structures",count},{"all_first_ms",first_ms},{"all_kept_ms",kept_ms}});
	}
	Landscape::TerrainPainter paint=[art=*terrain,catalog=bool(catalog)](const auto &input,const auto &raw,uint8_t climate){const auto styled=Frontend::PaintVoxelTerrain(input,raw,climate,art);const auto wet=styled?Frontend::MaskWetTerrain(input,*styled):styled;return !wet?wet:catalog?Frontend::MaskCatalogTunnelPortals(input,*wet):Frontend::MaskVoxelTunnelPortals(input,*wet);};
	Landscape::WaterPainter wet{[art=*water](const auto &input){return Frontend::BuildVoxelWater(input,art);},Frontend::VoxelWaterMaterial()};Scene::MaterialDescriptor material;material.roughness=1;std::optional<Landscape::VegetationPainter> forest;if(catalog){material=catalog->materials[0];if(trees)trees=Frontend::CatalogVegetation(*trees,*catalog->pack);}if(trees)forest=Landscape::VegetationPainter{[art=trees](const auto &input,uint8_t climate){return Frontend::BuildVoxelVegetation(input,climate,*art);},trees->models,material};
	Landscape::RoadPainter pavement{[r=*road,l=*rail,b=*bridge](const auto &input)->std::optional<Landscape::RoadProxy>{auto out=Frontend::BuildVoxelInfrastructure(input,r,l);const auto structures=Frontend::BuildVoxelStructures(input,b,r,l);if(!out || !structures)return {};const auto offset=uint32_t(out->mesh.vertices.size());out->mesh.vertices.insert(out->mesh.vertices.end(),structures->vertices.begin(),structures->vertices.end());for(auto index:structures->indices)out->mesh.indices.push_back(offset+index);out->mesh.faces.insert(out->mesh.faces.end(),structures->faces.begin(),structures->faces.end());return out;},Landscape::RoadProxyMaterial()};
	if(catalog)pavement=Landscape::RoadPainter{[pack=catalog->pack](const auto &input){return Frontend::BuildCatalogInfrastructure(input,*pack);},material};
	stage("landscape_constructor",-1,[&]{owned_landscape=std::make_unique<Landscape::LandscapeScene>(backend,root,256,std::move(paint),std::move(wet),std::move(forest),std::move(pavement),std::optional<Landscape::GrassTerrainPainter>{},render_trees);landscape=owned_landscape.get();return Status::Ok();});
	Picking::InspectionProxyScene inspection(backend,true,*rail_facilities,*road_facilities,*water_air,*towns,*industries,*objects,*scenery,{},catalog);Frontend::SignalPresenter signals(backend,catalog);Picking::TerrainInspection picker;
	unsigned frame=0;
	struct StopTiming {std::vector<double> quiet,picks;double ready_ms=0;};
	const auto run_stop=[&](const CameraMatrices &view_camera,const Frontend::GeometryView &view,std::string_view stop){
		StopTiming result;bool ready=false;Json quiet_resources,quiet_stats;std::shared_ptr<const Picking::InspectionProxyCapture> quiet_capture;
		const auto stop_start=elapsed();
		while(result.quiet.size()<30){
			double prepared_ms=0;prepared_ms+=stage("set_hover",frame,[&]{return landscape->SetHover({});});prepared_ms+=stage("landscape_update_edits",frame,[&]{return landscape->UpdateEdits(root,view_camera);});
			prepared_ms+=stage("signals_update",frame,[&]{const auto milliseconds=motion?uint64_t{0}:uint64_t(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count());return signals.Update(*root,palette,milliseconds);});prepared_ms+=stage("inspection_update",frame,[&]{return inspection.Update(root,false,{},&palette,view);});prepared_ms+=stage("landscape_commit",frame,[&]{return landscape->Commit();});
			Picking::TerrainInspectionFrame captured{root,{},view_camera,extent,viewport,1};captured.exact_objects=true;std::shared_ptr<const Picking::InspectionProxyCapture> current_capture;
			prepared_ms+=stage("capture_inspection_facets",frame,[&]{std::map<uint64_t,std::shared_ptr<const Scene::IndexedCoverage>> receipts;static const auto receipt=std::make_shared<const Scene::IndexedCoverage>();for(const auto &m:inspection.IndexedMaterials())receipts.emplace(m.first.Value(),receipt);for(const auto &m:inspection.PaletteMaterials())receipts.emplace(m.material.Value(),receipt);
				const auto captured_scene=inspection.Capture(receipts);if(!captured_scene)return Status(captured_scene.GetError());current_capture=captured_scene.Value();captured.shared_object_facets=std::shared_ptr<const std::vector<Picking::InspectionFacet>>(current_capture,&current_capture->facets);for(const auto &chunk:landscape->View())if(chunk.ready)for(size_t part=0;part<3;++part)if(chunk.gpu[part] && chunk.geometry[part])captured.meshes.push_back(chunk.geometry[part]);return Status::Ok();});
			const auto facet_count=captured.ObjectFacets().size(),mesh_count=captured.meshes.size();prepared_ms+=stage("terrain_inspection_present",frame,[&]{picker.Present(std::move(captured));return Status::Ok();});
			const auto stats=landscape->Statistics();const bool current=stats.render_batches && stats.ready_batches==stats.render_batches && !stats.pending_jobs && !stats.proxy_batches && stats.source_revision==root->revision;
			if(ready){
				CHECK(current);CHECK(ledger->State()==quiet_resources);CHECK(ReadyStats(stats)==quiet_stats);result.quiet.push_back(prepared_ms);
				if(motion){
					CHECK(current_capture==quiet_capture);std::vector<Picking::PickBound> bounds;bounds.reserve(current_capture->views.size());for(const auto &actor:current_capture->views)if(Picking::AdmitVisiblePick(actor.actor.pick,actor.actor.transparency,*root->presentation,false))bounds.push_back(actor.actor.pick);
					const Backend::DrawablePoint centre{int32_t(extent.drawable_width/2),int32_t(extent.drawable_height/2)};const auto begin=Clock::now();
					const auto hit=picker.Pick(centre,extent,extent.logical_width,extent.logical_height,1,root,{PointerConsumer::World},false,bounds);
					const double pick_ms=std::chrono::duration<double,std::milli>(Clock::now()-begin).count();result.picks.push_back(pick_ms);
					REQUIRE(hit);CHECK(Picking::ValidPick(*hit));CHECK(hit->tile.x<root->width);CHECK(hit->tile.y<root->height);CHECK(view.scenery_chunks->contains({hit->tile.x/16,hit->tile.y/16}));
					CHECK_FALSE(picker.Pick(centre,extent,extent.logical_width,extent.logical_height,2,root,{PointerConsumer::World},false,bounds));
					write({{"event","pick"},{"stop",stop},{"frame",frame},{"ms",pick_ms},{"key",hit->key.authoritative_id},{"budget_ms",4}});
				}
			}else if(current){ready=true;result.ready_ms=elapsed();quiet_resources=ledger->State();quiet_stats=ReadyStats(stats);quiet_capture=current_capture;write({{"event","cpu_ready"},{"stop",stop},{"frame",frame},{"ready_ms",result.ready_ms},{"stop_settle_ms",result.ready_ms-stop_start}});}
			write({{"event","prepared_frame"},{"stop",stop},{"frame",frame},{"ms",prepared_ms},{"cpu_ready",current},{"quiet_frames",result.quiet.size()},{"inspection_proxies",current_capture->views.size()},{"object_facets",facet_count},{"terrain_picker_meshes",mesh_count}});++frame;if(!ready)std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
		return result;
	};
	auto initial=run_stop(*camera,geometry_view,"A");auto &quiet=initial.quiet;const double first_ready_ms=initial.ready_ms;
	if(motion){
		const auto check_stop=[&](StopTiming timing,std::string_view stop){std::sort(timing.quiet.begin(),timing.quiet.end());std::sort(timing.picks.begin(),timing.picks.end());const auto index=size_t(std::ceil(.95*timing.quiet.size()))-1;const double prepared_p95=timing.quiet[index],pick_p95=timing.picks[index];write({{"event","motion_stop"},{"stop",stop},{"quiet_p95_ms",prepared_p95},{"pick_p95_ms",pick_p95},{"budget_ms",4},{"rendered",false},{"expanded_tree_device_capture",false}});CHECK(prepared_p95<=4);CHECK(pick_p95<=4);};
		check_stop(initial,"A");const auto initial_state=*camera_state;const auto signal_builds=signals.BuildCount();
		if(const char *profile=std::getenv("WORLD3D_READY_PROFILE");profile && std::string_view(profile)=="1"){
			// The step is the camera motion under test; the margin is the band the built set is admitted against.
			const char *step_option=std::getenv("WORLD3D_READY_PROFILE_STEP");const float step=step_option?std::stof(step_option):32.f;
			const char *margin_option=std::getenv("WORLD3D_READY_PROFILE_MARGIN");const double margin=margin_option?std::stod(margin_option):0.;
			REQUIRE(std::isfinite(step));REQUIRE(margin>=0);
			write({{"event","inspection_profile_begin"},{"iterations",100},{"step_tiles",step},{"admission_margin",margin}});
			Landscape::ChunkSelectionBand selection;
			for(unsigned iteration=0;iteration<100;++iteration){
				auto state=initial_state;if(iteration%2==0)state.target.x+=step;
				const auto limited=LimitStrategyCamera(state,domain,sample_ground);REQUIRE(limited);const auto camera=BuildCameraMatrices(state,*limited);REQUIRE(camera);
				const auto *selected=selection.Select(*camera,ClipDepth::ZeroToOne,root->width,root->height,0,World3D::Coordinate::MAX_WORLD_HEIGHT,margin);REQUIRE(selected);
				Frontend::GeometryView view;view.camera=camera->position;view.object_view_projection=camera->view_projection;view.admission_margin=margin;view.scenery_chunks.emplace();for(const auto &chunk:*selected)view.scenery_chunks->emplace(chunk.key.x,chunk.key.y);
				// Record the gate inputs so a profile that never reuses the built set names the component that changed.
				Snapshot::ContentHasher chunk_hash,lod_hash;for(const auto &[x,y]:*view.scenery_chunks){chunk_hash.Add(x);chunk_hash.Add(y);}
				for(const auto &[address,chunk]:*root->chunks)lod_hash.Add(view.Lod(address.x*16,address.y*16));
				const auto covered=ObjectFrustum::Corners(*view.object_view_projection);
				write({{"event","profile_gate"},{"iteration",iteration},{"chunks",view.scenery_chunks->size()},{"chunk_hash",chunk_hash.Value()},{"lod_hash",lod_hash.Value()},{"corners",bool(covered)}});
				stage("inspection_profile_update",iteration,[&]{return inspection.Update(root,false,{},&palette,view);});
			}
			write({{"event","inspection_profile_end"}});
		}
		for(const bool away:{true,false}){
			auto state=initial_state;if(away)state.target.x+=32;
			const auto moving_domain=LimitStrategyCamera(state,domain,sample_ground);REQUIRE(moving_domain);const auto moving_camera=BuildCameraMatrices(state,*moving_domain);REQUIRE(moving_camera);
			CHECK(state.target.x==initial_state.target.x+(away?32:0));CHECK((moving_camera->view_projection.values==camera->view_projection.values)==!away);
			const auto selected=Landscape::SelectVisibleChunks(*moving_camera,ClipDepth::ZeroToOne,root->width,root->height,0,World3D::Coordinate::MAX_WORLD_HEIGHT);REQUIRE(selected);Frontend::GeometryView moving_view;moving_view.camera=moving_camera->position;moving_view.object_view_projection=moving_camera->view_projection;moving_view.scenery_chunks.emplace();for(const auto &chunk:*selected)moving_view.scenery_chunks->emplace(chunk.key.x,chunk.key.y);
			const std::string_view stop=away?"B":"A-return";write({{"event","camera_motion"},{"stop",stop},{"target",{state.target.x,state.target.y,state.target.z}},{"view_projection",moving_camera->view_projection.values},{"selected_chunks",selected->size()},{"world_chunks",root->chunks->size()}});
			check_stop(run_stop(*moving_camera,moving_view,stop),stop);CHECK(signals.BuildCount()==signal_builds);
		}
	}
	std::sort(quiet.begin(),quiet.end());const double p95=quiet[size_t(std::ceil(.95*quiet.size()))-1],maximum=quiet.back();const auto map_after=ReadyMapHash(),snapshot_after=Snapshot::HashContent(*root);const std::array<uint32_t,2> random_after{_random.state[0],_random.state[1]},interactive_after{_interactive_random.state[0],_interactive_random.state[1]};
	write({{"event","summary"},{"original_ms",generation_ms},{"snapshot_ms",snapshot_ms},{"cpu_ready_ms",first_ready_ms},{"frames",frame},{"quiet_frames",quiet.size()},{"quiet_p95_ms",p95},{"quiet_max_ms",maximum},{"prepared_subset_within_4ms",p95<=4},{"map_unchanged",map_before==map_after},{"snapshot_unchanged",snapshot_before==snapshot_after},{"rng_unchanged",random_before==random_after && interactive_before==interactive_after},{"rendered",false},{"full_cocoa_budget_accepted",false}});
	CHECK(map_before==map_after);CHECK(snapshot_before==snapshot_after);CHECK(random_before==random_after);CHECK(interactive_before==interactive_after);CHECK(p95<=4);
	REQUIRE(signals.Clear());REQUIRE(inspection.Clear());REQUIRE(landscape->Clear());owned_landscape.reset();landscape=nullptr;picker.Present({});write({{"event","cleared"}});CHECK(ledger->LiveObjectCount()==0);CHECK(ledger->creates==ledger->destroys);REQUIRE(backend.Shutdown());ledger=nullptr;
}
