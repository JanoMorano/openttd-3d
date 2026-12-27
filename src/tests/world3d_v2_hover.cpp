/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/hover_presenter.h"
#include "../world3d/ui/camera.h"
#include "../world3d/ui/input.h"
#include "../world3d/math/screen_ray.h"
#include "../world3d/backend/null_backend.h"
#include <fstream>
using namespace World3D;
using namespace World3D::UI;
namespace {
Picking::PickResult HoverHit(uint64_t generation = 7) { return {{RenderObjectCategory::Object, 42, generation}, Picking::PickLayer::Structure, 1, {2, 1, 2}, {0, 1, 0}, {2, 2}}; }
}
TEST_CASE("W39-003 tooltip appears at 250ms never249 and same root motion does not restart it")
{
	HoverPresenter hover; CHECK_FALSE(hover.TooltipReady(10000)); hover.Observe(HoverHit(), 1000);
	REQUIRE(hover.Current()); CHECK_FALSE(hover.TooltipReady(1249)); CHECK(hover.TooltipReady(1250));
	auto moved = HoverHit(); moved.point.x = 2.25f; moved.subobject = 3; hover.Observe(moved, 1260);
	CHECK(hover.TooltipReady(1260)); CHECK(hover.Current()->point.x == 2.25f);
	hover.Observe(HoverHit(8), 1270); CHECK_FALSE(hover.TooltipReady(1519)); CHECK(hover.TooltipReady(1520));
	hover.Observe({}, 1600); CHECK_FALSE(hover.Current()); CHECK_FALSE(hover.TooltipReady(10000));
}
TEST_CASE("W39-003 tint toggle retains logical identity and tooltip but invalid targets clear")
{
	HoverPresenter hover; hover.Observe(HoverHit(), 0); const auto tint = hover.Tint(); REQUIRE(tint);
	CHECK(tint->target == HoverHit().key); CHECK(tint->tint == std::array<float, 3>{1.f, .75f, .2f});
	const auto blocked = hover.Tint(false); REQUIRE(blocked); CHECK(blocked->tint == std::array<float, 3>{1.f, .1f, .1f});
	hover.SetTintEnabled(false); CHECK_FALSE(hover.Tint()); REQUIRE(hover.Current()); CHECK(hover.TooltipReady(250));
	hover.SetTintEnabled(true); CHECK(hover.Tint()); hover.Reset(); CHECK_FALSE(hover.Current()); CHECK_FALSE(hover.Tint());
	auto invalid = HoverHit(); invalid.key.generation = 0; hover.Observe(invalid, 1000); CHECK_FALSE(hover.Current());
}
TEST_CASE("W39-003 a clock rollback restarts the delay instead of underflowing")
{
	HoverPresenter hover; hover.Observe(HoverHit(), 1000); hover.Observe(HoverHit(), 900);
	CHECK_FALSE(hover.TooltipReady(899)); CHECK_FALSE(hover.TooltipReady(1149)); CHECK(hover.TooltipReady(1150));
}

namespace {
class HudObjects final : public Backend::IObjectStorage {
public:
	std::vector<Backend::ObjectDescriptor> submitted;
	Backend::Result<uint64_t> CreateNativeObject(uint64_t, uint64_t, const Backend::ObjectDescriptor &d) override { this->submitted.push_back(d); return this->submitted.size(); }
	Backend::Status UpdateNativeObject(uint64_t, const Backend::ObjectDescriptor &) override { return Backend::Status::Ok(); }
	Backend::Status DestroyNativeObject(uint64_t) override { return Backend::Status::Ok(); }
};
TextRun HudText() {
	TextRun run{"L", 5, 6, {}}; GlyphCoverage glyph; glyph.glyph_id = 77; glyph.advance = 5;
	glyph.width = 3; glyph.height = 2; glyph.alpha = {255, 255, 0, 0, 255, 0}; run.glyphs.push_back(glyph); return run;
}
}
TEST_CASE("W39-003 native HUD camera admits only its exact current surface and projection")
{
	for (unsigned scale : {1, 2}) {
		const Backend::SurfaceExtent extent{800, 600, 800 * scale, 600 * scale};
		const auto camera = BuildFixedUiCamera(extent, 7); REQUIRE(camera);
		CHECK(AdmitFixedUiCamera(camera->frame, extent, 7)); CHECK_FALSE(AdmitFixedUiCamera(camera->frame, extent, 8));
		auto bad = camera->frame; bad.matrices.projection.values[0] *= 2; CHECK_FALSE(AdmitFixedUiCamera(bad, extent, 7));
		bad = camera->frame; bad.extent.drawable_width += 1; CHECK_FALSE(AdmitFixedUiCamera(bad, extent, 7));
		const auto ray = ScreenPointToRay(camera->frame.matrices, extent.drawable_width, extent.drawable_height, 0, 0); REQUIRE(ray);
		const auto t = -ray->origin.z / ray->direction.z;
		CHECK(ray->origin.x + t * ray->direction.x == Approx(.5 / scale).margin(.001));
	}
	CHECK_FALSE(BuildFixedUiCamera({}, 7)); CHECK_FALSE(BuildFixedUiCamera({800, 600, 800, 600}, 0));
}
TEST_CASE("W39-003 real voxel HUD blocks controls but not decorative tooltip and emits the UI draw layer")
{
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream file(root / "build/v2/W36-004/menu.pack.json"); REQUIRE(file.good());
	const std::string bytes{std::istreambuf_iterator<char>(file), {}}; const auto pack = ReadUiVoxelPack(bytes); REQUIRE(pack);
	const Backend::SurfaceExtent extent{800, 600, 800, 600}; const Frontend::SceneStamp stamp{7, 11, 9};
	const auto built = BuildWorldHud(pack.Value(), extent, stamp, HudText(), HudText()); REQUIRE(built);
	const auto &scene = built.Value(); CHECK(scene.world_hud); CHECK(AdmitFixedUiCamera(scene.camera, extent, 7));
	for (const auto &mesh : scene.meshes) { CHECK(Scene::ValidateMeshDescriptor(mesh.descriptor)); CHECK(mesh.descriptor.bounds.max.z > mesh.descriptor.bounds.min.z); }
	UiInputRouter router; router.Present(std::make_shared<const UiScene>(scene));
	const UiInputEvent down{UiEventKind::Down, {50, 32}, UiButton::Left};
	CHECK(router.Route(down, stamp).consumed); auto up = down; up.kind = UiEventKind::Up;
	const auto click = router.Route(up, stamp); REQUIRE(click.action); CHECK(click.action->target == HoverToggleControl); CHECK_FALSE(click.world);
	CHECK(router.Route({UiEventKind::Move, {100, 560}}, stamp).world); // Tooltip is decorative, not an input trap.
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize(extent));
	Backend::LifecycleGuard lifecycle; lifecycle.Completed(Backend::LifecycleCall::Initialize); Backend::RenderThreadGuard thread; thread.Claim();
	HudObjects storage; Backend::ObjectResources objects(lifecycle, thread, *backend.Meshes(), *backend.Materials(), &storage);
	UiSceneResources resources(*backend.Meshes(), *backend.Materials(), objects, *backend.Fence()); REQUIRE(resources.Replace(scene));
	REQUIRE_FALSE(storage.submitted.empty()); for (const auto &d : storage.submitted) CHECK(d.layer == Scene::RenderLayer::Selection);
	REQUIRE(resources.Clear()); CHECK(objects.LiveCount() == 0);
}

