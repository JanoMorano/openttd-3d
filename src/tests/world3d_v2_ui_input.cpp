/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/input.h"
#include "../world3d/frontend/placement.h"
#include <fstream>
using namespace World3D;
using namespace World3D::UI;
namespace {
constexpr Frontend::SceneStamp STAMP{7, 11, 1};
std::shared_ptr<UiScene> MakeScene(unsigned scale = 1, bool modal = false)
{
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream file(root / "build/v2/W36-004/menu.pack.json"); REQUIRE(file.good());
	const std::string bytes{std::istreambuf_iterator<char>(file), {}};
	const auto pack = ReadUiVoxelPack(bytes); REQUIRE(pack);
	std::vector<UiControl> controls{
		{1, "panel", {UiAnchor::TopLeft, 30, 30, 400, 340}, true, false, false, UiControlKind::Panel},
		{2, "button", {UiAnchor::TopLeft, 80, 80, 200, 50, 16}, true, true},
		{3, "button", {UiAnchor::TopLeft, 80, 160, 200, 50, 16}, false},
		{4, "button", {UiAnchor::TopLeft, 80, 240, 200, 50, 16}, true, false, false, UiControlKind::TextField},
		{5, "slider_rail", {UiAnchor::TopLeft, 80, 310, 200, 20, 16}, true, false, false, UiControlKind::Slider}};
	if (modal) {
		controls.push_back({10, "panel", {UiAnchor::TopLeft, 60, 60, 300, 250, 40}, true, false, true, UiControlKind::Panel});
		controls.push_back({11, "button", {UiAnchor::TopLeft, 80, 80, 200, 50, 60}, true, true, false, UiControlKind::Button, 10});
	}
	const auto built = BuildUiScene(pack.Value(), {800, 600, 800 * scale, 600 * scale}, STAMP, controls); REQUIRE(built);
	return std::make_shared<UiScene>(built.Value());
}
UiInputResult Click(UiInputRouter &router, double x, double y)
{
	const UiInputEvent down{UiEventKind::Down, {x, y}, UiButton::Left};
	const auto first = router.Route(down, STAMP); CHECK(first.consumed); CHECK_FALSE(first.world); CHECK_FALSE(first.action);
	auto up = down; up.kind = UiEventKind::Up; return router.Route(up, STAMP);
}
UiInputEvent Key(UiKey key, bool shift = false)
{
	UiInputEvent event{UiEventKind::KeyDown}; event.key = key; event.native_key = uint32_t(key); event.shift = shift; return event;
}
void OnlyAction(const UiInputResult &result, UiActionKind kind, uint32_t target)
{
	CHECK(result.consumed); CHECK_FALSE(result.world); REQUIRE(result.action); CHECK(result.action->kind == kind); CHECK(result.action->target == target);
}
}
TEST_CASE("W36-004 nearest presented 3D bounds occlude world at both pixel scales")
{
	for (unsigned scale : {1, 2}) {
		auto scene = MakeScene(scale); UiInputRouter router; router.Present(scene);
		OnlyAction(Click(router, 160, 100), UiActionKind::Activate, 2);
		CHECK_FALSE(router.Route({UiEventKind::Up, {160, 100}, UiButton::Left}, STAMP).action);
		CHECK_FALSE(Click(router, 160, 180).action); // Disabled front control, never panel/world.
		CHECK_FALSE(Click(router, 320, 180).action); // Panel only.
		const auto world = router.Route({UiEventKind::Down, {700, 500}, UiButton::Left}, STAMP);
		CHECK_FALSE(world.consumed); REQUIRE(world.world); CHECK_FALSE(world.action);
		REQUIRE(router.Route({UiEventKind::Up, {700, 500}, UiButton::Left}, STAMP).world);
		// Wrong logical rectangle must not override the actual presented bounds.
		scene = std::make_shared<UiScene>(*scene); scene->elements[1].logical_bounds = {500, 400, 10, 10};
		router.Present(scene); OnlyAction(Click(router, 160, 100), UiActionKind::Activate, 2);
		// A nearer disabled control still covers an enabled control behind it.
		scene = std::make_shared<UiScene>(*scene); scene->elements[2].world_bounds = scene->elements[1].world_bounds;
		scene->elements[2].world_bounds.min.z += 10; scene->elements[2].world_bounds.max.z += 10;
		router.Present(scene); CHECK_FALSE(Click(router, 160, 100).action);
		scene = std::make_shared<UiScene>(*scene); scene->elements[2].kind = UiControlKind::Decoration;
		router.Present(scene); OnlyAction(Click(router, 160, 100), UiActionKind::Activate, 2);
	}
}
TEST_CASE("W40-009 captured release reports HUD occlusion without swallowing navigation release")
{
	for(unsigned scale:{1,2}) for(bool move:{false,true}) for(auto button:{UiButton::Left,UiButton::Middle,UiButton::Right}) {
		UiInputRouter router; router.Present(MakeScene(scale));
		const auto down=router.Route({UiEventKind::Down,{700,500},button},STAMP); REQUIRE(down.world);
		Frontend::PlacementGesture drag; const Frontend::PlacementTool tool{Frontend::LandscapeTool::Clear};
		const Frontend::PlacementContext context{1,0,64,64,true};
		const Picking::PickResult hit{{RenderObjectCategory::Tile,10,1},Picking::PickLayer::Terrain,1,{10,0,10},{0,1,0},{10,10}};
		if(button==UiButton::Left) REQUIRE(drag.Route(down,hit,tool,context).preview);
		if(move) { const auto over=router.Route({UiEventKind::Move,{160,100}},STAMP); REQUIRE(over.world); drag.Route(over,hit,tool,context); }
		const auto up=router.Route({UiEventKind::Up,{160,100},button},STAMP); REQUIRE(up.world);
		CHECK(router.Hovered()==2); CHECK_FALSE(up.action);
		const auto update=drag.Route(up,hit,tool,context); CHECK_FALSE(update.submission); CHECK_FALSE(drag.Captured());
	}
}
TEST_CASE("W36-004 top modal traps pointer and keyboard without double activation")
{
	UiInputRouter router; router.Present(MakeScene()); CHECK(router.Present(MakeScene(1, true)));
	CHECK(router.Focused() == 11); OnlyAction(Click(router, 160, 100), UiActionKind::Activate, 11);
	const auto outside = router.Route({UiEventKind::Down, {700, 500}, UiButton::Right}, STAMP);
	CHECK(outside.consumed); CHECK_FALSE(outside.world);
	const auto tab = Key(UiKey::Tab); router.Route(tab, STAMP); CHECK(router.Focused() == 11);
	auto enter = Key(UiKey::Enter); OnlyAction(router.Route(enter, STAMP), UiActionKind::Activate, 11);
	CHECK_FALSE(router.Route(enter, STAMP).action); enter.repeat = true; CHECK_FALSE(router.Route(enter, STAMP).action);
	enter.kind = UiEventKind::KeyUp; router.Route(enter, STAMP); enter.kind = UiEventKind::KeyDown; enter.repeat = false;
	OnlyAction(router.Route(enter, STAMP), UiActionKind::Activate, 11);
	OnlyAction(router.Route(Key(UiKey::Escape), STAMP), UiActionKind::Cancel, 10);
}
TEST_CASE("W36-004 tab text and slider remain typed UI actions")
{
	UiInputRouter router; router.Present(MakeScene()); CHECK(router.Focused() == 2);
	const auto tab = Key(UiKey::Tab); const auto changed = router.Route(tab, STAMP);
	CHECK(changed.cancel_world); CHECK(router.Focused() == 4);
	UiInputEvent text{UiEventKind::Text}; text.text = "Český seed 202512";
	const auto result = router.Route(text, STAMP); OnlyAction(result, UiActionKind::Text, 4); CHECK(result.action->text == text.text);
	OnlyAction(router.Route(Key(UiKey::Backspace), STAMP), UiActionKind::Edit, 4);
	CHECK_FALSE(router.Route(Key(UiKey::Other), STAMP).world);
	router.Route(Key(UiKey::Tab, true), STAMP); CHECK(router.Focused() == 2);
	const auto slide = router.Route({UiEventKind::Down, {180, 320}, UiButton::Left}, STAMP);
	OnlyAction(slide, UiActionKind::Adjust, 5); CHECK(slide.action->value == Approx(0.5).margin(0.06));
	const auto drag = router.Route({UiEventKind::Move, {700, 500}}, STAMP);
	OnlyAction(drag, UiActionKind::Adjust, 5); CHECK(drag.action->value == 1);
	CHECK_FALSE(router.Route({UiEventKind::Up, {900, 700}, UiButton::Left}, STAMP).world);
}
TEST_CASE("W36-004 stale focus loss and scene changes cannot leave held input")
{
	UiInputRouter router; auto scene = MakeScene(); router.Present(scene);
	router.Route({UiEventKind::Down, {160, 100}, UiButton::Left}, STAMP);
	auto stale = STAMP; --stale.scene_revision;
	CHECK_FALSE(router.Route({UiEventKind::Up, {160, 100}, UiButton::Left}, stale).action);
	auto newer = std::make_shared<UiScene>(*scene); ++newer->stamp.scene_revision; router.Present(newer);
	OnlyAction(router.Route({UiEventKind::Up, {160, 100}, UiButton::Left}, newer->stamp), UiActionKind::Activate, 2);
	router.Route(Key(UiKey::Enter), newer->stamp);
	router.Route({UiEventKind::Down, {160, 100}, UiButton::Left}, newer->stamp);
	CHECK(router.Route({UiEventKind::FocusLost}, stale).cancel_world);
	CHECK_FALSE(router.Route(Key(UiKey::Enter), newer->stamp).action);
	router.Route({UiEventKind::FocusGained}, newer->stamp);
	CHECK_FALSE(router.Route({UiEventKind::Up, {160, 100}, UiButton::Left}, newer->stamp).action);
	OnlyAction(router.Route(Key(UiKey::Enter), newer->stamp), UiActionKind::Activate, 2);
	newer = std::make_shared<UiScene>(*newer); ++newer->stamp.surface_generation;
	CHECK(router.Present(newer)); CHECK_FALSE(router.Route({UiEventKind::Up, {160, 100}, UiButton::Left}, newer->stamp).action);
	router.Reset(); CHECK(router.Focused() == 0); CHECK_FALSE(router.Route(Key(UiKey::Enter), newer->stamp).world);
}
TEST_CASE("W36-004 invalid points do not clamp into UI and world drags retain release")
{
	UiInputRouter router; router.Present(MakeScene());
	for (auto point : {Backend::LogicalPoint{-1, 100}, {800, 600}, {NAN, 100}, {INFINITY, 100}}) {
		const auto result = router.Route({UiEventKind::Down, point, UiButton::Left}, STAMP);
		CHECK_FALSE(result.action); CHECK_FALSE(result.world);
	}
	REQUIRE(router.Route({UiEventKind::Down, {700, 500}, UiButton::Middle}, STAMP).world);
	REQUIRE(router.Route({UiEventKind::Move, {160, 100}}, STAMP).world);
	REQUIRE(router.Route({UiEventKind::Up, {160, 100}, UiButton::Middle}, STAMP).world);
	CHECK_FALSE(router.Route({UiEventKind::Move, {160, 100}}, STAMP).world);
	auto menu = MakeScene(); menu->stamp.world_epoch = 0; router.Present(menu);
	CHECK_FALSE(router.Route({UiEventKind::Down, {700, 500}, UiButton::Middle}, menu->stamp).world);
}
TEST_CASE("W36-004 scope changes preserve Enter latch but cancel old world and invalid scenes")
{
	UiInputRouter router; router.Present(MakeScene());
	OnlyAction(router.Route(Key(UiKey::Enter), STAMP), UiActionKind::Activate, 2);
	router.Present(MakeScene(1, true)); CHECK_FALSE(router.Route(Key(UiKey::Enter), STAMP).action);
	auto released = Key(UiKey::Enter); released.kind = UiEventKind::KeyUp; router.Route(released, STAMP);
	OnlyAction(router.Route(Key(UiKey::Enter), STAMP), UiActionKind::Activate, 11);
	CHECK(router.Present(nullptr)); CHECK(router.Focused() == 0);
	CHECK_FALSE(router.Route({UiEventKind::Down, {160, 100}, UiButton::Left}, STAMP).action);
	CHECK_FALSE(router.Route({UiEventKind::Down, {700, 500}, UiButton::Left}, STAMP).world);
}
TEST_CASE("W36-004 both world buttons retain releases and new text focus cancels navigation")
{
	UiInputRouter router; router.Present(MakeScene());
	REQUIRE(router.Route({UiEventKind::Down, {700, 500}, UiButton::Middle}, STAMP).world);
	REQUIRE(router.Route({UiEventKind::Down, {700, 500}, UiButton::Right}, STAMP).world);
	REQUIRE(router.Route({UiEventKind::Up, {160, 100}, UiButton::Middle}, STAMP).world);
	CHECK(router.Route({UiEventKind::Up, {160, 100}, UiButton::Right}, STAMP).world);
	REQUIRE(router.Route({UiEventKind::Down, {700, 500}, UiButton::Middle}, STAMP).world);
	auto next = MakeScene(); ++next->stamp.scene_revision; next->elements[1].kind = UiControlKind::TextField;
	CHECK(router.Present(next));
	CHECK_FALSE(router.Route({UiEventKind::Move, {160, 100}}, next->stamp).world);
	CHECK_FALSE(router.Route(Key(UiKey::Other), next->stamp).world);
}
TEST_CASE("W36-004 hover survives redraw and follows new presented bounds without mouse motion")
{
	UiInputRouter router; router.Present(MakeScene());
	router.Route({UiEventKind::Move, {160, 100}}, STAMP); CHECK(router.Hovered() == 2);
	auto next = MakeScene(); ++next->stamp.scene_revision; router.Present(next); CHECK(router.Hovered() == 2);
	next = std::make_shared<UiScene>(*next); ++next->stamp.scene_revision;
	next->elements[1].world_bounds.min.x += 400; next->elements[1].world_bounds.max.x += 400;
	router.Present(next); CHECK(router.Hovered() == 1);
	router.Route({UiEventKind::FocusLost}, next->stamp); CHECK(router.Hovered() == 0);
}

