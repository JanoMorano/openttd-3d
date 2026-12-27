/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/world_input.h"
#include "../world3d/frontend/world_presenter.h"
#include "../world3d/backend/null_backend.h"
#include <thread>
#include <fstream>

using namespace World3D;
using namespace World3D::Frontend;
namespace {
constexpr SceneStamp STAMP{7, 11, 9};
constexpr RenderObjectKey FRONT{RenderObjectCategory::Object, 42, 6};
constexpr Ray3 DOWN{{0, 8, 0}, {0, -1, 0}};

UI::UiInputResult WorldPointer()
{
	UI::UiInputResult result;
	result.consumed = false;
	result.world = UI::UiInputEvent{UI::UiEventKind::Down, {700, 500}, UI::UiButton::Left};
	return result;
}
std::vector<PresentedPickTriangle> Quad(float height, RenderObjectKey key, bool visible = true, float radius = 32)
{
	return {
		{{Vec3{-radius, height, -radius}, {-radius, height, radius}, {radius, height, radius}}, key, Picking::PickLayer::Structure, {12, 13}, 2, visible},
		{{Vec3{-radius, height, -radius}, {radius, height, radius}, {radius, height, -radius}}, key, Picking::PickLayer::Structure, {12, 13}, 3, visible}};
}
std::shared_ptr<const UI::UiScene> Panel(unsigned scale, bool modal = false)
{
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream file(root / "build/v2/W36-004/menu.pack.json"); REQUIRE(file.good());
	const std::string bytes{std::istreambuf_iterator<char>(file), {}};
	const auto pack = UI::ReadUiVoxelPack(bytes); REQUIRE(pack);
	const std::vector<UI::UiControl> controls{
		{1, "panel", {UI::UiAnchor::TopLeft, 30, 30, 400, 340}, true, false, modal, UI::UiControlKind::Panel},
		{2, "button", {UI::UiAnchor::TopLeft, 80, 80, 200, 50, 16}, false}};
	const auto scene = UI::BuildUiScene(pack.Value(), {800, 600, 800 * scale, 600 * scale}, STAMP, controls);
	REQUIRE(scene); return std::make_shared<const UI::UiScene>(scene.Value());
}
}

TEST_CASE("W39-001 nearest exact presented facet wins at four yaws and three pitches")
{
	auto facets = Quad(0, {RenderObjectCategory::Tile, 51, 9});
	const auto front = Quad(2, FRONT, true, 2), hidden = Quad(3, {RenderObjectCategory::Object, 1, 99}, false);
	facets.insert(facets.end(), hidden.begin(), hidden.end());
	facets.insert(facets.end(), front.begin(), front.end());
	WorldInput input; REQUIRE(input.Present(STAMP, facets));
	for (float yaw : {0, 90, 180, 270}) for (float pitch : {20, 55, 85}) {
		CAPTURE(yaw, pitch);
		CameraState state; state.target = {0, 2, 0}; state.yaw = yaw; state.pitch = pitch; state.distance = 16;
		const auto camera = BuildCameraMatrices(state, {{{-32, 0, -32}, {32, 8, 32}}, 801.f / 601}); REQUIRE(camera);
		const auto ray = ScreenPointToRay(*camera, 801, 601, 400, 300); REQUIRE(ray);
		const auto hit = input.PickPresented(*ray, WorldPointer(), STAMP); REQUIRE(hit);
		CHECK(hit->key == FRONT); CHECK(hit->tile == Picking::PickTile{12, 13});
		CHECK(hit->point.y == Approx(2)); CHECK(hit->normal.y == Approx(1));
		CHECK(hit->distance == Approx(15.95).margin(.0001));
	}
	std::reverse(facets.begin(), facets.end()); REQUIRE(input.Present(STAMP, facets));
	const auto hit = input.PickPresented(DOWN, WorldPointer(), STAMP); REQUIRE(hit);
	CHECK(hit->key == FRONT); CHECK(hit->subobject == 2); CHECK(hit->distance == 6);
}

