/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/ui/scene.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/math/screen_ray.h"
#include <fstream>
using namespace World3D;
using namespace World3D::UI;
namespace {
std::string PackBytes()
{
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream file(root / "build/v2/W36-002/menu.pack.json"); REQUIRE(file.good());
	return {std::istreambuf_iterator<char>(file), {}};
}
std::vector<UiControl> Controls()
{
	return {{1, "panel", {UiAnchor::TopLeft, 40, 40, 400, 300, 0, 12}},
		{2, "button", {UiAnchor::TopLeft, 80, 100, 220, 48, 16, 12}},
		{3, "slider_rail", {UiAnchor::TopLeft, 80, 200, 220, 16, 16, 8}},
		{4, "slider_thumb", {UiAnchor::TopLeft, 174, 192, 24, 32, 32, 12}}};
}
constexpr Backend::SurfaceExtent EXTENT{1280, 800, 1280, 800};
constexpr Frontend::SceneStamp STAMP{7, 11, 0};
}

TEST_CASE("W36-002 admitted authored pack retains actual model extents and materials")
{
	const auto pack = ReadUiVoxelPack(PackBytes()); REQUIRE(pack);
	CHECK(pack.Value().models.size() == 8); CHECK(pack.Value().palette.size() == 12);
	const auto &model = *std::find_if(pack.Value().models.begin(), pack.Value().models.end(), [](const auto &m) { return m.id == "button"; });
	CHECK(model.vertices.size() == 736); CHECK(model.indices.size() == 1104);
	CHECK(model.bounds.max.x == 1.5f); CHECK(model.bounds.max.y == 0.5f); CHECK(model.bounds.max.z == 0.375f);
}

TEST_CASE("W36-002 malformed compiled data rejects before scene resource work")
{
	const auto original = nlohmann::json::parse(PackBytes()); REQUIRE(ReadUiVoxelPack(original.dump()));
	for (const auto &mutate : std::vector<std::function<void(nlohmann::json &)>>{
		[](auto &j) { j["models"][0]["vertices"][0][6] = 99; },
		[](auto &j) { j["models"][0]["indices"][0] = 99999999; },
		[](auto &j) { j["models"][0]["indices"][1] = j["models"][0]["indices"][0]; },
		[](auto &j) { j["models"][0]["bounds"]["max"][2] = 0; },
		[](auto &j) { j["models"][0]["anchors"]["centre"] = {999, 999, 999}; },
		[](auto &j) { j["models"][0]["vertices"][0][3] = 2; },
		[](auto &j) { j["models"][0]["billboard"] = true; },
		[](auto &j) { j["models"][1]["id"] = j["models"][0]["id"]; },
		[](auto &j) { j["palette"][0]["rgba"][3] = 0; },
		[](auto &j) { j["pack_id"] = "../m1"; }}) {
		auto bad = original; mutate(bad); const auto result = ReadUiVoxelPack(bad.dump());
		REQUIRE_FALSE(result); CHECK(result.GetError().Category() == Backend::ErrorCategory::InvalidData);
	}
	CHECK_FALSE(ReadUiVoxelPack("{}")); CHECK_FALSE(ReadUiVoxelPack(PackBytes() + std::string("\0extra", 6)));
	CHECK_FALSE(ReadUiVoxelPack("{\"schema_version\":1," + PackBytes().substr(1)));
}

