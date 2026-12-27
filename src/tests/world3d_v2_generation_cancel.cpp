/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/progress_presenter.h"
#include "../world3d/ui/menu_presenter.h"
#include "../world3d/frontend/session.h"
#include "../world3d/backend/null_backend.h"
#include <filesystem>
#include <fstream>
#include <deque>
using namespace World3D;
using namespace World3D::UI;
using namespace World3D::Frontend;
namespace {
TextRun ProgressGlyph()
{
	TextRun run{"L", 8, 8, {}}; GlyphCoverage glyph; glyph.width = glyph.height = 2; glyph.advance = 8; glyph.alpha = {255, 0, 255, 255}; run.glyphs.push_back(glyph); return run;
}
Content::VoxelPack ProgressPack()
{
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream file(root / "build/v2/W36-005/menu.pack.json"); REQUIRE(file.good());
	const std::string bytes{std::istreambuf_iterator<char>(file), {}}; const auto pack = ReadUiVoxelPack(bytes); REQUIRE(pack); return pack.Value();
}
const UiElement &ProgressElement(const UiScene &scene, uint32_t id)
{
	const auto it = std::find_if(scene.elements.begin(), scene.elements.end(), [=](const auto &e) { return e.id == id; }); REQUIRE(it != scene.elements.end()); return *it;
}
}
TEST_CASE("W37-003 progress actions allow only the real cancel or menu control and Escape")
{
	GenerationProgress running{7, 2, 14, 0, 5, false, false, {}};
	CHECK(ProgressPresenter::Resolve(running, {UiActionKind::Activate, 601}) == ProgressIntent::Cancel);
	CHECK(ProgressPresenter::Resolve(running, {UiActionKind::Cancel, 600}) == ProgressIntent::Cancel);
	CHECK_FALSE(ProgressPresenter::Resolve(running, {UiActionKind::Activate, 602}));
	for (auto state : {0, 1, 2}) {
		auto value = running; if (state == 0) value.finished = true; if (state == 1) value.aborted = true;
		if (state == 2) value.error = Backend::Error(Backend::ErrorCategory::MissingResource, "native failure");
		CHECK(ProgressPresenter::Resolve(value, {UiActionKind::Activate, 602}) == ProgressIntent::Menu);
		CHECK(ProgressPresenter::Resolve(value, {UiActionKind::Cancel, 600}) == ProgressIntent::Menu);
		CHECK_FALSE(ProgressPresenter::Resolve(value, {UiActionKind::Activate, 601}));
	}
	for (auto kind : {UiActionKind::Text, UiActionKind::Edit, UiActionKind::Adjust}) CHECK_FALSE(ProgressPresenter::Resolve(running, {kind, 601}));
	CHECK_FALSE(ProgressPresenter::Resolve(running, {UiActionKind::Activate, 999}));
}
TEST_CASE("W37-003 solid progress panels show one modal action with depth and bounded scales")
{
	const auto pack = ProgressPack(); const auto glyph = ProgressGlyph(); const ProgressText text{glyph, glyph, glyph, glyph, glyph};
	for (uint8_t scale : {1, 2}) for (int state : {0, 1, 2}) {
		GenerationProgress progress{7, 2, 14, 0, 5, false, false, {}}; if (state == 1) progress.finished = true;
		if (state == 2) progress.error = Backend::Error(Backend::ErrorCategory::Internal, "native failure");
		const auto built = ProgressPresenter(pack, text, {800, 600, 1600, 1200}, {3, 9, 0}, scale).Present(progress); REQUIRE(built);
		const auto &scene = built.Value(); const auto &root = ProgressElement(scene, 600), &action = ProgressElement(scene, state == 0 ? 601 : 602);
		CHECK(root.modal); CHECK(action.enabled); CHECK(action.focused); CHECK(action.modal_scope == 600);
		CHECK(action.world_bounds.max.z > action.world_bounds.min.z); CHECK(action.logical_bounds.y + action.logical_bounds.height <= 600);
		for (const auto &e : scene.elements) { CHECK(Scene::ValidateMeshDescriptor(scene.meshes.at(e.mesh_index).descriptor)); CHECK(e.world_bounds.max.z > e.world_bounds.min.z); }
		CHECK(ProgressElement(scene, 10600).kind == UiControlKind::Decoration);
	}
}
TEST_CASE("W37-003 malformed copied progress and missing text fail without fabricating a frame")
{
	const auto pack = ProgressPack(); const auto glyph = ProgressGlyph(); const ProgressText text{glyph, glyph, glyph, glyph, glyph};
	for (int bad : {0, 1, 2, 3, 4}) {
		GenerationProgress value{7, 2, 14, 0, 5, false, false, {}};
		if (bad == 0) value.ticket = 0; if (bad == 1) value.stage = 13; if (bad == 2) value.percent = 101;
		if (bad == 3) value.completed = 6; if (bad == 4) { value.finished = true; value.aborted = true; }
		CHECK_FALSE(ProgressPresenter(pack, text, {800, 600, 1600, 1200}, {3, 9, 0}).Present(value));
	}
	CHECK_FALSE(ProgressPresenter(pack, {}, {800, 600, 1600, 1200}, {3, 9, 0}).Present({7, 0, 0, 0, 0, false, false, {}}));
}