TEST_CASE("W39-001 facet ownership and holes are not replaced by bounding boxes")
{
	auto facets = Quad(2, FRONT, true, 2); facets.resize(1);
	const RenderObjectKey ground{RenderObjectCategory::Tile, 71, 9};
	const auto behind = Quad(0, ground); facets.insert(facets.end(), behind.begin(), behind.end());
	WorldInput input; REQUIRE(input.Present(STAMP, facets));
	const auto exposed = input.PickPresented({{1, 8, -1}, {0, -1, 0}}, WorldPointer(), STAMP); REQUIRE(exposed);
	CHECK(exposed->key == ground); CHECK(exposed->distance == 8);
	const auto solid = input.PickPresented({{-1, 8, 1}, {0, -1, 0}}, WorldPointer(), STAMP); REQUIRE(solid);
	CHECK(solid->key == FRONT); CHECK(solid->subobject == 2);
	CHECK_FALSE(input.PickPresented({{0, -1, 0}, {0, 1, 0}}, WorldPointer(), STAMP)); // Back faces only.
	CHECK_FALSE(input.PickPresented({{40, 8, 0}, {0, -1, 0}}, WorldPointer(), STAMP));
}

TEST_CASE("W39-001 presented geometry is owned and stale stamps or reset cannot hit")
{
	WorldInput input; CHECK_FALSE(input.PickPresented(DOWN, WorldPointer(), STAMP));
	auto facets = Quad(2, FRONT); REQUIRE(input.Present(STAMP, facets));
	for (auto &facet : facets) { facet.key.generation = 88; for (auto &p : facet.positions) p.y = 7; }
	facets.clear(); facets.shrink_to_fit();
	const auto hit = input.PickPresented(DOWN, WorldPointer(), STAMP); REQUIRE(hit);
	CHECK(hit->key == FRONT); CHECK(hit->distance == 6);
	for (SceneStamp stale : {SceneStamp{8, 11, 9}, {7, 12, 9}, {7, 11, 10}, {}})
		CHECK_FALSE(input.PickPresented(DOWN, WorldPointer(), stale));
	input.Reset(); CHECK_FALSE(input.PickPresented(DOWN, WorldPointer(), STAMP));
	REQUIRE(input.Present({8, 1, 10}, Quad(0, {RenderObjectCategory::Tile, 4, 1})));
	CHECK_FALSE(input.PickPresented(DOWN, WorldPointer(), STAMP));
	const auto next = input.PickPresented(DOWN, WorldPointer(), {8, 1, 10}); REQUIRE(next);
	CHECK(next->key == RenderObjectKey{RenderObjectCategory::Tile, 4, 1});
}

TEST_CASE("W39-001 depth ties use one global nearest window independent of facet order")
{
	auto facets = Quad(2, {RenderObjectCategory::Tile, 70, 9});
	for (auto &facet : facets) facet.layer = Picking::PickLayer::Terrain;
	auto device = Quad(1.9999925f, {RenderObjectCategory::Object, 2, 9});
	for (auto &facet : device) facet.layer = Picking::PickLayer::Device;
	auto farther = Quad(1.999985f, {RenderObjectCategory::Object, 1, 9});
	for (auto &facet : farther) facet.layer = Picking::PickLayer::Gizmo;
	facets.insert(facets.end(), device.begin(), device.end()); facets.insert(facets.end(), farther.begin(), farther.end());
	for (unsigned order = 0; order < facets.size(); ++order) {
		WorldInput input; REQUIRE(input.Present(STAMP, facets));
		const auto hit = input.PickPresented(DOWN, WorldPointer(), STAMP); REQUIRE(hit);
		CHECK(hit->key == RenderObjectKey{RenderObjectCategory::Object, 2, 9});
		std::rotate(facets.begin(), facets.begin() + 1, facets.end());
	}
}