TEST_CASE("W36-002 presented controls have three literal separated depths and copied flags")
{
	const auto pack = ReadUiVoxelPack(PackBytes()); REQUIRE(pack); auto controls = Controls();
	controls[1].enabled = false; controls[3].focused = true; controls[0].modal = true;
	const auto built = BuildUiScene(pack.Value(), EXTENT, STAMP, controls); REQUIRE(built);
	const auto &scene = built.Value(); REQUIRE(scene.elements.size() == 4); CHECK(scene.meshes.size() == 4);
	CHECK(scene.stamp.scene_revision == 11); CHECK(scene.camera.surface_generation == 7);
	const auto &panel = scene.elements[0], &button = scene.elements[1], &thumb = scene.elements[3];
	CHECK(panel.world_bounds.min.z == 0); CHECK(panel.world_bounds.max.z == 12);
	CHECK(button.world_bounds.min.z == 16); CHECK(button.world_bounds.max.z == 28);
	CHECK(thumb.world_bounds.min.z == 32); CHECK(thumb.world_bounds.max.z == 44);
	CHECK(button.world_bounds.min.x == 80); CHECK(button.world_bounds.min.y == 652);
	CHECK(button.anchors.at("label").x == Approx(190)); CHECK(button.anchors.at("label").y == Approx(676));
	CHECK(button.anchors.at("label").z == Approx(28));
	CHECK_FALSE(button.enabled); CHECK(thumb.focused); CHECK(panel.modal);
	controls.push_back({5, "button", {UiAnchor::BottomRight, 40, 40, 220, 48, 16, 12}});
	const auto repeated = BuildUiScene(pack.Value(), EXTENT, STAMP, controls); REQUIRE(repeated);
	CHECK(repeated.Value().elements.size() == 5); CHECK(repeated.Value().meshes.size() == 4);
	auto grey = pack.Value(); for (auto &entry : grey.palette) entry.srgb = {128, 128, 128, 255};
	const auto linear = BuildUiScene(grey, EXTENT, STAMP, controls); REQUIRE(linear);
	const auto &colour = linear.Value().meshes[0].descriptor.colours[0];
	CHECK(colour[0] == Approx(0.2158605f)); CHECK(colour[1] == Approx(0.2158605f)); CHECK(colour[2] == Approx(0.2158605f)); CHECK(colour[3] == 1);
}

TEST_CASE("W36-002 anchored resize and HiDPI keep logical positions and real camera scale")
{
	const auto pack = ReadUiVoxelPack(PackBytes()); REQUIRE(pack);
	std::vector<UiControl> controls{{1, "panel", {UiAnchor::BottomRight, 40, 40, 400, 300, 0, 12}}};
	const auto small = BuildUiScene(pack.Value(), EXTENT, STAMP, controls); REQUIRE(small);
	const auto large = BuildUiScene(pack.Value(), {1920, 1080, 1920, 1080}, STAMP, controls); REQUIRE(large);
	const auto retina = BuildUiScene(pack.Value(), {1280, 800, 2560, 1600}, STAMP, controls); REQUIRE(retina);
	CHECK(small.Value().elements[0].logical_bounds.x == 840); CHECK(small.Value().elements[0].logical_bounds.y == 460);
	CHECK(large.Value().elements[0].logical_bounds.x == 1480); CHECK(large.Value().elements[0].logical_bounds.y == 740);
	CHECK(retina.Value().elements[0].world_bounds.min.x == small.Value().elements[0].world_bounds.min.x);
	const auto ray = ScreenPointToRay(small.Value().camera.matrices, 1280, 800, 0, 0); REQUIRE(ray);
	const float t = -ray->origin.z / ray->direction.z;
	CHECK(ray->origin.x + t * ray->direction.x == Approx(0.5f).margin(0.001f));
	CHECK(ray->origin.y + t * ray->direction.y == Approx(799.5f).margin(0.001f));
}

TEST_CASE("W36-002 invalid layout IDs assets and empty surfaces cannot publish")
{
	const auto pack = ReadUiVoxelPack(PackBytes()); REQUIRE(pack);
	CHECK_FALSE(BuildUiScene(pack.Value(), {}, STAMP, Controls())); CHECK_FALSE(BuildUiScene(pack.Value(), EXTENT, {}, Controls()));
	for (const auto &mutate : std::vector<std::function<void(std::vector<UiControl> &)>>{
		[](auto &c) { c[0].layout.thickness = 0; }, [](auto &c) { c[0].id = c[1].id; },
		[](auto &c) { c[0].model = "missing"; }, [](auto &c) { c[0].layout.width = -1; },
		[](auto &c) { c[0].layout.x = INFINITY; }, [](auto &c) { c[0].layout.x = 1200; }}) {
		auto controls = Controls(); mutate(controls); CHECK_FALSE(BuildUiScene(pack.Value(), EXTENT, STAMP, controls));
	}
}