#if defined(WORLD3D_V2_UI_INPUT_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/world3d_frontend.h"
#include "../video/cocoa/world3d_cocoa_view_adapter.h"
#include "../world3d/frontend/render_guard.h"
#include "../blitter/factory.hpp"
TEST_CASE("native W36-004 input admits only successfully presented current Metal scenes", "[.world3d-native]")
{
	@autoreleasepool {
		REQUIRE(Frontend::ProcessRenderGuard().EnableVoxelMode());
		REQUIRE(BlitterFactory::SelectBlitter("32bpp-simple"));
		DriverFactoryBase::SelectDriver("cocoa:no_threads", Driver::Type::Video);
		auto *driver = static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()); REQUIRE(driver);
		struct Cleanup { ~Cleanup() { VideoDriver::GetInstance()->Stop(); } } cleanup;
		World3DFrontend frontend; std::string error;
		const auto generation = GetWorld3DCocoaViewAdapter().GetHandle().generation;
		REQUIRE(frontend.Start([NSBundle.mainBundle.executablePath fileSystemRepresentation], driver->world3d_renderer_host, generation, error));
		const auto extent = frontend.Lifecycle().Extent();
		// Rebuild with the actual native dimensions/camera; no guessed backing scale.
		const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
		std::ifstream file(root / "build/v2/W36-004/menu.pack.json"); REQUIRE(file.good());
		const std::string bytes{std::istreambuf_iterator<char>(file), {}}; const auto pack = ReadUiVoxelPack(bytes); REQUIRE(pack);
		const Frontend::SceneStamp stamp{generation, 11, 0};
		const std::vector<UiControl> controls{{2, "button", {UiAnchor::TopLeft, 80, 80, 200, 50, 16}, true, true}};
		const auto built = BuildUiScene(pack.Value(), extent, stamp, controls); REQUIRE(built); auto scene = std::make_shared<UiScene>(built.Value());
		Backend::LifecycleGuard lifecycle; lifecycle.Completed(Backend::LifecycleCall::Initialize);
		Backend::RenderThreadGuard thread; thread.Claim(); auto &owner = frontend.Resources();
		Backend::MeshResources meshes(lifecycle, thread, &owner); Backend::MaterialResources materials(lifecycle, thread, &owner);
		Backend::ObjectResources objects(lifecycle, thread, meshes, materials, &owner); UiSceneResources resources(meshes, materials, objects, owner);
		REQUIRE(resources.Replace(*scene)); REQUIRE(frontend.PublishScene(11, 0, error));
		const auto &v = scene->view;
		REQUIRE(frontend.SetCamera({generation, {v.position.x, v.position.y, v.position.z}, {v.target.x, v.target.y, v.target.z},
			v.vertical_fov, v.near_plane, v.far_plane, {0, 0, extent.logical_width, extent.logical_height}, {0, 0, extent.drawable_width, extent.drawable_height}}, error));
		const bool queued = frontend.QueueUiScene(scene, error); INFO(error); REQUIRE(queued);
		REQUIRE(frontend.FocusChanged(true, error)); UiInputResult result;
		const UiInputEvent down{UiEventKind::Down, {160, 100}, UiButton::Left}; auto up = down; up.kind = UiEventKind::Up;
		REQUIRE(frontend.RouteUiInput(down, stamp, result, error)); CHECK_FALSE(result.action); CHECK_FALSE(result.world);
		REQUIRE(frontend.Present(error));
		REQUIRE(frontend.RouteUiInput(up, stamp, result, error)); CHECK_FALSE(result.action); // Pre-present down was dropped.
		REQUIRE(frontend.RouteUiInput(down, stamp, result, error));
		REQUIRE(frontend.RouteUiInput(up, stamp, result, error)); OnlyAction(result, UiActionKind::Activate, 2);
		auto stale = std::make_shared<UiScene>(*scene); --stale->stamp.scene_revision;
		CHECK_FALSE(frontend.QueueUiScene(stale, error));
		auto wrong = std::make_shared<UiScene>(*scene); ++wrong->camera.extent.drawable_width; CHECK_FALSE(frontend.QueueUiScene(wrong, error));
		wrong = std::make_shared<UiScene>(*scene); ++wrong->view.position.x; CHECK_FALSE(frontend.QueueUiScene(wrong, error));
		REQUIRE(frontend.RouteUiInput(down, stamp, result, error)); REQUIRE(frontend.FocusChanged(false, error));
		REQUIRE(frontend.FocusChanged(true, error)); REQUIRE(frontend.RouteUiInput(up, stamp, result, error)); CHECK_FALSE(result.action);
		// An unpresented camera change invalidates the old hit geometry immediately.
		World3DRuntimeCamera moved{generation, {v.position.x + 1, v.position.y, v.position.z}, {v.target.x, v.target.y, v.target.z},
			v.vertical_fov, v.near_plane, v.far_plane, {0, 0, extent.logical_width, extent.logical_height}, {0, 0, extent.drawable_width, extent.drawable_height}};
		REQUIRE(frontend.SetCamera(moved, error)); REQUIRE(frontend.RouteUiInput(down, stamp, result, error));
		REQUIRE(frontend.RouteUiInput(up, stamp, result, error)); CHECK_FALSE(result.action);
		REQUIRE(frontend.PublishScene(12, 0, error));
		CHECK_FALSE(frontend.RouteUiInput(down, stamp, result, error)); CHECK_FALSE(result.world); CHECK_FALSE(result.action);
		REQUIRE(resources.Clear()); REQUIRE(frontend.Stop(error));
		CHECK_FALSE(frontend.RouteUiInput(down, stamp, result, error)); CHECK_FALSE(result.world);
		CHECK(Frontend::ProcessRenderGuard().CheckNoClassicWork());
		World3DRuntimeFrameWitness witness{}; REQUIRE(owner.GetLastPresentWitness(witness, error));
		CHECK(witness.present_sequence == 1); CHECK(witness.engine == 1); CHECK(witness.native_windows == 1); CHECK(witness.upload_sequence == 0);
	}
}
#endif