TEST_CASE("W39-001 UI consumed cancelled action and nonpointer results cannot select")
{
	WorldInput input; REQUIRE(input.Present(STAMP, Quad(2, FRONT)));
	CHECK_FALSE(input.PickPresented(DOWN, {}, STAMP));
	auto route = WorldPointer(); route.consumed = true; CHECK_FALSE(input.PickPresented(DOWN, route, STAMP));
	route = WorldPointer(); route.cancel_world = true; CHECK_FALSE(input.PickPresented(DOWN, route, STAMP));
	route = WorldPointer(); route.action = UI::UiAction{UI::UiActionKind::Activate, 2}; CHECK_FALSE(input.PickPresented(DOWN, route, STAMP));
	route = WorldPointer(); route.world.reset(); CHECK_FALSE(input.PickPresented(DOWN, route, STAMP));
	route = WorldPointer(); route.world->point.x = NAN; CHECK_FALSE(input.PickPresented(DOWN, route, STAMP));
	for (const auto kind : {UI::UiEventKind::Scroll, UI::UiEventKind::KeyDown, UI::UiEventKind::KeyUp,
		UI::UiEventKind::Text, UI::UiEventKind::FocusLost, UI::UiEventKind::FocusGained}) {
		route = WorldPointer(); route.world->kind = kind; CHECK_FALSE(input.PickPresented(DOWN, route, STAMP));
	}
	for (auto button : {UI::UiButton::None, UI::UiButton::Middle, UI::UiButton::Right}) {
		route = WorldPointer(); route.world->button = button; CHECK_FALSE(input.PickPresented(DOWN, route, STAMP));
	}
	for (auto kind : {UI::UiEventKind::Move, UI::UiEventKind::Down, UI::UiEventKind::Up}) {
		route = WorldPointer(); route.world->kind = kind; CHECK(input.PickPresented(DOWN, route, STAMP));
	}
}

TEST_CASE("W39-001 actual voxel UI routing blocks panels disabled buttons modals and focus loss")
{
	WorldInput input; REQUIRE(input.Present(STAMP, Quad(2, FRONT)));
	for (unsigned scale : {1, 2}) {
		UI::UiInputRouter router; router.Present(Panel(scale));
		for (auto point : {Backend::LogicalPoint{160, 100}, {320, 180}}) {
			const auto route = router.Route({UI::UiEventKind::Down, point, UI::UiButton::Left}, STAMP);
			CHECK(route.consumed); CHECK_FALSE(input.PickPresented(DOWN, route, STAMP));
		}
		const UI::UiInputEvent click{UI::UiEventKind::Down, {700, 500}, UI::UiButton::Left};
		CHECK(input.PickPresented(DOWN, router.Route(click, STAMP), STAMP));
		router.Route({UI::UiEventKind::FocusLost}, STAMP);
		CHECK_FALSE(input.PickPresented(DOWN, router.Route(click, STAMP), STAMP));
		router.Present(Panel(scale, true)); router.Route({UI::UiEventKind::FocusGained}, STAMP);
		CHECK_FALSE(input.PickPresented(DOWN, router.Route(click, STAMP), STAMP));
	}
}

TEST_CASE("W39-001 invalid replacement fails closed and invalid rays cannot hit")
{
	WorldInput input;
	for (unsigned error = 0; error < 7; ++error) {
		REQUIRE(input.Present(STAMP, Quad(2, FRONT))); auto facets = Quad(2, FRONT); auto stamp = STAMP;
		switch (error) {
			case 0: facets[0].key.generation = 0; break;
			case 1: facets[0].positions[0].x = INFINITY; break;
			case 2: facets[0].positions[1] = facets[0].positions[0]; break;
			case 3: facets[0].layer = static_cast<Picking::PickLayer>(255); break;
			case 4: stamp.surface_generation = 0; break;
			case 5: stamp.scene_revision = 0; break;
			case 6: stamp.world_epoch = 0; break;
		}
		CHECK_FALSE(input.Present(stamp, facets)); CHECK_FALSE(input.PickPresented(DOWN, WorldPointer(), STAMP));
	}
	REQUIRE(input.Present(STAMP, Quad(2, FRONT)));
	for (const Ray3 bad : {Ray3{{NAN, 8, 0}, {0, -1, 0}}, {{0, 8, 0}, {0, 0, 0}}, {{0, 8, 0}, {0, -2, 0}}})
		CHECK_FALSE(input.PickPresented(bad, WorldPointer(), STAMP));
	CHECK(input.PickPresented({{0, 4098, 0}, {0, -1, 0}}, WorldPointer(), STAMP));
	CHECK_FALSE(input.PickPresented({{0, 4099, 0}, {0, -1, 0}}, WorldPointer(), STAMP));
	REQUIRE(input.Present(STAMP, {})); CHECK_FALSE(input.PickPresented(DOWN, WorldPointer(), STAMP));
	REQUIRE(input.Present(STAMP, Quad(2, FRONT, false))); CHECK_FALSE(input.PickPresented(DOWN, WorldPointer(), STAMP));
}