namespace {
// Pure session adversary only: these are not native generation/GPU acceptance values.
class CancelTestPort final : public SimulationPort {
public:
	GenerationProgress progress;
	std::deque<GeneratedWorld> completed;
	std::vector<GenerationTicket> requests, cancels;
	Backend::Status RequestLandscape(GenerationTicket ticket, const GenerationRequest &) override { this->requests.push_back(ticket); this->progress = {}; this->progress.ticket = ticket; return Backend::Status::Ok(); }
	Backend::Status CancelGeneration(GenerationTicket ticket) override { this->cancels.push_back(ticket); return Backend::Status::Ok(); }
	GenerationProgress ReadProgress() const override { return this->progress; }
	std::optional<GeneratedWorld> TakeCompletedWorld() override { if (this->completed.empty()) return {}; auto value = std::move(this->completed.front()); this->completed.pop_front(); return value; }
	void Complete(GenerationTicket ticket, uint64_t epoch)
	{
		auto root = std::make_shared<Snapshot::WorldSnapshot>(); root->world_epoch = epoch; root->width = root->height = 64;
		root->chunks = std::make_shared<const Snapshot::ChunkDomainsMap>();
		this->progress = {ticket, 12, 99, 1, 1, true, false, {}}; this->completed.push_back({ticket, 202512, root});
	}
};
}
TEST_CASE("W37-003 routed cancel at queued middle and completion boundaries retires late values across restart")
{
	for (int point : {0, 1, 2}) {
		Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({800, 600, 1600, 1200})); CancelTestPort port; FrontendSession session(port, backend); REQUIRE(session.Start());
		const GenerationRequest request{SeedMode::Exact, 202512, 6, 6, 0, false}; REQUIRE(session.BeginLandscape(request)); CHECK_FALSE(session.BeginLandscape(request));
		if (point == 1) port.progress = {1, 2, 14, 1, 5, false, false, {}};
		if (point == 2) port.Complete(1, 40);
		// The shown generation view is still current until Pump consumes completion.
		CHECK(ProgressPresenter::Resolve(session.Progress(), {UiActionKind::Activate, 601}) == ProgressIntent::Cancel);
		REQUIRE(session.CancelGeneration()); CHECK(session.CurrentPhase() == Phase::Menu); REQUIRE(port.cancels == std::vector<GenerationTicket>{1});
		port.Complete(1, 41); while (!port.completed.empty()) REQUIRE(session.Pump()); CHECK_FALSE(session.World());
		REQUIRE(session.BeginLandscape(request)); REQUIRE(port.requests == std::vector<GenerationTicket>{1, 2});
		port.Complete(1, 42); CHECK_FALSE(session.Pump()); CHECK(session.CurrentPhase() == Phase::Generating); CHECK_FALSE(session.World());
		port.Complete(2, 43); REQUIRE(session.Pump()); REQUIRE(session.World()); CHECK(session.World()->ticket == 2); CHECK(session.World()->snapshot->world_epoch == 43);
		REQUIRE(session.ReturnToMenu()); CHECK_FALSE(session.World());
	}
}
TEST_CASE("W37-003 native error remains explicit and returns to menu without altering the next seed")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({800, 600, 1600, 1200})); CancelTestPort port; FrontendSession session(port, backend); REQUIRE(session.Start());
	const GenerationRequest request{SeedMode::Exact, 202512, 6, 6, 0, false}; REQUIRE(session.BeginLandscape(request));
	port.progress.error = Backend::Error(Backend::ErrorCategory::MissingResource, "native test resource unavailable");
	CHECK_FALSE(session.Pump()); CHECK(session.CurrentPhase() == Phase::Error); REQUIRE(session.LastError());
	CHECK(session.LastError()->Category() == Backend::ErrorCategory::MissingResource); CHECK_FALSE(session.World());
	CHECK(ProgressPresenter::Resolve(session.Progress(), {UiActionKind::Activate, 602}) == ProgressIntent::Menu);
	REQUIRE(session.ReturnToMenu()); REQUIRE(session.BeginLandscape(request)); CHECK(port.requests.back() == 2);
}