TEST_CASE("W39-005 long facility information scrolls owned rows without a world input hole")
{
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream file(root / "build/v2/W36-004/menu.pack.json"); REQUIRE(file.good());
	const std::string bytes{std::istreambuf_iterator<char>(file), {}}; const auto pack = ReadUiVoxelPack(bytes); REQUIRE(pack);
	InfoPanelText text{HudText(), HudText(), std::vector<TextRun>(64, HudText())};
	for (size_t offset : {size_t(0), size_t(48), size_t(63)}) {
		auto built = BuildWorldHud(pack.Value(), {800, 600, 800, 600}, {7, 11, 9}, HudText()); REQUIRE(built);
		REQUIRE(AppendInfoPanel(built.Value(), pack.Value(), text, 1, offset));
		UiInputRouter router; router.Present(std::make_shared<const UiScene>(built.Value()));
		CHECK(router.Route({UiEventKind::Scroll, {600, 110}}, {7, 11, 9}).consumed);
		const auto labels = std::count_if(built.Value().elements.begin(), built.Value().elements.end(), [](auto &e) { return e.id >= 8120 && e.id < 8130; });
		CHECK(labels == std::min<size_t>(10, 64-offset));
		CHECK_FALSE(AppendInfoPanel(built.Value(), pack.Value(), text, 1, offset));
	}
}

TEST_CASE("W39 review minimum window keeps scaled information rows valid and reachable")
{
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream file(root / "build/v2/W36-004/menu.pack.json"); REQUIRE(file.good());
	const std::string bytes{std::istreambuf_iterator<char>(file), {}}; const auto pack = ReadUiVoxelPack(bytes); REQUIRE(pack);
	for (unsigned scale : {1, 2}) for (unsigned backing : {1, 2}) {
		const Backend::SurfaceExtent extent{640, 400, 640 * backing, 400 * backing};
		const InfoPanelText text{HudText(), HudText(), std::vector<TextRun>(64, HudText())};
		auto scene = BuildWorldHud(pack.Value(), extent, {7, 11, 9}, HudText(), {}, scale); REQUIRE(scene);
		REQUIRE(AppendInfoPanel(scene.Value(), pack.Value(), text, scale));
		for (const auto &element : scene.Value().elements) {
			CHECK(element.logical_bounds.width > 0); CHECK(element.logical_bounds.height > 0);
			CHECK(element.logical_bounds.y + element.logical_bounds.height <= 400);
		}
		const auto rows = std::count_if(scene.Value().elements.begin(), scene.Value().elements.end(), [](auto &e) { return e.id >= 8120 && e.id < 8130; });
		CHECK(rows > 0); CHECK(rows <= 10);
		CHECK(rows == InfoPageRows(extent, scale));
	}
}

TEST_CASE("W39 review capture chooses menu progress returned-menu or actual presented world camera")
{
	UiScene scene; scene.view = {{400, 300, 724}, {400, 300, 0}};
	const UiView world{{25, 40, 15}, {32, 0, 32}};
	for (int phase : {0, 1, 2}) { // Menu, progress, returned menu all use actual UI-scene camera.
		CAPTURE(phase);
		for (auto old_world : {std::optional<UiView>{}, std::optional<UiView>{world}}) {
			const auto selected = CaptureSceneView(scene, old_world); REQUIRE(selected);
			CHECK(selected->position.x == scene.view.position.x); CHECK(selected->position.z == scene.view.position.z);
		}
	}
	scene.world_hud = true; CHECK_FALSE(CaptureSceneView(scene, {}));
	const auto selected = CaptureSceneView(scene, world); REQUIRE(selected); CHECK(selected->position.z == world.position.z);
}