TEST_CASE("W39-001 frame picking derives actual backing pixels and clips to the presented camera")
{
	for (unsigned scale : {1, 2}) {
		const CameraDomain domain{{{-32, 0, -32}, {32, 8, 32}}, 801.f / 601};
		CameraState state; state.target = {0, 2, 0}; state.distance = 16;
		const auto matrix = BuildCameraMatrices(state, domain); REQUIRE(matrix);
		CameraFrame camera{*matrix, {801, 601, 801 * scale, 601 * scale}, STAMP.surface_generation};
		auto geometry = std::make_shared<const std::vector<PresentedPickTriangle>>(Quad(2, FRONT));
		WorldInput input; REQUIRE(input.PresentFrame(STAMP, camera, geometry));
		auto route = WorldPointer(); route.world->point = {400, 300};
		const auto hit = input.PickPresented(route, STAMP); REQUIRE(hit); CHECK(hit->key == FRONT);
		for (const auto point : {Backend::LogicalPoint{-1, 300}, {801, 300}, {400, 601}, {NAN, 300}}) {
			route.world->point = point; CHECK_FALSE(input.PickPresented(route, STAMP));
		}
		route.world->point = {400, 300};
		// A deliberately shortened valid projection clips the otherwise intersected surface.
		const float near = .05f, far = 8;
		camera.matrices.projection.values[10] = far / (near - far);
		camera.matrices.projection.values[14] = far * near / (near - far);
		REQUIRE(input.PresentFrame(STAMP, camera, geometry)); CHECK_FALSE(input.PickPresented(route, STAMP));
		camera.surface_generation = 88; CHECK_FALSE(input.PresentFrame(STAMP, camera, geometry));
		CHECK_FALSE(input.PickPresented(route, STAMP));
	}
}

namespace {
class PickSource final : public Snapshot::WorldSource {
public:
	uint32_t Width() const override { return 64; }
	uint32_t Height() const override { return 64; }
	uint64_t Revision() const override { return 1; }
	Snapshot::EntitySnapshot ReadEntities() const override { return {}; }
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress key) const override {
		Snapshot::ChunkSnapshot out; const auto bounds = Landscape::BuildChunkBounds(key, 64, 64);
		for (int64_t y = std::max<int64_t>(0, bounds->apron.y0); y < std::min<int64_t>(64, bounds->apron.y1); ++y)
			for (int64_t x = std::max<int64_t>(0, bounds->apron.x0); x < std::min<int64_t>(64, bounds->apron.x1); ++x) {
				Snapshot::TerrainRecord tile{{RenderObjectCategory::Tile, uint32_t(y * 64 + x), 17}, uint32_t(x), uint32_t(y)};
				tile.tile_class = Snapshot::TileClass::Clear; tile.ground = Snapshot::GroundClass::Grass; tile.density = 3;
				out.terrain.push_back(tile); out.infrastructure.push_back({tile.key, tile.x, tile.y}); out.devices.push_back({tile.key, tile.x, tile.y});
			}
		return out;
	}
};
}
TEST_CASE("W39-001 world picker consumes displayed upload faces not an unpresented snapshot")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({640, 640, 640, 640}));
	WorldPresenter presenter(backend); CHECK_FALSE(presenter.PickGeometry());
	PickSource source; Snapshot::SnapshotBuilder builder; GeneratedWorld world{1, 1, builder.BuildAfterTick(source, {}, {}, {}, 9)};
	const CameraDomain domain{{{0, 0, 0}, {64, 0, 64}}, 1}; auto state = InitialCameraState(domain); REQUIRE(state);
	state->distance = 100; const auto matrices = BuildCameraMatrices(*state, domain); REQUIRE(matrices);
	const CameraFrame camera{*matrices, {640, 640, 640, 640}, 7};
	const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(30);
	for (;;) {
		REQUIRE(presenter.Present(world, camera)); const auto stats = presenter.Statistics();
		if (stats.ready_batches && stats.ready_batches == stats.render_batches && !stats.pending_jobs) break;
		REQUIRE(std::chrono::steady_clock::now() < until); std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	const auto facets = presenter.PickGeometry(); REQUIRE(facets); CHECK_FALSE(facets->empty());
	CHECK(presenter.PickGeometry() == facets); // Same displayed resources keep the immutable index input.
	WorldInput input; REQUIRE(input.Present(STAMP, *facets));
	const auto hit = input.PickPresented({{32.5f, 8, 32.5f}, {0, -1, 0}}, WorldPointer(), STAMP); REQUIRE(hit);
	CHECK(hit->key == RenderObjectKey{RenderObjectCategory::Tile, 2080, 17}); CHECK(hit->tile == Picking::PickTile{32, 32});
	REQUIRE(presenter.Clear()); CHECK_FALSE(presenter.PickGeometry());
}