TEST_CASE("W37-003 menu return notice is actually meshed and missing copied notice rejects")
{
	const auto pack = ProgressPack(); std::map<StringID, TextRun> labels;
	for (auto id : MenuPresenter::RequiredTextIds()) labels.emplace(id, ProgressGlyph());
	MenuState state; state.notice = StringID{123456};
	CHECK_FALSE(MenuPresenter(pack, labels, {800, 600, 1600, 1200}, {3, 9, 0}).Present(Phase::Menu, state));
	auto single = ProgressGlyph(); single.glyphs[0].alpha = {255, 0, 0, 0}; labels.emplace(state.notice, single);
	const auto built = MenuPresenter(pack, labels, {800, 600, 1600, 1200}, {3, 9, 0}).Present(Phase::Menu, state); REQUIRE(built);
	const auto &footer = ProgressElement(built.Value(), 102); CHECK(built.Value().meshes.at(footer.mesh_index).descriptor.positions.size() == 24);
}

TEST_CASE("W37-003 multiline error notice retains the per-line logical ink height")
{
	const auto pack = ProgressPack(); const auto glyph = ProgressGlyph(); auto lines = glyph;
	lines.text = "L\nL"; lines.height = 16; auto second = glyph.glyphs[0]; second.top = 8; lines.glyphs.push_back(second);
	const ProgressText text{glyph, glyph, glyph, glyph, lines}; GenerationProgress p{7, 0, 0, 0, 0, false, false, Backend::Error(Backend::ErrorCategory::Internal, "test")};
	const auto built = ProgressPresenter(pack, text, {800, 600, 1600, 1200}, {3, 9, 0}).Present(p); REQUIRE(built);
	const auto &notice = ProgressElement(built.Value(), 10603); CHECK(notice.world_bounds.max.y - notice.world_bounds.min.y == Approx(24));
}