TEST_CASE("W36-002 same scene seam uploads owned resources and clears only its own objects")
{
	const auto pack = ReadUiVoxelPack(PackBytes()); REQUIRE(pack);
	const auto scene = BuildUiScene(pack.Value(), EXTENT, STAMP, Controls()); REQUIRE(scene);
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize(EXTENT));
	const auto unrelated_mesh = backend.Meshes()->Create(scene.Value().meshes[0].descriptor, false); REQUIRE(unrelated_mesh);
	const auto unrelated_material = backend.Materials()->Create({}); REQUIRE(unrelated_material);
	const auto unrelated_object = backend.Objects()->Create({unrelated_mesh.Value(), unrelated_material.Value(), {RenderObjectCategory::Object, 99, 1}, {}, Scene::RenderLayer::OpaqueObjects}); REQUIRE(unrelated_object);
	UiSceneResources resources(*backend.Meshes(), *backend.Materials(), *backend.Objects(), *backend.Fence());
	REQUIRE(resources.Replace(scene.Value())); CHECK(backend.Meshes()->LiveCount() == 5);
	CHECK(backend.Materials()->LiveCount() == 2); CHECK(backend.Objects()->LiveCount() == 5);
	REQUIRE_FALSE(resources.Replace({})); CHECK(backend.Objects()->LiveCount() == 5);
	REQUIRE(resources.Replace(scene.Value())); CHECK(backend.Objects()->LiveCount() == 5);
	REQUIRE(resources.Clear()); REQUIRE(resources.Clear());
	CHECK(backend.Meshes()->LiveCount() == 1); CHECK(backend.Materials()->LiveCount() == 1); CHECK(backend.Objects()->LiveCount() == 1);
	REQUIRE(backend.Objects()->Info(unrelated_object.Value()));
	REQUIRE(backend.Objects()->Destroy(unrelated_object.Value())); REQUIRE(backend.Meshes()->Destroy(unrelated_mesh.Value())); REQUIRE(backend.Materials()->Destroy(unrelated_material.Value()));
	CHECK(backend.Meshes()->LiveCount() == 0); CHECK(backend.Materials()->LiveCount() == 0); CHECK(backend.Objects()->LiveCount() == 0);
}

