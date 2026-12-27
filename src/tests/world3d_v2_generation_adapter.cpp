/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../world3d/coordinate.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/native_simulation.h"
#include "../world3d/frontend/session.h"
#include "../map_func.h"
#include <atomic>
#include <thread>
using namespace World3D;
using namespace World3D::Frontend;
namespace { const GenerationRequest EXACT{SeedMode::Exact, 202512, 6, 6, 0, false}; }

TEST_CASE("W37-001 native mailbox queues copied requests without mutating or generating a map")
{
	NativeSimulationPort port; const auto size = Map::Size(); auto request = EXACT;
	REQUIRE(port.RequestLandscape(7, request)); request.seed = 1; request.landscape = 3;
	const auto initial = port.ReadProgress(); CHECK(initial.ticket == 7); CHECK(initial.stage == 0); CHECK(initial.percent == 0);
	CHECK(initial.completed == 0); CHECK(initial.total == 0); CHECK_FALSE(initial.finished); CHECK_FALSE(initial.aborted); CHECK_FALSE(initial.error);
	port.ObserveProgress(12, 99, 1, 1); port.ObserveAborted();
	CHECK(port.ReadProgress().stage == 0); CHECK_FALSE(port.ReadProgress().aborted);
	CHECK_FALSE(port.RequestLandscape(8, request)); CHECK_FALSE(port.CancelGeneration(8));
	CHECK_FALSE(port.TakeCompletedWorld()); CHECK(Map::Size() == size);
	REQUIRE(port.CancelGeneration(7)); CHECK(port.ReadProgress().aborted); CHECK_FALSE(port.ReadProgress().finished);
	CHECK_FALSE(port.TakeCompletedWorld()); CHECK_FALSE(port.RequestLandscape(7, EXACT)); REQUIRE(port.RequestLandscape(8, EXACT));
	CHECK(port.ReadProgress().ticket == 8); CHECK_FALSE(port.ReadProgress().aborted); CHECK(Map::Size() == size);
}
TEST_CASE("W37-001 direct native mailbox rejects invalid IDs sizes climates seed kinds and reserved exact seed")
{
	NativeSimulationPort port; CHECK_FALSE(port.RequestLandscape(0, EXACT));
	for (int invalid = 0; invalid < 5; ++invalid) {
		auto request = EXACT;
		if (invalid == 0) request.map_log2_x = 5;
		if (invalid == 1) request.map_log2_y = 8;
		if (invalid == 2) request.landscape = 4;
		if (invalid == 3) request.seed_mode = static_cast<SeedMode>(99);
		if (invalid == 4) request.seed = UINT32_MAX;
		CHECK_FALSE(port.RequestLandscape(1, request)); CHECK(port.ReadProgress().ticket == 0); CHECK_FALSE(port.TakeCompletedWorld());
	}
	auto automatic = EXACT; automatic.seed_mode = SeedMode::Automatic; automatic.seed = UINT32_MAX;
	REQUIRE(port.RequestLandscape(1, automatic)); CHECK(port.ReadProgress().ticket == 1);
}
TEST_CASE("W37-001 borrowed native readiness starts the sole session without constructing another backend")
{
	NativeSimulationPort port; bool native_ready = false; FrontendSession session(port, [&] { return native_ready; });
	CHECK_FALSE(session.Start()); CHECK(session.CurrentPhase() == Phase::Boot);
	native_ready = true; REQUIRE(session.Start()); CHECK(session.CurrentPhase() == Phase::Menu); CHECK_FALSE(session.Start());
	REQUIRE(session.BeginLandscape(EXACT)); CHECK(session.CurrentPhase() == Phase::Generating); CHECK_FALSE(session.BeginLandscape(EXACT));
	REQUIRE(session.CancelGeneration()); CHECK(session.CurrentPhase() == Phase::Menu); CHECK_FALSE(session.World());
	session.Stop(); session.Stop(); CHECK(session.CurrentPhase() == Phase::Stopping); CHECK_FALSE(session.Start());
}
TEST_CASE("W37-001 worker requests only exchange owned values never access a native map")
{
	NativeSimulationPort port; const auto size = Map::Size(); std::atomic<bool> accepted{false};
	std::thread worker([&] { auto request = EXACT; accepted = bool(port.RequestLandscape(1, request)); request.seed = 99; }); worker.join();
	REQUIRE(accepted); CHECK(port.ReadProgress().ticket == 1); CHECK(Map::Size() == size); CHECK_FALSE(port.TakeCompletedWorld());
	std::thread foreign_pump([&] { accepted = !bool(port.PumpGameOwner()); }); foreign_pump.join(); REQUIRE(accepted); CHECK(Map::Size() == size);
	std::thread cancel([&] { accepted = bool(port.CancelGeneration(1)); }); cancel.join(); REQUIRE(accepted); CHECK(port.ReadProgress().aborted);
	CHECK(Map::Size() == size);
}