#if defined(WORLD3D_V2_CANCEL_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/cocoa_wnd.h"
#include "../video/cocoa/cocoa_keys.h"
#include "../world3d/frontend/native_simulation.h"
#include "../world3d/frontend/render_guard.h"
#include "../openttd.h"
#include "../progress.h"
#include "../settings_type.h"
#include <atomic>
#include <thread>
namespace {
void CancelNeed(bool ok, const std::string &error) { if (!ok) throw std::runtime_error(error); }
void CancelPaint(World3DFrontend &front) { std::string error; CancelNeed(front.Present(error), error); }
void CancelClick(VideoDriver_Cocoa &driver, uint32_t id)
{
	const auto scene = driver.world3d_frontend->Menu()->Scene(); CancelNeed(bool(scene), "cancel view absent");
	const auto e = std::find_if(scene->elements.begin(), scene->elements.end(), [=](const auto &v) { return v.id == id; });
	CancelNeed(e != scene->elements.end(), "native cancel/menu action absent: " + std::to_string(id));
	const Vec3 p{(e->world_bounds.min.x + e->world_bounds.max.x) / 2, (e->world_bounds.min.y + e->world_bounds.max.y) / 2, e->world_bounds.max.z};
	const auto &m = scene->camera.matrices.view_projection.values;
	const double x = m[0]*p.x+m[4]*p.y+m[8]*p.z+m[12], y = m[1]*p.x+m[5]*p.y+m[9]*p.z+m[13], w = m[3]*p.x+m[7]*p.y+m[11]*p.z+m[15];
	const auto point = [driver.cocoaview convertPoint:NSMakePoint((x/w+1)*scene->camera.extent.logical_width/2,
		driver.cocoaview.bounds.size.height-(1-y/w)*scene->camera.extent.logical_height/2) toView:nil];
	for (auto type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp}) {
		NSEvent *event = [NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
		if (type == NSEventTypeLeftMouseDown) [driver.cocoaview mouseDown:event]; else [driver.cocoaview mouseUp:event];
	}
	CancelPaint(*driver.world3d_frontend);
}
void CancelKey(VideoDriver_Cocoa &driver, unsigned short code, NSString *text)
{
	for (auto type : {NSEventTypeKeyDown, NSEventTypeKeyUp}) {
		NSEvent *event = [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber context:nil characters:text charactersIgnoringModifiers:text isARepeat:NO keyCode:code];
		if (type == NSEventTypeKeyDown) [driver.cocoaview keyDown:event]; else [driver.cocoaview keyUp:event];
	}
	CancelPaint(*driver.world3d_frontend);
}
void CancelCapture(World3DFrontend &front, const char *name)
{
	std::vector<uint8_t> pixels; World3DRuntimeExtent size{}; std::string error; CancelNeed(front.Resources().ReadbackRGBA8(pixels, size, error), error);
	unsigned char *planes[5]{pixels.data(), nullptr, nullptr, nullptr, nullptr};
	NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:planes pixelsWide:size.width pixelsHigh:size.height bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bitmapFormat:NSBitmapFormatAlphaNonpremultiplied bytesPerRow:size.width*4 bitsPerPixel:32];
	CancelNeed(bitmap != nil, "cancel capture bitmap absent"); NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
	const auto path = std::filesystem::path(std::getenv("TMPDIR")).parent_path() / name;
	const bool saved = png && [png writeToFile:[NSString stringWithUTF8String:path.c_str()] atomically:YES]; [bitmap release]; CancelNeed(saved, "cancel capture write failed");
}
}
TEST_CASE("native W37-003 actual cancel error menu and restart keep all cancelled tickets out of World", "[.world3d-native]")
{
	const char *scratch = std::getenv("TMPDIR"); REQUIRE(scratch); std::string error; bool success = false; int step = 0;
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
	std::function<void()> watch;
	watch = [&] {
		try {
			CancelNeed(std::chrono::steady_clock::now() < deadline, "native cancel journey timed out");
			auto &driver = *static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()); auto &front = *driver.world3d_frontend;
			const auto p = NativeSimulation().ReadProgress();
			if (step == 0 && p.ticket == 2 && p.stage >= 1 && !p.finished) {
				CancelClick(driver, 601); CancelNeed(front.Menu()->CurrentPhase() == Phase::Menu && front.UiFocused() == 200 && front.Menu()->Notice() != INVALID_STRING_ID, "middle cancel lost Menu focus/notice");
				// Before native abort acknowledgement, an immediate new request is truly rejected.
				CancelClick(driver, 200); CancelClick(driver, 507); CancelNeed(front.Menu()->CurrentPhase() == Phase::Error, "busy native request did not present Error");
				CancelNeed(NativeSimulation().ReadProgress().ticket == 2 && _settings_game.game_creation.generation_seed == 202512, "rejected Start changed native ticket or seed");
				CancelCapture(front, "native-cancel-error.png"); CancelClick(driver, 602);
				CancelNeed(front.Menu()->CurrentPhase() == Phase::Menu && front.UiFocused() == 200, "Error Back did not restore Menu"); step = 1;
			} else if (step == 1 && p.ticket == 2 && p.aborted && !HasModalProgress()) {
				CancelClick(driver, 200); CancelClick(driver, 507); CancelNeed(NativeSimulation().ReadProgress().ticket == 4, "restart did not get a fresh ticket"); step = 2;
			} else if (step == 2 && p.ticket == 4 && p.finished) {
				CancelNeed(front.Menu()->CurrentPhase() == Phase::Generating, "late-cancel fixture missed unconsumed completion");
				CancelClick(driver, 601); CancelNeed(front.Menu()->CurrentPhase() == Phase::Menu, "completion-race Cancel activated World");
				CancelClick(driver, 200); CancelClick(driver, 507); CancelNeed(NativeSimulation().ReadProgress().ticket == 5, "late-cancel restart ticket not fresh"); step = 3;
			} else if (step == 3 && p.ticket == 5 && p.finished) {
				CancelPaint(front); CancelNeed(front.Menu()->CurrentPhase() == Phase::World, "final restart never admitted real World data");
				CancelKey(driver, QZ_ESCAPE, @""); CancelNeed(front.Menu()->CurrentPhase() == Phase::Menu && front.UiFocused() == 200 && front.Menu()->Notice() != INVALID_STRING_ID, "World Escape lost Menu/focus/notice");
				CancelCapture(front, "native-cancel-menu.png"); success = true; HandleExitGameRequest(); return;
			}
			VideoDriver::GetInstance()->QueueOnMainThread(std::function<void()>(watch));
		} catch (const std::exception &e) { error = e.what(); HandleExitGameRequest(); }
	};
	std::vector<std::string> values{[NSBundle.mainBundle.executablePath fileSystemRepresentation], "-x", "-Q", "-c", std::string(scratch)+"/cancel.cfg", "-r", "800x600", "-v", "cocoa:no_threads", "-b", "32bpp-simple", "-s", "null", "-m", "null", "-I", "OpenGFX", "-S", "NoSound", "-M", "NoMusic"};
	std::vector<std::string_view> args; for (const auto &value : values) args.push_back(value);
	std::atomic<bool> done{false}; std::thread observer([&] {
		while (!done.load()) {
			if (ProcessRenderGuard().Trace().native_presents >= 3 || std::chrono::steady_clock::now() > deadline) {
				VideoDriver::GetInstance()->QueueOnMainThread([&] {
					try {
						auto &driver = *static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()); auto &front = *driver.world3d_frontend;
						[NSApp activateIgnoringOtherApps:YES]; [driver.window makeKeyAndOrderFront:nil];
						const auto focus_until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
						while ((!driver.window.isKeyWindow || !NSApp.isActive) && std::chrono::steady_clock::now() < focus_until) {
							NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:0.01] inMode:NSDefaultRunLoopMode dequeue:YES]; if (event) [NSApp sendEvent:event];
						}
						CancelNeed(driver.window.isKeyWindow && NSApp.isActive, "actual cancel focus unavailable");
						CancelClick(driver, 200); CancelClick(driver, 504); CancelClick(driver, 505); CancelKey(driver, QZ_HOME, @"");
						for (int i=0;i<16;++i) CancelKey(driver, QZ_DELETE, @""); CancelKey(driver, QZ_2, @"202512");
						CancelClick(driver, 507); CancelNeed(NativeSimulation().ReadProgress().ticket == 1, "initial native ticket absent");
						CancelClick(driver, 601); CancelNeed(front.Menu()->CurrentPhase() == Phase::Menu && front.UiFocused() == 200 && front.Menu()->Notice() != INVALID_STRING_ID, "queued cancel failed");
						CancelClick(driver, 200); CancelClick(driver, 507); CancelNeed(NativeSimulation().ReadProgress().ticket == 2, "queued-cancel restart failed");
						VideoDriver::GetInstance()->QueueOnMainThread(std::function<void()>(watch));
					} catch (const std::exception &e) { error = e.what(); HandleExitGameRequest(); }
				}); return;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	});
	const int result = openttd_main(args); done = true; observer.join(); INFO(error);
	CHECK(result == 0); REQUIRE(error.empty()); REQUIRE(success); CHECK(step == 3); CHECK(ProcessRenderGuard().ValidateNativeRun());
}
#endif