#if defined(WORLD3D_V2_UI_SCENE_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/world3d_cocoa_view_adapter.h"
#include "../blitter/factory.hpp"
#include "../world3d/frontend/render_guard.h"
namespace {
void SaveCapture(std::vector<uint8_t> &pixels, World3DRuntimeExtent extent, const char *name)
{
	const char *scratch = std::getenv("TMPDIR"); REQUIRE(scratch);
	const auto target = std::filesystem::path(scratch).parent_path() / name;
	unsigned char *planes[5]{pixels.data(), nullptr, nullptr, nullptr, nullptr};
	NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:planes pixelsWide:extent.width pixelsHigh:extent.height
		bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace
		bitmapFormat:NSBitmapFormatAlphaNonpremultiplied bytesPerRow:extent.width * 4 bitsPerPixel:32];
	REQUIRE(bitmap != nil);
	NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}]; REQUIRE(png != nil);
	REQUIRE([png writeToFile:[NSString stringWithUTF8String:target.c_str()] atomically:YES]);
	[bitmap release];
}
size_t ForegroundPixels(const std::vector<uint8_t> &pixels)
{
	size_t count = 0;
	for (size_t i = 0; i < pixels.size(); i += 4)
		if (std::abs(int(pixels[i]) - pixels[0]) + std::abs(int(pixels[i + 1]) - pixels[1]) + std::abs(int(pixels[i + 2]) - pixels[2]) > 12) ++count;
	return count;
}
World3DRuntimeCamera NativeCamera(const UiScene &scene)
{
	const auto &v = scene.view; const auto &e = scene.camera.extent;
	return {scene.stamp.surface_generation, {v.position.x, v.position.y, v.position.z}, {v.target.x, v.target.y, v.target.z},
		v.vertical_fov, v.near_plane, v.far_plane, {0, 0, e.logical_width, e.logical_height}, {0, 0, e.drawable_width, e.drawable_height}};
}
}
TEST_CASE("W36-002 actual Metal UI has depth occlusion and a narrow nonempty side silhouette", "[.world3d-native]")
{
	@autoreleasepool {
		const auto pack = ReadUiVoxelPack(PackBytes()); REQUIRE(pack);
		auto &guard = Frontend::ProcessRenderGuard(); REQUIRE(guard.EnableVoxelMode());
		REQUIRE(BlitterFactory::SelectBlitter("32bpp-simple"));
		DriverFactoryBase::SelectDriver("cocoa:no_threads", Driver::Type::Video);
		auto *driver = static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()); REQUIRE(driver);
		struct Cleanup { ~Cleanup() { VideoDriver::GetInstance()->Stop(); } } cleanup;
		[driver->world3d_renderer_host setFrameSize:NSMakeSize(640, 400)];
		const auto generation = GetWorld3DCocoaViewAdapter().GetHandle().generation;
		World3DFrontend frontend; std::string error;
		REQUIRE(frontend.Start([NSBundle.mainBundle.executablePath fileSystemRepresentation], driver->world3d_renderer_host, generation, error));
		const auto extent = frontend.Lifecycle().Extent(); const Frontend::SceneStamp stamp{generation, 11, 0};
		Backend::LifecycleGuard lifecycle; lifecycle.Completed(Backend::LifecycleCall::Initialize);
		Backend::RenderThreadGuard thread; thread.Claim(); auto &owner = frontend.Resources();
		Backend::MeshResources meshes(lifecycle, thread, &owner); Backend::MaterialResources materials(lifecycle, thread, &owner);
		Backend::ObjectResources objects(lifecycle, thread, meshes, materials, &owner);
		UiSceneResources resources(meshes, materials, objects, owner);
		auto controls = Controls(); const auto scene = BuildUiScene(pack.Value(), extent, stamp, controls); REQUIRE(scene);
		REQUIRE(resources.Replace(scene.Value())); REQUIRE(frontend.PublishScene(11, 0, error));
		const auto camera = NativeCamera(scene.Value());
		const bool camera_set = frontend.SetCamera(camera, error); INFO(error); REQUIRE(camera_set);
		REQUIRE(frontend.Present(error));
		std::vector<uint8_t> layers; World3DRuntimeExtent capture{};
		REQUIRE(owner.ReadbackRGBA8(layers, capture, error)); REQUIRE(ForegroundPixels(layers) > 5000);
		SaveCapture(layers, capture, "layers.png");
		std::reverse(controls.begin(), controls.end()); const auto reverse = BuildUiScene(pack.Value(), extent, stamp, controls); REQUIRE(reverse);
		REQUIRE(resources.Replace(reverse.Value())); REQUIRE(frontend.Present(error));
		std::vector<uint8_t> reversed; REQUIRE(owner.ReadbackRGBA8(reversed, capture, error));
		const bool same_occlusion = reversed == layers; CHECK(same_occlusion);
		std::vector<UiControl> isolated{{20, "button", {UiAnchor::Centre, 0, 0, 400, 160, 0, 24}}};
		const auto button = BuildUiScene(pack.Value(), extent, stamp, isolated); REQUIRE(button);
		REQUIRE(resources.Replace(button.Value())); REQUIRE(frontend.SetCamera(NativeCamera(button.Value()), error));
		REQUIRE(frontend.Present(error)); std::vector<uint8_t> front; REQUIRE(owner.ReadbackRGBA8(front, capture, error));
		SaveCapture(front, capture, "front.png");
		auto side_camera = NativeCamera(button.Value()); const float distance = side_camera.position[2];
		side_camera.position[0] += distance; side_camera.position[2] = 12; side_camera.target[2] = 12;
		REQUIRE(frontend.SetCamera(side_camera, error)); REQUIRE(frontend.Present(error));
		std::vector<uint8_t> side; REQUIRE(owner.ReadbackRGBA8(side, capture, error)); SaveCapture(side, capture, "side.png");
		const size_t front_area = ForegroundPixels(front), side_area = ForegroundPixels(side);
		INFO("actual front pixels=" << front_area << " side pixels=" << side_area);
		CHECK(front_area > 5000); CHECK(side_area > 100); CHECK(side_area < front_area / 4);
		auto stale = side_camera; ++stale.generation; CHECK_FALSE(frontend.SetCamera(stale, error));
		REQUIRE(frontend.Present(error));
		World3DRuntimeFrameWitness witness{}; REQUIRE(owner.GetLastPresentWitness(witness, error));
		CHECK(witness.engine == 1); CHECK(witness.native_windows == 1); CHECK(witness.upload_sequence == 0);
		CHECK(guard.CheckNoClassicWork()); CHECK(guard.Trace().native_presents >= 5);
		REQUIRE(resources.Clear()); CHECK(meshes.LiveCount() == 0); CHECK(materials.LiveCount() == 0); CHECK(objects.LiveCount() == 0);
		REQUIRE(frontend.Stop(error)); CHECK(driver->world3d_renderer_host.subviews.count == 0);
	}
}
#endif