#if defined(WORLD3D_V2_GENERATION_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/cocoa_wnd.h"
#include "../video/cocoa/cocoa_keys.h"
#include "../video/cocoa/world3d_visual_capture.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/frontend/world_presenter.h"
#include "../world3d/frontend/terrain_presenter.h"
#include "../world3d/frontend/water_presenter.h"
#include "../world3d/frontend/vegetation_presenter.h"
#include "../world3d/ui/hover_presenter.h"
#include "../world3d/backend/ogre_backend.h"
#include <filesystem>
#include <fstream>
#include "../openttd.h"
#include "../town.h"
#include "../industry.h"
#include "../vehicle_base.h"
#include "../window_gui.h"
#include "../settings_type.h"
#include "../progress.h"
#include "../world3d/ui/landscape_toolbar.h"
#include "../command_func.h"
#include "../terraform_cmd.h"
#include "../landscape_cmd.h"
#include "../tree_cmd.h"
#include "../water_cmd.h"
#include "../water_map.h"
#include "../landscape.h"
#include "../core/random_func.hpp"
#include "world3d_v2_info_fixture.h"
namespace {
void GenerationNeed(bool ok, const std::string &message) { if (!ok) throw std::runtime_error(message); }
void GenerationPaint(World3DFrontend &front) { std::string error; GenerationNeed(front.Present(error), error); }
void GenerationFocus(VideoDriver_Cocoa &driver)
{
	if(NSApp.isHidden) [NSApp unhide:nil];
	[NSApp activateIgnoringOtherApps:YES]; [driver.window makeKeyAndOrderFront:nil];
	const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
	while((!driver.window.isKeyWindow || !NSApp.isActive) && std::chrono::steady_clock::now()<deadline) {
		NSEvent *event=[NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:.01] inMode:NSDefaultRunLoopMode dequeue:YES];
		if(event) [NSApp sendEvent:event];
	}
	GenerationNeed(driver.window.isKeyWindow && NSApp.isActive,"native key-window focus not established");
}
void GenerationClick(VideoDriver_Cocoa &driver, uint32_t id)
{
	const auto scene = driver.world3d_frontend->Menu()->Scene(); GenerationNeed(bool(scene), "no native generation menu");
	const auto item = std::find_if(scene->elements.begin(), scene->elements.end(), [=](const auto &e) { return e.id == id; });
	GenerationNeed(item != scene->elements.end(), "native generation control absent");
	const Vec3 p{(item->world_bounds.min.x + item->world_bounds.max.x) / 2, (item->world_bounds.min.y + item->world_bounds.max.y) / 2, item->world_bounds.max.z};
	const auto &m = scene->camera.matrices.view_projection.values;
	const double x = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12], y = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13], w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
	const auto location = [driver.cocoaview convertPoint:NSMakePoint((x / w + 1) * scene->camera.extent.logical_width / 2,
		driver.cocoaview.bounds.size.height - (1 - y / w) * scene->camera.extent.logical_height / 2) toView:nil];
	for (auto type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp}) {
		NSEvent *event = [NSEvent mouseEventWithType:type location:location modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
		if (type == NSEventTypeLeftMouseDown) [driver.cocoaview mouseDown:event]; else [driver.cocoaview mouseUp:event];
	}
	GenerationPaint(*driver.world3d_frontend);
}
void GenerationKey(VideoDriver_Cocoa &driver, unsigned short code, NSString *text)
{
	for (auto type : {NSEventTypeKeyDown, NSEventTypeKeyUp}) {
		NSEvent *event = [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber context:nil
			characters:text charactersIgnoringModifiers:text isARepeat:NO keyCode:code];
		if (type == NSEventTypeKeyDown) [driver.cocoaview keyDown:event]; else [driver.cocoaview keyUp:event];
	}
	GenerationPaint(*driver.world3d_frontend);
}
void GenerationCapture(World3DFrontend &front, const char *name = "native-progress.png")
{
	std::vector<uint8_t> pixels; World3DRuntimeExtent extent{}; std::string error;
	GenerationNeed(front.Resources().ReadbackRGBA8(pixels, extent, error), error);
	unsigned char *planes[5]{pixels.data(), nullptr, nullptr, nullptr, nullptr};
	NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:planes pixelsWide:extent.width pixelsHigh:extent.height bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES
		isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bitmapFormat:NSBitmapFormatAlphaNonpremultiplied bytesPerRow:extent.width * 4 bitsPerPixel:32];
	GenerationNeed(bitmap != nil, "progress readback bitmap missing"); NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
	const auto path = std::string(std::getenv("TMPDIR")) + "/../" + name;
	const bool saved = png && [png writeToFile:[NSString stringWithUTF8String:path.c_str()] atomically:YES]; [bitmap release]; GenerationNeed(saved, "progress readback not saved");
}
/** Resource attachment only: the real Cocoa owner keeps its one Root/window. */
class PublicationAttachment final : public Backend::IEngineSession {
	World3DRuntimeOwner &owner;
	uint32_t stages = 0;
public:
	explicit PublicationAttachment(World3DRuntimeOwner &owner) : owner(owner) {}
	Backend::Status Create(Backend::EngineStage, const Backend::RendererConfig &, const Backend::SurfaceExtent &) override
	{
		World3DRuntimeCounts counts{}; std::string error;
		if (!this->owner.GetCounts(counts, error) || counts.engine != 1 || counts.native_windows != 1)
			return Backend::Failure(Backend::ErrorCategory::Internal, "missing existing Cocoa compositor");
		++this->stages; return Backend::Status::Ok();
	}
	void Destroy(Backend::EngineStage) noexcept override { if (this->stages) --this->stages; }
	Backend::Status Resize(const Backend::SurfaceExtent &) override { return Backend::Failure(Backend::ErrorCategory::Unsupported, "Cocoa owns resize"); }
	Backend::Status RenderFrame() override { return Backend::Failure(Backend::ErrorCategory::Unsupported, "Cocoa owns present"); }
	Backend::Status SetPresenting(bool) override { return Backend::Failure(Backend::ErrorCategory::Unsupported, "Cocoa owns activation"); }
	uint32_t LiveObjectCount() const override { return this->stages; }
	Backend::IMeshStorage *MeshStorage() override { return &this->owner; }
	Backend::IMaterialStorage *MaterialStorage() override { return &this->owner; }
	Backend::IInstanceStorage *InstanceStorage() override { return &this->owner; }
	Backend::IObjectStorage *ObjectStorage() override { return &this->owner; }
	Backend::IFrameFence *Fence() override { return &this->owner; }
};
void GenerationWorld(World3DFrontend &front, bool authored_terrain, bool authored_water, bool authored_vegetation, bool shore = false)
{
	std::string error; const auto world = front.Menu()->AcceptedWorld();
	GenerationNeed(world && world->ticket == 1 && world->snapshot && world->snapshot->world_epoch != 0 && !HasModalProgress(), "no matching completed native root");
	const auto extent = front.Lifecycle().Extent(); const auto stamp = front.Lifecycle().Stamp();
	GenerationNeed(front.SetMenuVisible(false, error), error);
	World3DRuntimeFrameWitness before{}; GenerationNeed(front.Resources().GetLastPresentWitness(before, error), error);
	Backend::OgreRenderBackend backend(std::make_unique<PublicationAttachment>(front.Resources()), {});
	GenerationNeed(bool(backend.Initialize(extent)), "native resource attachment failed");
	Landscape::TerrainPainter paint;
	if (authored_terrain) {
		const auto path = std::filesystem::path([NSBundle.mainBundle.resourcePath fileSystemRepresentation]) / "World3D/terrain.vox.json";
		std::ifstream file(path); GenerationNeed(file.good(), "installed terrain recipe absent");
		const std::string bytes{std::istreambuf_iterator<char>(file), {}}; const auto art = ReadTerrainAppearance(bytes);
		GenerationNeed(bool(art), "installed terrain recipe rejected");
		paint = [appearance = art.Value(), authored_water](const auto &input, const auto &raw, uint8_t climate) {
			const auto styled = PaintVoxelTerrain(input, raw, climate, appearance); return authored_water && styled ? MaskWetTerrain(input, *styled) : styled;
		};
	}
	std::atomic<size_t> shore_surfaces{0}, shore_banks{0}, water_surfaces{0};
	WaterAppearance water_art;
	std::optional<Landscape::WaterPainter> wet;
	if (authored_water) {
		const auto path = std::filesystem::path([NSBundle.mainBundle.resourcePath fileSystemRepresentation]) / "World3D/water.vox.json";
		std::ifstream file(path); GenerationNeed(file.good(), "installed water recipe absent");
		const std::string bytes{std::istreambuf_iterator<char>(file), {}}; const auto art = ReadWaterAppearance(bytes); GenerationNeed(bool(art), "installed water recipe rejected");
		water_art = art.Value();
		wet = Landscape::WaterPainter{[appearance = art.Value(),shore,&shore_surfaces,&shore_banks,&water_surfaces](const auto &input) {
			auto mesh = BuildVoxelWater(input,appearance);
			if (shore && mesh) {
				water_surfaces += std::count_if(mesh->faces.begin(),mesh->faces.end(),[](const auto &f) { return !f.wall; });
				for (const auto &t : input.Terrain()) if (t.x/16 == input.Key().x && t.y/16 == input.Key().y && t.tile_class == Snapshot::TileClass::Trees && t.tree_ground == Snapshot::TreeGroundClass::Shore) {
					++shore_banks;
					shore_surfaces += std::count_if(mesh->faces.begin(),mesh->faces.end(),[&](const auto &f) { return !f.wall && f.owner == t.key; });
				}
			}
			return mesh;
		}, VoxelWaterMaterial()};
	}
	std::optional<Landscape::VegetationPainter> forest;
	if (authored_vegetation) {
		const auto read = [&](const char *name) {
			std::ifstream file(std::filesystem::path([NSBundle.mainBundle.resourcePath fileSystemRepresentation]) / "World3D" / name); GenerationNeed(file.good(), "installed vegetation data absent"); return std::string{std::istreambuf_iterator<char>(file),{}};
		};
		const auto mapping=read("trees.mapping.json"); const std::array<std::string,3> packs{read("trees-lod0.pack.json"),read("trees-lod1.pack.json"),read("trees-lod2.pack.json")};
		const auto art=ReadVegetationAppearance(mapping,{packs[0],packs[1],packs[2]});GenerationNeed(bool(art),"installed vegetation rejected");Scene::MaterialDescriptor material;material.roughness=1;
		forest=Landscape::VegetationPainter{[appearance=art.Value()](const auto &input,uint8_t climate){return BuildVoxelVegetation(input,climate,*appearance);},art.Value()->models,material};
	}
	WorldPresenter presenter(backend, std::move(paint), std::move(wet), std::move(forest));
	const CameraDomain domain{{{0, 0, 0}, {64, 16, 64}}, float(extent.logical_width) / extent.logical_height};
	auto state = InitialCameraState(domain); GenerationNeed(bool(state), "native publication camera invalid"); state->distance = 100;
	if (authored_terrain) {
		const auto &tiles = *world->snapshot->chunks->at({2, 2}).terrain;
		const auto center = std::find_if(tiles.begin(), tiles.end(), [](const auto &t) { return t.x == 32 && t.y == 32; });
		GenerationNeed(center != tiles.end(), "native center terrain missing"); state->target.y = center->base_height*World3D::Coordinate::HEIGHT_SCALE; state->distance = 120;
	}
	if (shore) {
		bool selected = false;
		for (const auto &[key,domains] : *world->snapshot->chunks) {
			const auto input = Landscape::AssembleLandscapeChunk(world->snapshot,key); GenerationNeed(bool(input),"shore target chunk rejected");
			const auto mesh = BuildVoxelWater(*input,water_art); GenerationNeed(bool(mesh),"shore target water rejected");
			for (const auto &tile : *domains.terrain) {
				if (tile.x/16 != key.x || tile.y/16 != key.y || tile.tile_class != Snapshot::TileClass::Trees || tile.tree_ground != Snapshot::TreeGroundClass::Shore) continue;
				const auto neighbor = std::find_if(domains.terrain->begin(),domains.terrain->end(),[&](const auto &n) {
					return std::abs(int64_t(n.x)-tile.x)+std::abs(int64_t(n.y)-tile.y) == 1 && n.tile_class == Snapshot::TileClass::Water &&
						std::any_of(mesh->faces.begin(),mesh->faces.end(),[&](const auto &f) { return f.owner == n.key && !f.wall; });
				});
				if (neighbor == domains.terrain->end()) continue;
				state->target = {(tile.x+neighbor->x)*.5f+.5f,tile.base_height*World3D::Coordinate::HEIGHT_SCALE+.25f,(tile.y+neighbor->y)*.5f+.5f}; state->distance = 8;
				std::printf("W37-010 native bank GPU target=%u x=%u y=%u slope=%u height=%u adjacent_water=%u\n",tile.key.authoritative_id,tile.x,tile.y,tile.slope,tile.base_height,neighbor->key.authoritative_id);
				selected = true; break;
			}
			if (selected) break;
		}
		GenerationNeed(selected,"native dry shore-tree bank with adjacent water absent");
	}
	GenerationNeed(ValidateCameraState(*state, domain), "native publication camera state rejected");
	const auto matrices = BuildCameraMatrices(*state, domain); GenerationNeed(bool(matrices), "native publication matrices rejected");
	CameraFrame camera{*matrices, extent, stamp.surface_generation};
	World3DRuntimeCamera native_camera{stamp.surface_generation, {matrices->position.x, matrices->position.y, matrices->position.z},
		{state->target.x, state->target.y, state->target.z}, state->fov, state->near_plane, state->far_plane,
		{0, 0, extent.logical_width, extent.logical_height}, {0, 0, extent.drawable_width, extent.drawable_height}};
	GenerationNeed(front.Resources().SetLandscape(true, error), error);
	GenerationNeed(front.SetCamera(native_camera, error), error);
	GenerationNeed(front.PublishScene(stamp.scene_revision + 1, world->snapshot->world_epoch, error), error);
	GenerationNeed(front.Present(error), error);
	std::vector<uint8_t> empty_pixels; World3DRuntimeExtent pixels_extent{};
	GenerationNeed(front.Resources().ReadbackRGBA8(empty_pixels, pixels_extent, error), error);
	const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(30);
	for (;;) {
		const auto status = presenter.Present(*world, camera); GenerationNeed(bool(status), status ? "" : status.GetError().Message());
		GenerationNeed(front.Present(error), error); const auto stats = presenter.Statistics();
		if (stats.render_batches && stats.ready_batches == stats.render_batches && !stats.pending_jobs) break;
		GenerationNeed(std::chrono::steady_clock::now() < until, "actual publication resources timed out");
		std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	GenerationNeed(presenter.Ticket() == world->ticket && presenter.Epoch() == world->snapshot->world_epoch && backend.Objects()->LiveCount() > 0, "native world identity/resources missing");
	if(authored_vegetation) GenerationNeed(presenter.Statistics().tree_instances>0 && backend.Meshes()->LiveCount()>=30,"authored forest assets/instances missing");
	if(shore) GenerationNeed(shore_banks.load()>0 && water_surfaces.load()>0 && shore_surfaces.load()==0,"actual GPU bank domain missing or invented bank water");
	std::vector<uint8_t> world_pixels; GenerationNeed(front.Resources().ReadbackRGBA8(world_pixels, pixels_extent, error), error);
	GenerationNeed(world_pixels.size() == empty_pixels.size() && world_pixels != empty_pixels, "world geometry did not change real GPU readback");
	GenerationCapture(front, "native-world.png");
	if (authored_terrain) for (int yaw : {0, 90, 180, 270}) {
		state->yaw = float(yaw); const auto turned = BuildCameraMatrices(*state, domain); GenerationNeed(bool(turned), "terrain yaw invalid"); camera.matrices = *turned;
		for (size_t c = 0; c < 3; ++c) native_camera.position[c] = c == 0 ? turned->position.x : c == 1 ? turned->position.y : turned->position.z;
		GenerationNeed(front.SetCamera(native_camera, error), error);
		GenerationNeed(front.PublishScene(front.Lifecycle().Stamp().scene_revision + 1, world->snapshot->world_epoch, error), error);
		for (;;) {
			GenerationNeed(bool(presenter.Present(*world, camera)), "authored terrain yaw publication failed"); GenerationNeed(front.Present(error), error);
			const auto stats = presenter.Statistics(); if (stats.ready_batches == stats.render_batches && !stats.pending_jobs) break;
			GenerationNeed(std::chrono::steady_clock::now() < until, "terrain yaw resources timed out");
		}
		const auto name = std::string(shore ? "native-shore-tree-yaw-" : authored_vegetation ? "native-vegetation-yaw-" : authored_water ? "native-water-yaw-" : "native-terrain-yaw-") + std::to_string(yaw) + ".png"; GenerationCapture(front, name.c_str());
	}
	if(authored_vegetation && !shore) {
		bool selected=false;
		for(const auto &[key,domains]:*world->snapshot->chunks) {
			(void)key;const auto at=std::find_if(domains.vegetation->begin(),domains.vegetation->end(),[](const auto &v){return v.growth==3 && v.tree_count>=2;});if(at==domains.vegetation->end())continue;
			const auto tile=std::find_if(domains.terrain->begin(),domains.terrain->end(),[&](const auto &t){return t.key==at->key;});GenerationNeed(tile!=domains.terrain->end(),"forest terrain owner missing");
			state->target={at->x+.5f,tile->base_height*World3D::Coordinate::HEIGHT_SCALE+.5f,at->y+.5f};selected=true;break;
		}
		GenerationNeed(selected,"literal native forest close-up target absent");state->distance=24;state->yaw=45;GenerationNeed(ValidateCameraState(*state,domain),"forest close-up camera rejected");const auto close=BuildCameraMatrices(*state,domain);GenerationNeed(bool(close),"forest close-up matrices rejected");camera.matrices=*close;
		for(size_t c=0;c<3;++c){native_camera.position[c]=c==0?close->position.x:c==1?close->position.y:close->position.z;native_camera.target[c]=c==0?state->target.x:c==1?state->target.y:state->target.z;}native_camera.far_plane=state->far_plane;
		GenerationNeed(front.SetCamera(native_camera,error),error);GenerationNeed(front.PublishScene(front.Lifecycle().Stamp().scene_revision+1,world->snapshot->world_epoch,error),error);
		for(;;){GenerationNeed(bool(presenter.Present(*world,camera)),"forest close-up publication failed");GenerationNeed(front.Present(error),error);const auto stats=presenter.Statistics();if(stats.ready_batches==stats.render_batches && !stats.pending_jobs)break;GenerationNeed(std::chrono::steady_clock::now()<until,"forest close-up timed out");}
		GenerationCapture(front,"native-vegetation-close.png");
	}
	const auto ready = presenter.Statistics();
	for (int i = 0; i < 4; ++i) { GenerationNeed(bool(presenter.Present(*world, camera)), "repeat rejected"); GenerationNeed(front.Present(error), error); }
	GenerationNeed(presenter.Statistics().uploads == ready.uploads, "repeat native publication uploaded again");
	GenerationNeed(bool(presenter.Clear()), "native world clear failed");
	GenerationNeed(backend.Meshes()->LiveCount() == 0 && backend.Materials()->LiveCount() == 0 && backend.Objects()->LiveCount() == 0 && backend.Instances()->LiveCount() == 0, "native resources leaked after retirement");
	GenerationNeed(!presenter.Present(*world, camera), "retired native world resurrected");
	GenerationNeed(bool(backend.Shutdown()), "attachment teardown failed"); GenerationNeed(front.Resources().SetLandscape(false, error), error);
	GenerationNeed(front.Present(error), error);
	World3DRuntimeFrameWitness after{}; GenerationNeed(front.Resources().GetLastPresentWitness(after, error), error);
	GenerationNeed(before.root_identity == after.root_identity && before.native_window_identity == after.native_window_identity && World3DValidateVoxelResources(after, stamp.surface_generation, true), "attachment replaced native Root/window");
	GenerationNeed(front.SetMenuVisible(true, error), error); GenerationPaint(front);
	std::printf("W37-004 ticket=%llu epoch=%llu batches=%zu uploads=%llu resources_after_clear=0 same_root=1 same_window=1\n",
		static_cast<unsigned long long>(world->ticket), static_cast<unsigned long long>(world->snapshot->world_epoch), ready.render_batches, static_cast<unsigned long long>(ready.uploads));
}
void NavigationWorld(World3DFrontend &front,bool roads=false)
{
	auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()); std::string error;
	const auto accepted=front.Menu()->AcceptedWorld(); GenerationNeed(bool(accepted),"shipping world entry lacks accepted root");
	const auto settle=[&] {
		const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(30);
		for(;;) {
			GenerationPaint(front); const auto stats=front.Menu()->WorldStatistics();
			if(stats.render_batches && stats.ready_batches==stats.render_batches && !stats.pending_jobs) break;
			GenerationNeed(std::chrono::steady_clock::now()<until,"shipping world failed to settle"); std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	};
	settle(); const auto scene=front.Menu()->Scene();
	GenerationNeed(scene && scene->stamp.world_epoch==accepted->snapshot->world_epoch && scene->world_hud,"shipping world lacks its voxel HUD");
	GenerationNeed(front.Menu()->WorldStatistics().tree_instances>0,"shipping world lacks authored forest");
	if(roads) GenerationNeed(accepted->road_example_cost && front.Menu()->WorldStatistics().road_faces>0,"shipping optional road commands or authored geometry missing");
	World3DRuntimeFrameWitness before{}; GenerationNeed(front.Resources().GetLastPresentWitness(before,error),error);
	NSWindow *native_window=driver.window; NSView *native_view=driver.cocoaview;
	GenerationCapture(front,"native-navigation-world.png");
	const auto mouse=[&](NSEventType type,double x,double y,bool present=true) {
		const auto p=[driver.cocoaview convertPoint:NSMakePoint(x,driver.cocoaview.bounds.size.height-y) toView:nil];
		auto *e=[NSEvent mouseEventWithType:type location:p modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
		switch(type) {
			case NSEventTypeRightMouseDown: [driver.cocoaview rightMouseDown:e]; break;
			case NSEventTypeRightMouseDragged: [driver.cocoaview rightMouseDragged:e]; break;
			case NSEventTypeRightMouseUp: [driver.cocoaview rightMouseUp:e]; break;
			case NSEventTypeOtherMouseDown: [driver.cocoaview otherMouseDown:e]; break;
			case NSEventTypeOtherMouseDragged: [driver.cocoaview otherMouseDragged:e]; break;
			case NSEventTypeOtherMouseUp: [driver.cocoaview otherMouseUp:e]; break;
			default: GenerationNeed(false,"unsupported navigation test event");
		}
		if(present) GenerationPaint(front);
	};
	const auto equal=[](Vec3 a,Vec3 b){return a.x==b.x && a.y==b.y && a.z==b.z;};
	const auto world_view=[&] { const auto view=front.Menu()->WorldView(); GenerationNeed(bool(view),"presented world camera absent"); return *view; };
	const auto initial=world_view();
	mouse(NSEventTypeRightMouseDown,400,300); mouse(NSEventTypeRightMouseDragged,440,280); mouse(NSEventTypeRightMouseUp,440,280);
	GenerationNeed(!equal(initial.position,world_view().position),"native RMB rotation did not reach shipping camera");
	const auto rotated=world_view();
	mouse(NSEventTypeOtherMouseDown,400,300); mouse(NSEventTypeOtherMouseDragged,450,330); mouse(NSEventTypeOtherMouseUp,450,330);
	GenerationNeed(!equal(rotated.target,world_view().target),"native middle pan did not reach shipping camera");
	const auto zoom_before=world_view();
	CGEventRef scroll=CGEventCreateScrollWheelEvent(nullptr,kCGScrollEventUnitLine,1,1); GenerationNeed(scroll!=nullptr,"native wheel creation failed");
	const auto window_point=[driver.cocoaview convertPoint:NSMakePoint(400,driver.cocoaview.bounds.size.height-300) toView:nil];
	const auto screen_point=[driver.window convertPointToScreen:window_point];
	CGEventSetLocation(scroll,CGPointMake(screen_point.x,CGDisplayBounds(CGMainDisplayID()).size.height-screen_point.y));
	NSEvent *wheel=[NSEvent eventWithCGEvent:scroll]; GenerationNeed(wheel!=nil,"native wheel conversion failed");
	std::printf("W37-008 wheel window=%ld expected=%ld location=%.2f,%.2f delta=%.2f\n",long(wheel.windowNumber),long(driver.window.windowNumber),wheel.locationInWindow.x,wheel.locationInWindow.y,double(wheel.scrollingDeltaY));
	GenerationNeed(wheel.window==nil || wheel.window==driver.window,"native wheel targets another window");
	[driver.cocoaview scrollWheel:wheel]; CFRelease(scroll); GenerationPaint(front);
	GenerationNeed(!equal(zoom_before.position,world_view().position),"native wheel did not reach shipping camera");
	mouse(NSEventTypeRightMouseDown,400,300); [NSApp hide:nil];
	const auto lost_deadline=std::chrono::steady_clock::now()+std::chrono::seconds(2);
	while(driver.window.isKeyWindow && std::chrono::steady_clock::now()<lost_deadline) {
		NSEvent *e=[NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:.01] inMode:NSDefaultRunLoopMode dequeue:YES]; if(e) [NSApp sendEvent:e];
	}
	GenerationNeed(!driver.window.isKeyWindow,"native focus loss not established"); GenerationNeed(front.FocusChanged(driver.window.isKeyWindow,error),error);
	const auto lost=world_view(); mouse(NSEventTypeRightMouseDragged,490,240,false);
	GenerationFocus(driver); GenerationNeed(front.FocusChanged(driver.window.isKeyWindow,error),error);
	mouse(NSEventTypeRightMouseDragged,520,210); mouse(NSEventTypeRightMouseUp,520,210);
	GenerationNeed(equal(lost.position,world_view().position),"camera moved after focus cancelled held drag");
	mouse(NSEventTypeOtherMouseDown,400,300); [driver.window setContentSize:NSMakeSize(900,650)];
	GenerationNeed(front.SurfaceChanged(error),error); GenerationNeed(front.FocusChanged(driver.window.isKeyWindow,error),error); settle();
	GenerationNeed(front.Menu()->AcceptedWorld()->ticket==accepted->ticket,"resize replaced accepted native world");
	const auto resized=world_view(); mouse(NSEventTypeOtherMouseDragged,480,330); mouse(NSEventTypeOtherMouseUp,480,330);
	GenerationNeed(equal(resized.position,world_view().position),"resize retained held pan");
	GenerationCapture(front,"native-navigation-resized.png");
	GenerationKey(driver,QZ_ESCAPE,@"");
	GenerationNeed(front.Menu()->CurrentPhase()==Phase::Menu && !front.Menu()->AcceptedWorld(),"Escape failed to retire completed world");
	GenerationNeed(front.Menu()->WorldStatistics().render_batches==0 && front.Menu()->Scene()->stamp.world_epoch==0,"world resources survive menu return");
	GenerationKey(driver,QZ_ESCAPE,@""); GenerationNeed(front.Menu()->CurrentPhase()==Phase::Menu,"double return changed sole session");
	GenerationCapture(front,"native-navigation-menu.png");
	World3DRuntimeFrameWitness after{}; GenerationNeed(front.Resources().GetLastPresentWitness(after,error),error);
	GenerationNeed(World3DValidateVoxelResources(after,front.Lifecycle().Stamp().surface_generation,true),"navigation left invalid native resources");
	GenerationNeed(driver.window==native_window && driver.cocoaview==native_view && before.host_view_identity==after.host_view_identity &&
		after.generation>before.generation && after.present_sequence>0,"navigation replaced Cocoa window/view or failed surface renewal");
	std::printf("W37-008 shipping_entry=1 native_rmb=1 native_middle=1 native_wheel=1 focus_release=1 resize_release=1 menu_retired=1 double_return=1 Classic=0\n");
}
}
static void InspectionWorld(World3DFrontend &front)
{
	auto &driver = *static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());
	const auto ready = std::chrono::steady_clock::now()+std::chrono::seconds(30);
	for (;;) {
		GenerationPaint(front); const auto stats = front.Menu()->WorldStatistics();
		if (stats.render_batches && stats.ready_batches == stats.render_batches && !stats.pending_jobs) break;
		GenerationNeed(std::chrono::steady_clock::now() < ready, "W39 world failed to settle"); std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	const auto has = [&](uint32_t id) { const auto scene=front.Menu()->Scene(); return std::any_of(scene->elements.begin(), scene->elements.end(), [=](auto &e) { return e.id==id; }); };
	const auto pointer = [&](NSEventType type) {
		const auto p=[driver.cocoaview convertPoint:NSMakePoint(400,driver.cocoaview.bounds.size.height-350) toView:nil];
		auto *e=[NSEvent mouseEventWithType:type location:p modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
		if(type==NSEventTypeMouseMoved) [driver.cocoaview mouseMoved:e];
		else if(type==NSEventTypeLeftMouseDown) [driver.cocoaview mouseDown:e]; else [driver.cocoaview mouseUp:e];
		GenerationPaint(front);
	};
	pointer(NSEventTypeMouseMoved);
	std::printf("W39 diagnostic active=%u key_window=%u capture=%u hovered=%u tool=%u logical=%ux%u epoch=%llu\n",unsigned(NSApp.isActive),unsigned(driver.window.isKeyWindow),unsigned(front.Lifecycle().CaptureAllowed()),front.UiHovered(),unsigned(front.Menu()->LandscapeTool().kind),front.Lifecycle().Extent().logical_width,front.Lifecycle().Extent().logical_height,static_cast<unsigned long long>(front.Menu()->Scene()->stamp.world_epoch));
	const auto tooltip = std::chrono::steady_clock::now()+std::chrono::seconds(2);
	while(!has(8003)) { GenerationNeed(std::chrono::steady_clock::now()<tooltip,"native voxel tooltip missing"); std::this_thread::sleep_for(std::chrono::milliseconds(10)); GenerationPaint(front); }
	GenerationCapture(front,"w39-tooltip.png"); GenerationClick(driver,World3D::UI::HoverToggleControl);
	pointer(NSEventTypeLeftMouseDown); pointer(NSEventTypeLeftMouseUp);
	const auto scene=front.Menu()->Scene(); GenerationNeed(scene->world_hud && has(World3D::UI::InfoCloseControl),"plain native LMB failed to open voxel info");
	GenerationNeed(std::count_if(scene->elements.begin(),scene->elements.end(),[](auto &e){return e.id==World3D::UI::InfoPanelControl;})==1,"duplicate native info panel");
	GenerationCapture(front,"w39-land-info.png");
	World3DVisualCapture capture; std::string error; GenerationNeed(front.Resources().CaptureVisual(capture,error),error);
	size_t panel_pixels=0,close_pixels=0,world_pixels=0;
	for(size_t i=0;i<capture.depth.size();++i) {
		const auto *rgb=capture.ids.rgba.data()+i*4; const auto key=capture.ids.table.Decode({rgb[0],rgb[1],rgb[2]}); if(!key) continue;
		GenerationNeed(capture.reverse_depth?capture.depth[i]>0:capture.depth[i]<1,"visible native ID has background depth");
		if(key->layer==Scene::RenderLayer::Selection) {
			panel_pixels+=key->object.authoritative_id==UI::InfoPanelControl; close_pixels+=key->object.authoritative_id==UI::InfoCloseControl;
		} else world_pixels+=key->object.category==RenderObjectCategory::Tile;
	}
	GenerationNeed(panel_pixels>100 && close_pixels>10 && world_pixels>100,"native panel/world semantic pixels missing");
	const auto directory=std::filesystem::path(std::getenv("TMPDIR")).parent_path();
	const auto save=[&](const char *name,const auto &data) { std::ofstream file(directory/name,std::ios::binary); file.write(reinterpret_cast<const char *>(data.data()),data.size()*sizeof(data[0])); GenerationNeed(bool(file),"native inspection capture write failed"); };
	save("w39-land-info.rgba",capture.colour); save("w39-land-info.ids",capture.ids.rgba); save("w39-land-info.depth.f32",capture.depth);
	std::printf("W39 native inspection drawable=%ux%u panel_ID_pixels=%zu close_ID_pixels=%zu world_ID_pixels=%zu nonbackground_D32=1\n",capture.ids.width,capture.ids.height,panel_pixels,close_pixels,world_pixels);
	GenerationClick(driver,World3D::UI::InfoCloseControl);
	GenerationNeed(!has(World3D::UI::InfoPanelControl) && front.Menu()->CurrentPhase()==Phase::World,"Close retired world or kept panel");
	pointer(NSEventTypeLeftMouseDown); pointer(NSEventTypeLeftMouseUp); GenerationNeed(has(World3D::UI::InfoPanelControl),"native info did not reopen");
	GenerationKey(driver,QZ_ESCAPE,@""); GenerationNeed(!has(World3D::UI::InfoPanelControl) && front.Menu()->CurrentPhase()==Phase::World,"first Escape did not close only panel");
	for([[maybe_unused]] auto *window:Window::Iterate()) GenerationNeed(false,"W39 opened Classic window");
	GenerationKey(driver,QZ_ESCAPE,@""); GenerationNeed(front.Menu()->CurrentPhase()==Phase::Menu,"second Escape failed menu return");
	GenerationCapture(front,"w39-menu-return.png");
}
static void ConstructionWorld(World3DFrontend &front)
{
	auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());
	const auto settle=[&] {
		const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(5);
		for (unsigned i=0;;++i) {
			GenerationPaint(front); const auto stats=front.Menu()->WorldStatistics();
			if (i>=5 && stats.render_batches && stats.ready_batches==stats.render_batches && !stats.pending_jobs) return;
			GenerationNeed(std::chrono::steady_clock::now()<deadline,"construction world did not settle");
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	};
	settle();
	const auto project=[&](TileIndex tile,bool point)->std::optional<Backend::LogicalPoint> {
		const auto view=front.Menu()->WorldView(); GenerationNeed(bool(view),"construction camera missing");
		const auto extent=front.Lifecycle().Extent();
		Vec3 f{view->target.x-view->position.x,view->target.y-view->position.y,view->target.z-view->position.z};
		const auto dot=[](Vec3 a,Vec3 b){return a.x*b.x+a.y*b.y+a.z*b.z;};
		const auto normal=[&](Vec3 v){const float n=std::sqrt(dot(v,v));return Vec3{v.x/n,v.y/n,v.z/n};};
		f=normal(f); const auto r=normal(Vec3{-f.z,0,f.x}); const Vec3 u{r.y*f.z-r.z*f.y,r.z*f.x-r.x*f.z,r.x*f.y-r.y*f.x};
		const float offset=point?.125f:.5f, x=TileX(tile)+offset,z=TileY(tile)+offset;
		const Vec3 d{x-view->position.x,GetSlopePixelZ(int(x*16),int(z*16))*.03125f-view->position.y,z-view->position.z};
		const float depth=dot(d,f); if(depth<=view->near_plane) return {};
		const float focal=extent.logical_height/(2*std::tan(view->vertical_fov*3.14159265358979323846f/360));
		Backend::LogicalPoint p{extent.logical_width/2.f+dot(d,r)*focal/depth,extent.logical_height/2.f-dot(d,u)*focal/depth};
		if(p.x<16 || p.x>extent.logical_width-16 || p.y<150 || p.y>extent.logical_height-130) return {};
		return p;
	};
	const auto pointer=[&](NSEventType type,Backend::LogicalPoint p,bool shift=false) {
		const auto location=[driver.cocoaview convertPoint:NSMakePoint(p.x,driver.cocoaview.bounds.size.height-p.y) toView:nil];
		auto *event=[NSEvent mouseEventWithType:type location:location modifierFlags:shift?NSEventModifierFlagShift:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
		if(type==NSEventTypeLeftMouseDown) [driver.cocoaview mouseDown:event]; else if(type==NSEventTypeLeftMouseUp) [driver.cocoaview mouseUp:event];
		else if(type==NSEventTypeLeftMouseDragged) [driver.cocoaview mouseDragged:event];
		else if(type==NSEventTypeOtherMouseDown) [driver.cocoaview otherMouseDown:event];
		else if(type==NSEventTypeOtherMouseDragged) [driver.cocoaview otherMouseDragged:event];
		else if(type==NSEventTypeOtherMouseUp) [driver.cocoaview otherMouseUp:event]; else [driver.cocoaview mouseMoved:event];
	};
	const auto query=[](LandscapeTool tool,TileIndex start,TileIndex end) {
		if(tool==LandscapeTool::Raise || tool==LandscapeTool::Lower || tool==LandscapeTool::Level)
			return ExtractCommandCost(Command<Commands::LevelLand>::Do({},end,start,false,tool==LandscapeTool::Raise?LevelMode::Raise:tool==LandscapeTool::Lower?LevelMode::Lower:LevelMode::Level));
		if(tool==LandscapeTool::Clear) return ExtractCommandCost(Command<Commands::ClearArea>::Do({},end,start,false));
		if(tool==LandscapeTool::Trees) return Command<Commands::PlantTree>::Do({},end,start,255,false);
		return Command<Commands::BuildCanal>::Do({},end,start,tool==LandscapeTool::Canal?WaterClass::Canal:tool==LandscapeTool::River?WaterClass::River:WaterClass::Sea,false);
	};
	TileIndex cleared_sea=INVALID_TILE; Backend::LogicalPoint last_point{};
	for(unsigned id=1;id<=8;++id) {
		const auto tool=LandscapeTool(id); GenerationClick(driver,UI::LandscapeToolControl+id);
		GenerationNeed(front.Menu()->LandscapeTool().kind==tool,"toolbar failed native selection");
		TileIndex start=INVALID_TILE,end=INVALID_TILE; Backend::LogicalPoint a{},b{}; CommandCost expected;
		for(TileIndex tile:Map::Iterate()) {
			if(!IsValidTile(tile) || TileX(tile)<2 || TileY(tile)<2 || TileX(tile)+2>=Map::SizeX() || TileY(tile)+2>=Map::SizeY()) continue;
			if(tool==LandscapeTool::Clear) {
				if(!IsTileType(tile,TileType::Water) || !IsSea(tile) || TileHeight(tile)!=0 || GetTileSlope(tile)!=SLOPE_FLAT) continue;
			} else if(!IsTileType(tile,TileType::Clear) || (tool==LandscapeTool::Sea ? tile!=cleared_sea : tile==cleared_sea)) continue;
			if(id>=5 && GetTileSlope(tile)!=SLOPE_FLAT) continue;
			if(tool==LandscapeTool::Sea && TileHeight(tile)!=0) continue;
			const auto far=tool==LandscapeTool::Level?TileXY(TileX(tile)+1,TileY(tile)):tile;
			const auto from=project(tile,id<=3),to=project(far,id<=3); if(!from || !to) continue;
			const auto query_map=InfoMapBytes(); const auto query_random=_random;
			const auto cost=ExtractCommandCost(query(tool,tile,far));
			GenerationNeed(InfoMapBytes()==query_map && _random.state[0]==query_random.state[0] && _random.state[1]==query_random.state[1],"original query mutated map or RNG");
			if(cost.Failed() || (tool==LandscapeTool::Level && cost.GetCost()==0)) continue;
			pointer(NSEventTypeMouseMoved,*from); GenerationPaint(front);
			const auto target=front.Menu()->ConstructionTarget();
			if(!target || target->x!=TileX(tile) || target->y!=TileY(tile)) continue; // Occluded/sloped point, not an execution retry.
			start=tile;end=far;a=*from;b=*to;expected=cost;break;
		}
		GenerationNeed(start!=INVALID_TILE,"no original-command-valid visible construction site for tool"+std::to_string(id));
		last_point=a;
		const auto map=InfoMapBytes(); const auto random=_random; const auto commits=front.Menu()->ConstructionCommits();
		pointer(NSEventTypeLeftMouseDown,a,true); pointer(NSEventTypeLeftMouseDragged,b,true); pointer(NSEventTypeLeftMouseUp,b,true); GenerationPaint(front);
		GenerationNeed(front.Menu()->ConstructionCommits()==commits && InfoMapBytes()==map && _random.state[0]==random.state[0] && _random.state[1]==random.state[1],"Shift estimate mutated native world or submitted");
		const auto estimate=front.Menu()->ConstructionEstimate(); GenerationNeed(estimate && estimate->cost.Succeeded() && estimate->cost.GetCost()==expected.GetCost(),"displayed estimate differs from original command");
		GenerationCapture(front,("w40-tool"+std::to_string(id)+"-preview.png").c_str());
		const Picking::PickTile target{TileX(end),TileY(end)}; const auto before=front.Menu()->DisplayedGeometryHash(target);
		GenerationNeed(before!=0,"construction target has no displayed facets before edit");
		pointer(NSEventTypeLeftMouseDown,a); pointer(NSEventTypeLeftMouseDragged,b); pointer(NSEventTypeLeftMouseUp,b);
		const auto result=front.Menu()->LastConstruction();
		GenerationNeed(front.Menu()->ConstructionCommits()==commits+1 && result && result->disposition==ConstructionDisposition::Executed && result->cost.GetCost()==expected.GetCost(),"tool did not execute exactly one matching original command");
		GenerationNeed(InfoMapBytes()!=map,"successful construction changed no native map data");
		if(id>=6) GenerationNeed(IsTileType(end,TileType::Water) && GetWaterClass(end)==(tool==LandscapeTool::Canal?WaterClass::Canal:tool==LandscapeTool::River?WaterClass::River:WaterClass::Sea),"water tool created wrong original class");
		if(tool==LandscapeTool::Clear) { GenerationNeed(IsTileType(end,TileType::Clear),"original water clearing did not create dry Sea fixture"); cleared_sea=end; }
		pointer(NSEventTypeLeftMouseUp,b); GenerationNeed(front.Menu()->ConstructionCommits()==commits+1,"duplicate release submitted twice");
		StateGameLoop(); GenerationPaint(front);
		const auto after=front.Menu()->DisplayedGeometryHash(target);
		GenerationNeed(after!=0 && after!=before,"edit missed one settled tick plus one native frame or lost all facets");
		settle(); GenerationCapture(front,("w40-tool"+std::to_string(id)+"-edited.png").c_str());
		std::printf("W40-GATE tool=%u query_readonly=1 shift_readonly=1 original_cost=%lld commits=1 map_changed=1 duplicate_release=0\n",id,static_cast<long long>(expected.GetCost()));
		GenerationKey(driver,QZ_ESCAPE,@""); GenerationNeed(front.Menu()->LandscapeTool().kind==LandscapeTool::None && front.Menu()->CurrentPhase()==Phase::World,"Escape did not cancel only construction tool");
	}
	GenerationClick(driver,UI::LandscapeToolControl+unsigned(LandscapeTool::Canal)); bool invalid=false;
	for(TileIndex tile:Map::Iterate()) {
		if(!IsValidTile(tile) || !IsTileType(tile,TileType::Clear) || GetTileSlope(tile)==SLOPE_FLAT) continue;
		const auto at=project(tile,false); if(!at) continue;
		const auto before=InfoMapBytes(); const auto random=_random; const auto commits=front.Menu()->ConstructionCommits();
		const auto expected=query(LandscapeTool::Canal,tile,tile); if(expected.Succeeded()) continue;
		pointer(NSEventTypeMouseMoved,*at); GenerationPaint(front); const auto target=front.Menu()->ConstructionTarget();
		if(!target || target->x!=TileX(tile) || target->y!=TileY(tile)) continue;
		const auto estimate=front.Menu()->ConstructionEstimate();
		GenerationNeed(estimate && estimate->cost.Failed() && estimate->cost.GetErrorMessage()==expected.GetErrorMessage(),"invalid native preview lost exact original reason");
		GenerationNeed(InfoMapBytes()==before && front.Menu()->ConstructionCommits()==commits && _random.state[0]==random.state[0] && _random.state[1]==random.state[1],"invalid preview mutated native world");
		GenerationCapture(front,"w40-invalid-canal.png"); invalid=true; break;
	}
	GenerationNeed(invalid,"no visible command-invalid Canal site"); GenerationKey(driver,QZ_ESCAPE,@"");
	const auto map=InfoMapBytes(); const auto random=_random; const auto commits=front.Menu()->ConstructionCommits();
	const auto unchanged=[&](const char *step) {
		const bool same_map=InfoMapBytes()==map, same_random=_random.state[0]==random.state[0] && _random.state[1]==random.state[1];
		std::printf("W40 cancellation step=%s commits=%llu expected=%llu map_same=%u RNG_same=%u\n",step,static_cast<unsigned long long>(front.Menu()->ConstructionCommits()),static_cast<unsigned long long>(commits),unsigned(same_map),unsigned(same_random));
		GenerationNeed(front.Menu()->ConstructionCommits()==commits && same_map && same_random,std::string("cancelled construction leaked a command or mutated map/RNG at ")+step);
	};
	const std::array<unsigned short,8> keys{QZ_1,QZ_2,QZ_3,QZ_4,QZ_5,QZ_6,QZ_7,QZ_8};
	for(unsigned i=0;i<keys.size();++i) {
		GenerationKey(driver,keys[i],[NSString stringWithFormat:@"%u",i+1]);
		GenerationNeed(front.Menu()->LandscapeTool().kind==LandscapeTool(i+1),"native hotkey did not select tool");
		GenerationKey(driver,QZ_ESCAPE,@"");
		unchanged("hotkey");
	}
	GenerationClick(driver,UI::LandscapeToolControl+1); pointer(NSEventTypeLeftMouseDown,last_point);
	GenerationKey(driver,QZ_ESCAPE,@""); pointer(NSEventTypeLeftMouseUp,last_point); GenerationPaint(front); unchanged("Escape");
	GenerationNeed(front.Menu()->LandscapeTool().kind==LandscapeTool::None && front.Menu()->CurrentPhase()==Phase::World,"pending Escape failed to cancel without menu return");
	GenerationClick(driver,UI::LandscapeToolControl+1); pointer(NSEventTypeLeftMouseDown,last_point);
	const auto scene=front.Menu()->Scene(); const auto ui=std::find_if(scene->elements.begin(),scene->elements.end(),[](auto &e){return e.id==UI::HoverToggleControl;});
	GenerationNeed(ui!=scene->elements.end(),"native hover control missing");
	const Backend::LogicalPoint ui_point{ui->logical_bounds.x+ui->logical_bounds.width/2,ui->logical_bounds.y+ui->logical_bounds.height/2};
	pointer(NSEventTypeLeftMouseDragged,ui_point); pointer(NSEventTypeLeftMouseUp,ui_point); GenerationPaint(front); unchanged("UI");
	GenerationNeed(!front.Menu()->ConstructionEstimate(),"UI-consumed drag retained world preview");
	pointer(NSEventTypeLeftMouseDown,last_point); [NSApp hide:nil]; std::string error;
	const auto lost_until=std::chrono::steady_clock::now()+std::chrono::seconds(2);
	while(driver.window.isKeyWindow && std::chrono::steady_clock::now()<lost_until) {
		NSEvent *e=[NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:.01] inMode:NSDefaultRunLoopMode dequeue:YES]; if(e) [NSApp sendEvent:e];
	}
	GenerationNeed(!driver.window.isKeyWindow,"construction focus loss not established"); GenerationNeed(front.FocusChanged(false,error),error);
	GenerationFocus(driver); GenerationNeed(front.FocusChanged(driver.window.isKeyWindow,error),error);
	pointer(NSEventTypeLeftMouseUp,last_point); GenerationPaint(front); unchanged("focus");
	GenerationNeed(front.Menu()->LandscapeTool().kind==LandscapeTool::None,"focus loss retained construction tool");
	GenerationClick(driver,UI::LandscapeToolControl+1); pointer(NSEventTypeLeftMouseDown,last_point);
	const auto before_pan=front.Menu()->WorldView(); GenerationNeed(bool(before_pan),"pan camera absent");
	pointer(NSEventTypeOtherMouseDown,last_point); pointer(NSEventTypeOtherMouseDragged,{last_point.x+20,last_point.y+10}); pointer(NSEventTypeOtherMouseUp,{last_point.x+20,last_point.y+10});
	pointer(NSEventTypeLeftMouseUp,last_point); GenerationPaint(front); unchanged("pan");
	const auto after_pan=front.Menu()->WorldView(); GenerationNeed(after_pan && (after_pan->target.x!=before_pan->target.x || after_pan->target.z!=before_pan->target.z),"active construction prevented native pan");
	GenerationNeed(front.Menu()->LandscapeTool().kind==LandscapeTool::Raise,"camera pan lost selected construction tool");
	GenerationKey(driver,QZ_ESCAPE,@""); GenerationCapture(front,"w40-cancelled-navigation.png");
	std::printf("W40-GATE hotkeys=8 pending_escape=1 UI_consumption=1 focus_cancel=1 pan_retains_tool=1 cancelled_commits=0\n");
}
#include "world3d_v2_inspection_fixture.h"
static void NativeGenerationJourney(bool cancel_completed, bool publish_world = false, bool authored_terrain = false, bool authored_water = false, bool authored_vegetation = false, bool navigate = false,bool roads=false,bool shore=false,bool inspection=false,bool construction=false,bool information=false)
{
	const char *scratch = std::getenv("TMPDIR"); REQUIRE(scratch);
	std::vector<std::string> values{[NSBundle.mainBundle.executablePath fileSystemRepresentation], "-x", "-Q", "-c", std::string(scratch) + "/generation.cfg", "-r", "800x600",
		"-v", "cocoa:no_threads", "-b", "32bpp-simple", "-s", "null", "-m", "null", "-I", "OpenGFX", "-S", "NoSound", "-M", "NoMusic"};
	std::vector<std::string_view> args; for (const auto &value : values) args.push_back(value);
	std::atomic<bool> done{false}, started{false}, captured{false}; std::atomic<uint64_t> start_presents{0};
	std::string error; std::vector<GenerationProgress> observed; bool completed = false;
	const auto finish = [&] {
		auto &front = *static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance())->world3d_frontend;
		if (cancel_completed) {
			GenerationNeed(front.Menu()->CurrentPhase() == Phase::Generating, "late-cancel fixture missed the unconsumed completion boundary");
			GenerationNeed(bool(NativeSimulation().CancelGeneration(1)), "native completion refused cancellation before snapshot consumption");
			GenerationNeed(!NativeSimulation().TakeCompletedWorld(), "cancelled native completion remained available");
		}
		GenerationPaint(front);
		GenerationNeed(front.Menu()->CurrentPhase() == (cancel_completed ? Phase::Menu : Phase::World), "settled or cancelled native snapshot entered the wrong phase");
		GenerationNeed(Map::SizeX() == 64 && Map::SizeY() == 64 && _game_mode == GameMode::Editor, "wrong authoritative map dimensions or mode");
		GenerationNeed(_settings_game.game_creation.generation_seed == 202512 && _settings_game.game_creation.landscape == (shore ? LandscapeType::Arctic : LandscapeType::Temperate), "copied request changed before original generation");
		GenerationNeed(Town::GetNumItems() == 0 && Industry::GetNumItems() == 0 && Vehicle::GetNumItems() == 0, "economic world generated instead of Editor landscape");
		for ([[maybe_unused]] auto *window : Window::Iterate()) GenerationNeed(false, "original windows exist during native generation");
		if (publish_world) GenerationWorld(front, authored_terrain, authored_water, authored_vegetation,shore);
		if (navigate) NavigationWorld(front,roads);
		if (inspection) InspectionWorld(front);
		if (construction) ConstructionWorld(front);
		if (information) NativeInformationFixtures(front);
		completed = true; HandleExitGameRequest();
	};
	// Requeue across owner turns: first post-completion drain runs before UI snapshot consumption.
	std::function<void()> cancel_watch;
	cancel_watch = [&] {
		try {
			const auto progress = NativeSimulation().ReadProgress();
			GenerationNeed(!progress.aborted && !progress.error, "native generation failed before late cancellation");
			if (!progress.finished) { VideoDriver::GetInstance()->QueueOnMainThread(std::function<void()>(cancel_watch)); return; }
			finish();
		} catch (const std::exception &e) { error = e.what(); HandleExitGameRequest(); }
	};
	std::thread observer([&] {
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30); bool queued = false, capture_queued = false, finish_queued = false;
		auto on_main = [&](std::function<void()> work) { VideoDriver::GetInstance()->QueueOnMainThread([&, work] { try { work(); } catch (const std::exception &e) { error = e.what(); HandleExitGameRequest(); } }); };
		while (!done.load()) {
			if (!queued && ProcessRenderGuard().Trace().native_presents >= 3) {
				queued = true; on_main([&] {
					auto &driver = *static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());
					GenerationFocus(driver);
					GenerationClick(driver, 200); const auto scene = driver.world3d_frontend->Menu()->Scene();
					GenerationNeed(std::any_of(scene->elements.begin(), scene->elements.end(), [](const auto &e) { return e.id == 507 && e.enabled; }), "Generate did not become available with real readiness");
					if(shore) GenerationClick(driver,501);
					GenerationClick(driver, 504); GenerationClick(driver, 505); GenerationKey(driver, QZ_HOME, @"");
					for (int i = 0; i < 16; ++i) GenerationKey(driver, QZ_DELETE, @""); GenerationKey(driver, QZ_2, @"202512");
					if(roads) GenerationClick(driver,506);
					GenerationClick(driver, 507); GenerationNeed(driver.world3d_frontend->Menu()->CurrentPhase() == Phase::Generating, "Generate did not enter sole session Generating");
					start_presents = ProcessRenderGuard().Trace().native_presents; started = true;
					if (cancel_completed) VideoDriver::GetInstance()->QueueOnMainThread(std::function<void()>(cancel_watch));
				});
			}
			if (started.load()) {
				const auto progress = NativeSimulation().ReadProgress(); observed.push_back(progress);
				if (!capture_queued && progress.total > 0 && progress.percent > 0 && !progress.finished && ProcessRenderGuard().Trace().native_presents > start_presents.load()) {
					capture_queued = true; on_main([&] {
						auto &front = *static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance())->world3d_frontend;
						const auto copied = NativeSimulation().ReadProgress();
						GenerationNeed(HasModalProgress() && !copied.finished && copied.percent > 0 && front.Menu()->CurrentPhase() == Phase::Generating, "progress capture missed active original generation");
						GenerationPaint(front);
						if (publish_world) GenerationNeed(!front.Menu()->AcceptedWorld(), "World snapshot escaped during modal generation");
						const auto scene = front.Menu()->Scene(); GenerationNeed(scene && std::any_of(scene->elements.begin(), scene->elements.end(), [](const auto &e) { return e.id == 600; }), "actual progress geometry was not presented");
						GenerationCapture(front); captured = true;
						std::printf("W37-001 actual progress stage=%u percent=%u completed=%u total=%u modal=1\n", copied.stage, copied.percent, copied.completed, copied.total);
					});
				}
				if (!cancel_completed && !finish_queued && (progress.finished || progress.aborted || progress.error)) {
					finish_queued = true; on_main(finish);
				}
			}
			if (std::chrono::steady_clock::now() > deadline) { on_main([&] { throw std::runtime_error("native generation integration timed out"); }); return; }
			std::this_thread::sleep_for(std::chrono::milliseconds(1));
		}
	});
	const int result = openttd_main(args); done = true; observer.join(); INFO(error);
	CHECK(result == 0); REQUIRE(error.empty()); REQUIRE(completed); REQUIRE(captured); REQUIRE_FALSE(observed.empty());
	constexpr std::array<int, 14> weights{0, 5, 14, 17, 20, 40, 55, 60, 65, 80, 85, 95, 99, 100}; uint8_t last = 0;
	for (const auto &p : observed) {
		if (p.total == 0) continue;
		REQUIRE(p.stage < 13); CHECK(p.ticket == 1); CHECK(p.stage >= last); last = p.stage; CHECK(p.completed <= p.total);
		CHECK(p.percent == weights[p.stage] + (weights[p.stage + 1] - weights[p.stage]) * (p.completed == 0 ? 0 : p.completed - 1) / p.total);
	}
	CHECK(ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native W37-001 actual Generate queues original landscape and presents copied progress", "[.world3d-native]")
{ NativeGenerationJourney(false); }
TEST_CASE("native W37-001 late completion cancellation cannot publish its queued snapshot", "[.world3d-native]")
{ NativeGenerationJourney(true); }
TEST_CASE("native W37-004 completed original map owns and retires real GPU resources", "[.world3d-native]")
{ NativeGenerationJourney(false, true); }
TEST_CASE("native W37-005 authored terrain volume renders original map at four yaws", "[.world3d-native]")
{ NativeGenerationJourney(false, true, true); }
TEST_CASE("native W37-006 authored water volume renders original map at four yaws", "[.world3d-native]")
{ NativeGenerationJourney(false, true, true, true); }
TEST_CASE("native W37-007 authored forest renders four yaws and a genuine voxel close-up", "[.world3d-native]")
{ NativeGenerationJourney(false, true, true, true, true); }
TEST_CASE("native W37-008 shipping world navigation focus resize and double menu return", "[.world3d-native]")
{ NativeGenerationJourney(false,false,false,false,false,true); }
TEST_CASE("native W37-009 shipping road option draws original command records as solid voxel roads", "[.world3d-native]")
{ NativeGenerationJourney(false,false,false,false,false,true,true); }
TEST_CASE("native W37-010 dry shore trees and adjacent voxel water at four close-up yaws", "[.world3d-native]")
{ NativeGenerationJourney(false,true,true,true,true,false,false,true); }
TEST_CASE("native W39 shipping voxel tooltip pointer information Close Escape and menu", "[.world3d-native]")
{
	REQUIRE(setenv("OPENTTD_V2_VISUAL_CAPTURE","1",1)==0);
	struct Reset { ~Reset(){unsetenv("OPENTTD_V2_VISUAL_CAPTURE");} } reset;
	NativeGenerationJourney(false,false,false,false,false,false,false,false,true);
}
TEST_CASE("native W40 all eight voxel toolbar tools execute original commands once", "[.world3d-native]")
{ NativeGenerationJourney(false,false,false,false,false,false,false,false,false,true); }
TEST_CASE("native W39 all original information classes route to Metal panels", "[.world3d-native]")
{
	REQUIRE(setenv("OPENTTD_V2_VISUAL_CAPTURE","1",1)==0);
	struct Reset { ~Reset(){unsetenv("OPENTTD_V2_VISUAL_CAPTURE");} } reset;
	NativeGenerationJourney(false,false,false,false,false,false,false,false,true,false,true);
}
#endif