TEST_CASE("W39-001 queued frames cannot pick before a matching successful presentation acknowledgement")
{
	CameraState state; state.target = {0, 2, 0}; state.distance = 16;
	const auto matrix = BuildCameraMatrices(state, {{{-32, 0, -32}, {32, 8, 32}}, 801.f / 601}); REQUIRE(matrix);
	const CameraFrame frame{*matrix, {801, 601, 801, 601}, 7};
	const auto geometry = std::make_shared<const std::vector<PresentedPickTriangle>>(Quad(2, FRONT));
	WorldInput input; auto route = WorldPointer(); route.world->point = {400, 300};
	input.QueueFrame(STAMP, frame, geometry); CHECK_FALSE(input.PickPresented(route, STAMP));
	CHECK_FALSE(input.CommitPresented({7, 12, 9})); CHECK_FALSE(input.PickPresented(route, STAMP));
	REQUIRE(input.CommitPresented(STAMP)); CHECK(input.PickPresented(route, STAMP));
	const SceneStamp next{7, 12, 9}; input.QueueFrame(next, frame, geometry);
	CHECK_FALSE(input.PickPresented(route, STAMP)); CHECK_FALSE(input.PickPresented(route, next));
	REQUIRE(input.CommitPresented(next)); CHECK(input.PickPresented(route, next));
	input.QueueFrame({7, 13, 9}, frame, geometry); input.Reset();
	CHECK_FALSE(input.CommitPresented({7, 13, 9})); CHECK_FALSE(input.PickPresented(route, next));
}

TEST_CASE("W39-001 a retained ray cannot select after a camera-only presentation")
{
	CameraState state; state.target = {0, 2, 0}; state.distance = 16;
	const CameraDomain domain{{{-32, 0, -32}, {32, 8, 32}}, 801.f / 601};
	const auto first = BuildCameraMatrices(state, domain); REQUIRE(first);
	const auto ray = ScreenPointToRay(*first, 801, 601, 400, 300); REQUIRE(ray);
	const auto geometry = std::make_shared<const std::vector<PresentedPickTriangle>>(Quad(2, FRONT));
	WorldInput input; auto route = WorldPointer(); route.world->point = {400, 300};
	REQUIRE(input.PresentFrame(STAMP, {*first, {801, 601, 801, 601}, 7}, geometry));
	REQUIRE(input.PickPresented(*ray, route, STAMP));
	state.yaw += 90; const auto second = BuildCameraMatrices(state, domain); REQUIRE(second);
	REQUIRE(input.PresentFrame(STAMP, {*second, {801, 601, 801, 601}, 7}, geometry));
	CHECK_FALSE(input.PickPresented(*ray, route, STAMP));
	CHECK(input.PickPresented(route, STAMP));
}
