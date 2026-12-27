/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/ui/menu_dialogs.h"
#include "../world3d/frontend/session.h"
#include "../world3d/backend/null_backend.h"
using namespace World3D;
using namespace World3D::UI;
namespace {
UiAction Activate(DialogControl control) { return {UiActionKind::Activate, ControlId(control)}; }
void Replace(MenuDialogs &dialogs, DialogControl control, std::string text)
{
	dialogs.Handle({UiActionKind::Edit, ControlId(control), UiKey::Home});
	const auto size = dialogs.Text(control).size();
	for (size_t i = 0; i < size; ++i) dialogs.Handle({UiActionKind::Edit, ControlId(control), UiKey::Delete});
	dialogs.Handle({UiActionKind::Text, ControlId(control), UiKey::None, std::move(text)});
}
class CapturePort final : public Frontend::SimulationPort {
public:
	std::vector<Frontend::GenerationRequest> requests;
	Backend::Status RequestLandscape(Frontend::GenerationTicket, const Frontend::GenerationRequest &request) override { this->requests.push_back(request); return Backend::Status::Ok(); }
	Backend::Status CancelGeneration(Frontend::GenerationTicket) override { return Backend::Status::Ok(); }
	Frontend::GenerationProgress ReadProgress() const override { return {}; }
	std::optional<Frontend::GeneratedWorld> TakeCompletedWorld() override { return {}; }
};
}
TEST_CASE("W36-008 dialog Apply returns edited scale motion angles and exact menu focus")
{
	MenuDialogs dialogs; dialogs.OpenSettings({}, 204); REQUIRE(dialogs.Page() == DialogPage::Settings);
	CHECK(dialogs.Text(DialogControl::Yaw) == "225"); CHECK(dialogs.Text(DialogControl::Pitch) == "55"); CHECK(dialogs.Text(DialogControl::Fov) == "45");
	dialogs.Handle(Activate(DialogControl::Scale)); dialogs.Handle(Activate(DialogControl::Motion));
	Replace(dialogs, DialogControl::Yaw, "123.25"); Replace(dialogs, DialogControl::Pitch, "20"); Replace(dialogs, DialogControl::Fov, "80");
	const auto result = dialogs.Handle(Activate(DialogControl::Apply)); REQUIRE(result); REQUIRE(result->settings);
	CHECK(result->return_focus == 204); CHECK(result->settings->ui_scale == 2); CHECK(result->settings->reduced_motion);
	CHECK(result->settings->initial_yaw == 123.25f); CHECK(result->settings->initial_pitch == 20); CHECK(result->settings->initial_fov == 80);
	CHECK(dialogs.Page() == DialogPage::None); CHECK_FALSE(dialogs.Handle(Activate(DialogControl::Apply)));
	dialogs.OpenSettings(*result->settings, 501); CHECK(dialogs.Text(DialogControl::Yaw) == "123.25");
}
TEST_CASE("W36-008 Cancel discards settings while generation Back preserves raw form values")
{
	MenuDialogs dialogs; const PresentationSettings current{2, true, 90, 60, 50}; dialogs.OpenSettings(current, 204);
	dialogs.Handle(Activate(DialogControl::Scale)); Replace(dialogs, DialogControl::Yaw, "invalid");
	const auto canceled = dialogs.Handle({UiActionKind::Cancel, ControlId(DialogControl::Settings)}); REQUIRE(canceled);
	CHECK(canceled->return_focus == 204); CHECK_FALSE(canceled->settings); CHECK_FALSE(canceled->generation); CHECK(dialogs.Page() == DialogPage::None);
	dialogs.OpenSettings(current, 204); CHECK(dialogs.SettingsValues().ui_scale == 2); CHECK(dialogs.SettingsValues().reduced_motion); CHECK(dialogs.Text(DialogControl::Yaw) == "90");
	dialogs.OpenGeneration(200); dialogs.Handle(Activate(DialogControl::Climate)); dialogs.Handle(Activate(DialogControl::Width));
	dialogs.Handle(Activate(DialogControl::SeedMode)); Replace(dialogs, DialogControl::Seed, "000202512");
	const auto back = dialogs.Handle(Activate(DialogControl::Back)); REQUIRE(back); CHECK(back->return_focus == 200); CHECK_FALSE(back->generation);
	dialogs.OpenGeneration(200); CHECK(dialogs.GenerationValues().landscape == 1); CHECK(dialogs.GenerationValues().width == 128);
	CHECK(dialogs.GenerationValues().seed_mode == Frontend::SeedMode::Exact); CHECK(dialogs.Text(DialogControl::Seed) == "000202512");
}
TEST_CASE("W36-008 raw numeric syntax and range failures remain visible without committing")
{
	struct Invalid { DialogControl field; std::string text; SettingsIssue issue; };
	for (const auto &bad : {Invalid{DialogControl::Yaw, "", SettingsIssue::Yaw}, {DialogControl::Yaw, "360", SettingsIssue::Yaw},
		{DialogControl::Yaw, "nan", SettingsIssue::Yaw}, {DialogControl::Yaw, "inf", SettingsIssue::Yaw}, {DialogControl::Yaw, "10x", SettingsIssue::Yaw},
		{DialogControl::Yaw, " 10", SettingsIssue::Yaw}, {DialogControl::Pitch, "19.99", SettingsIssue::Pitch}, {DialogControl::Pitch, "85.01", SettingsIssue::Pitch},
		{DialogControl::Fov, "24.99", SettingsIssue::Fov}, {DialogControl::Fov, "80.01", SettingsIssue::Fov}, {DialogControl::Fov, "1e999", SettingsIssue::Fov}}) {
		MenuDialogs dialogs; dialogs.OpenSettings({}, 204); Replace(dialogs, bad.field, bad.text);
		CHECK_FALSE(dialogs.Handle(Activate(DialogControl::Apply))); CHECK(dialogs.Page() == DialogPage::Settings);
		CHECK(dialogs.SettingsProblem() == bad.issue); CHECK(dialogs.Text(bad.field) == bad.text);
		const auto canceled = dialogs.Handle(Activate(DialogControl::Cancel)); REQUIRE(canceled); CHECK(canceled->return_focus == 204); CHECK_FALSE(canceled->settings);
	}
}
TEST_CASE("W36-008 field editing respects UTF8 boundaries caret navigation and byte bound")
{
	MenuDialogs dialogs; dialogs.OpenGeneration(200); dialogs.Handle(Activate(DialogControl::SeedMode)); Replace(dialogs, DialogControl::Seed, "12č3");
	REQUIRE(dialogs.Text(DialogControl::Seed) == "12č3"); CHECK(dialogs.Caret(DialogControl::Seed) == 5);
	dialogs.Handle({UiActionKind::Edit, ControlId(DialogControl::Seed), UiKey::Left});
	dialogs.Handle({UiActionKind::Edit, ControlId(DialogControl::Seed), UiKey::Backspace}); CHECK(dialogs.Text(DialogControl::Seed) == "123"); CHECK(dialogs.Caret(DialogControl::Seed) == 2);
	dialogs.Handle({UiActionKind::Edit, ControlId(DialogControl::Seed), UiKey::Delete}); CHECK(dialogs.Text(DialogControl::Seed) == "12");
	dialogs.Handle({UiActionKind::Edit, ControlId(DialogControl::Seed), UiKey::Home}); dialogs.Handle({UiActionKind::Text, ControlId(DialogControl::Seed), UiKey::None, "9"}); CHECK(dialogs.Text(DialogControl::Seed) == "912");
	dialogs.Handle({UiActionKind::Edit, ControlId(DialogControl::Seed), UiKey::Right}); CHECK(dialogs.Caret(DialogControl::Seed) == 2);
	dialogs.Handle({UiActionKind::Edit, ControlId(DialogControl::Seed), UiKey::End}); CHECK(dialogs.Caret(DialogControl::Seed) == 3);
	Replace(dialogs, DialogControl::Seed, std::string(64, '9')); REQUIRE(dialogs.Text(DialogControl::Seed).size() == 64);
	dialogs.Handle({UiActionKind::Text, ControlId(DialogControl::Seed), UiKey::None, "0"}); CHECK(dialogs.Text(DialogControl::Seed) == std::string(64, '9')); CHECK(dialogs.Caret(DialogControl::Seed) == 64);
	CHECK_FALSE(dialogs.Handle(Activate(DialogControl::Start))); CHECK(dialogs.GenerationProblem() == GenerationIssue::SeedOverflow);
}
TEST_CASE("W36-008 form controls retain four climates dimensions seed mode and copied Start intent")
{
	MenuDialogs dialogs; dialogs.OpenGeneration(200);
	for (uint8_t climate : {1, 2, 3, 0}) { dialogs.Handle(Activate(DialogControl::Climate)); CHECK(dialogs.GenerationValues().landscape == climate); }
	dialogs.Handle(Activate(DialogControl::Width)); dialogs.Handle(Activate(DialogControl::Height)); dialogs.Handle(Activate(DialogControl::Road));
	dialogs.Handle(Activate(DialogControl::SeedMode)); Replace(dialogs, DialogControl::Seed, "4294967295");
	CHECK_FALSE(dialogs.Handle(Activate(DialogControl::Start))); CHECK(dialogs.GenerationProblem() == GenerationIssue::SeedReserved);
	Replace(dialogs, DialogControl::Seed, "202512"); const auto result = dialogs.Handle(Activate(DialogControl::Start)); REQUIRE(result); REQUIRE(result->generation);
	CHECK(result->generation->seed == 202512); CHECK(result->generation->seed_mode == Frontend::SeedMode::Exact); CHECK(result->generation->map_log2_x == 7); CHECK(result->generation->map_log2_y == 7); CHECK(result->generation->include_road_example);
	CHECK(dialogs.Page() == DialogPage::Generation); // Only the session owner can accept a submission/transition.
	Replace(dialogs, DialogControl::Seed, "0"); dialogs.Handle(Activate(DialogControl::Width)); CHECK(result->generation->seed == 202512); CHECK(result->generation->map_log2_x == 7);
	dialogs.Handle(Activate(DialogControl::SeedMode)); Replace(dialogs, DialogControl::Seed, "invalid"); const auto automatic = dialogs.Handle(Activate(DialogControl::Start)); REQUIRE(automatic); REQUIRE(automatic->generation);
	CHECK(automatic->generation->seed_mode == Frontend::SeedMode::Automatic); CHECK(automatic->generation->seed == 0); CHECK(dialogs.Text(DialogControl::Seed) == "invalid");
}
TEST_CASE("W36-008 dialog intents use real session duplicate rejection without fake generation")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({640, 400, 640, 400})); CapturePort port; Frontend::FrontendSession session(port, backend); REQUIRE(session.Start());
	MenuDialogs dialogs; dialogs.OpenGeneration(200); dialogs.Handle(Activate(DialogControl::SeedMode)); Replace(dialogs, DialogControl::Seed, "202512");
	for (int i = 0; i < 2; ++i) {
		const auto intent = dialogs.Handle({UiActionKind::Edit, ControlId(DialogControl::Seed), UiKey::Enter}); REQUIRE(intent); REQUIRE(intent->generation);
		const auto accepted = session.BeginLandscape(*intent->generation); CHECK(bool(accepted) == (i == 0));
	}
	REQUIRE(port.requests.size() == 1); CHECK(port.requests[0].seed == 202512); CHECK_FALSE(session.World()); CHECK(session.CurrentPhase() == Frontend::Phase::Generating);
	CHECK_FALSE(dialogs.Handle(Activate(DialogControl::Apply))); CHECK(dialogs.Page() == DialogPage::Generation);
}

#if defined(WORLD3D_V2_MENU_INTEGRATION_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/cocoa_wnd.h"
#include "../gfx_type.h"
#include "../language.h"
#include "../strings_func.h"
#include "../video/cocoa/cocoa_keys.h"
#include "../world3d/frontend/render_guard.h"
#include "../openttd.h"
#include "../map_func.h"
#include <atomic>
#include <filesystem>
namespace {
void MenuNeed(bool ok, const std::string &error) { if (!ok) throw std::runtime_error(error); }
const UiElement &NativeElement(World3DMenu &menu, uint32_t id)
{
	const auto scene = menu.Scene(); MenuNeed(bool(scene), "native menu has no presented scene");
	const auto it = std::find_if(scene->elements.begin(), scene->elements.end(), [=](const auto &e) { return e.id == id; });
	MenuNeed(it != scene->elements.end(), "native menu control absent: " + std::to_string(id)); return *it;
}
void MenuPaint(World3DFrontend &front)
{
	std::string error; MenuNeed(front.Present(error), error);
}
void MenuWaitKey(NSWindow *window)
{
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while ((!window.isKeyWindow || !NSApp.isActive) && std::chrono::steady_clock::now() < deadline) {
		NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:0.01] inMode:NSDefaultRunLoopMode dequeue:YES];
		if (event) [NSApp sendEvent:event];
	}
	std::printf("W36-008 focus active=%d key=%d app_key_matches=%d\n", NSApp.isActive, window.isKeyWindow, NSApp.keyWindow == window);
	MenuNeed(window.isKeyWindow && NSApp.isActive, "actual active native keyboard focus unavailable");
}
NSEvent *MenuPointer(VideoDriver_Cocoa &driver, uint32_t id, NSEventType type)
{
	const auto &element = NativeElement(*driver.world3d_frontend->Menu(), id); const auto scene = driver.world3d_frontend->Menu()->Scene();
	const Vec3 p{(element.world_bounds.min.x + element.world_bounds.max.x) / 2, (element.world_bounds.min.y + element.world_bounds.max.y) / 2, element.world_bounds.max.z};
	const auto &m = scene->camera.matrices.view_projection.values;
	const double x = m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12], y = m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13], w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
	const NSPoint point = [driver.cocoaview convertPoint:NSMakePoint((x / w + 1) * scene->camera.extent.logical_width / 2,
		driver.cocoaview.bounds.size.height - (1 - y / w) * scene->camera.extent.logical_height / 2) toView:nil];
	return [NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
}
void MenuClick(VideoDriver_Cocoa &driver, uint32_t id)
{
	[driver.cocoaview mouseDown:MenuPointer(driver, id, NSEventTypeLeftMouseDown)];
	[driver.cocoaview mouseUp:MenuPointer(driver, id, NSEventTypeLeftMouseUp)]; MenuPaint(*driver.world3d_frontend);
}
void MenuKey(VideoDriver_Cocoa &driver, unsigned short code, NSString *text, bool repeat = false)
{
	NSEvent *down = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber
		context:nil characters:text charactersIgnoringModifiers:text isARepeat:repeat keyCode:code];
	[driver.cocoaview keyDown:down];
	if (!repeat) {
		NSEvent *up = [NSEvent keyEventWithType:NSEventTypeKeyUp location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber
			context:nil characters:text charactersIgnoringModifiers:text isARepeat:NO keyCode:code]; [driver.cocoaview keyUp:up];
	}
	MenuPaint(*driver.world3d_frontend);
}
void MenuCapture(World3DFrontend &front, const std::string &name)
{
	std::vector<uint8_t> pixels; World3DRuntimeExtent size; std::string error;
	MenuNeed(front.Resources().ReadbackRGBA8(pixels, size, error), error); MenuNeed(!pixels.empty(), "empty native menu capture");
	size_t ink = 0; for (size_t i = 0; i < pixels.size(); i += 4) if (pixels[i] > 210 && pixels[i + 1] > 210 && pixels[i + 2] > 210) ++ink;
	MenuNeed(ink > 500, "native capture lacks readable light glyph geometry");
	unsigned char *planes[5]{pixels.data(), nullptr, nullptr, nullptr, nullptr};
	NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:planes pixelsWide:size.width pixelsHigh:size.height bitsPerSample:8 samplesPerPixel:4
		hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bitmapFormat:NSBitmapFormatAlphaNonpremultiplied bytesPerRow:size.width * 4 bitsPerPixel:32];
	MenuNeed(bitmap != nil, "native menu bitmap unavailable"); NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
	const auto path = std::filesystem::path(std::getenv("TMPDIR")).parent_path() / (name + ".png");
	const bool saved = png && [png writeToFile:[NSString stringWithUTF8String:path.c_str()] atomically:YES]; [bitmap release]; MenuNeed(saved, "capture not saved");
}
void ExerciseNativeMenu()
{
	auto &driver = *static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()); auto &front = *driver.world3d_frontend;
	MenuNeed(front.Menu() != nullptr, "actual Cocoa cold start did not install native menu owner");
	MenuNeed(bool(front.Menu()->Scene()), "first native frames lack authored menu geometry");
	MenuNeed(driver.window.contentMinSize.width >= 640 && driver.window.contentMinSize.height >= 400, "native window permits resizing below the menu content minimum");
	[NSApp activateIgnoringOtherApps:YES]; [driver.window makeKeyAndOrderFront:nil];
	MenuWaitKey(driver.window);
	std::string error; MenuNeed(front.FocusChanged(driver.window.isKeyWindow, error), error);
	const float initial_button_width = NativeElement(*front.Menu(), 200).logical_bounds.width;
	for (int scale : {1, 2}) {
		const auto locale = scale == 1 ? "en_GB" : "cs_CZ";
		const auto language = std::find_if(_languages.begin(), _languages.end(), [&](const auto &l) { return std::string_view(l.isocode) == locale; });
		MenuNeed(language != _languages.end() && ReadLanguagePack(&*language), "native integration locale unavailable"); MenuPaint(front);
		if (scale == 2) MenuNeed(NativeElement(*front.Menu(), 200).logical_bounds.width > initial_button_width, "GUI scale Apply did not affect actual menu layout");
		MenuCapture(front, "native-menu-" + std::to_string(scale));
		MenuClick(driver, 204); MenuNeed(front.Menu()->Page() == DialogPage::Settings, "Settings click not routed exactly once");
		const auto &heading = NativeElement(*front.Menu(), 10400), &caption = NativeElement(*front.Menu(), 10401);
		MenuNeed(heading.world_bounds.max.y - heading.world_bounds.min.y > caption.world_bounds.max.y - caption.world_bounds.min.y,
			"modal heading is smaller than body caption");
		MenuCapture(front, "native-settings-" + std::to_string(scale));
		MenuClick(driver, ControlId(DialogControl::Yaw)); MenuKey(driver, QZ_HOME, @"");
		for (int i = 0; i < 8; ++i) MenuKey(driver, QZ_DELETE, @"");
		MenuKey(driver, QZ_1, @"123.25");
		if (scale == 1) MenuClick(driver, ControlId(DialogControl::Scale));
		MenuClick(driver, ControlId(DialogControl::Apply)); MenuNeed(front.Menu()->Page() == DialogPage::None, "Apply did not return to menu");
		MenuNeed(front.Menu()->Settings().initial_yaw == 123.25f && front.Menu()->Settings().ui_scale == 2, "typed numeric/scale Apply not committed");
		MenuNeed(front.UiFocused() == 204, "Apply did not restore exact menu focus");
		MenuClick(driver, 204); MenuClick(driver, ControlId(DialogControl::Motion));
		MenuClick(driver, ControlId(DialogControl::Yaw)); MenuKey(driver, QZ_HOME, @"");
		for (int i = 0; i < 8; ++i) MenuKey(driver, QZ_DELETE, @"");
		MenuKey(driver, QZ_3, @"360"); MenuClick(driver, ControlId(DialogControl::Apply));
		MenuNeed(front.Menu()->Page() == DialogPage::Settings && front.Menu()->Settings().initial_yaw == 123.25f && !front.Menu()->Settings().reduced_motion,
			"invalid Apply committed a partial settings change");
		MenuCapture(front, "native-invalid-settings-" + std::to_string(scale)); MenuClick(driver, ControlId(DialogControl::Cancel));
		MenuClick(driver, 200); MenuNeed(front.Menu()->Page() == DialogPage::Generation, "Preview click not routed");
		MenuNeed(NativeElement(*front.Menu(), ControlId(DialogControl::Start)).enabled, "Generate disabled after real native readiness was integrated");
		for (auto control : {DialogControl::Climate, DialogControl::Width, DialogControl::Height, DialogControl::Road}) MenuClick(driver, ControlId(control));
		if (!NativeElement(*front.Menu(), ControlId(DialogControl::Seed)).enabled) MenuClick(driver, ControlId(DialogControl::SeedMode));
		MenuClick(driver, ControlId(DialogControl::Seed));
		MenuKey(driver, QZ_HOME, @""); for (int i = 0; i < 16; ++i) MenuKey(driver, QZ_DELETE, @""); MenuKey(driver, QZ_2, @"202512");
		MenuCapture(front, "native-generation-" + std::to_string(scale));
		MenuNeed(Map::Size() == 0 && front.Menu()->Page() == DialogPage::Generation, "editing the form dispatched generation without Start");
		MenuClick(driver, ControlId(DialogControl::Back)); MenuNeed(front.UiFocused() == 200, "Back lost exact preview focus");
	}
	MenuClick(driver, 204); NSEvent *held = MenuPointer(driver, ControlId(DialogControl::Apply), NSEventTypeLeftMouseDown); [driver.cocoaview mouseDown:held];
	struct FocusFixture {
		NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(30, 30, 160, 80) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
		FocusFixture() { [window setReleasedWhenClosed:NO]; }
		~FocusFixture() { [window close]; [window release]; }
	};
	{
		FocusFixture other; [other.window makeKeyAndOrderFront:nil]; MenuWaitKey(other.window);
		MenuNeed(!driver.window.isKeyWindow, "real key-window transfer did not remove game focus");
		[driver.window makeKeyAndOrderFront:nil]; MenuWaitKey(driver.window);
	}
	[driver.cocoaview mouseUp:MenuPointer(driver, ControlId(DialogControl::Apply), NSEventTypeLeftMouseUp)]; MenuPaint(front);
	MenuNeed(front.Menu()->Page() == DialogPage::Settings, "held pointer survived focus loss");
	MenuClick(driver, ControlId(DialogControl::Cancel));
	MenuClick(driver, 202); MenuNeed(front.Menu()->Page() == DialogPage::None && Map::Size() == 0, "disabled Load opened original GUI");
	MenuCapture(front, "native-disabled-feedback");
	const auto old_generation = front.Menu()->Scene()->stamp.surface_generation;
	MenuNeed(front.SetMenuVisible(false, error) && !front.Menu()->Scene(), "hidden menu retained scene resources");
	MenuNeed(front.SetMenuVisible(true, error), error); MenuPaint(front);
	MenuNeed(front.Menu()->Settings().initial_yaw == 123.25f, "menu resource rebuild lost preferences");
	[driver.window setContentSize:NSMakeSize(960, 640)];
	[driver.cocoaview mouseMoved:MenuPointer(driver, 204, NSEventTypeMouseMoved)]; MenuPaint(front);
	const auto resized = front.Menu()->Scene();
	MenuNeed(resized && resized->stamp.surface_generation > old_generation && resized->camera.extent.logical_width == 960 && resized->camera.extent.logical_height == 640,
		"actual window resize did not rebuild the native scene generation");
	World3DRuntimeFrameWitness witness{}; MenuNeed(front.Resources().GetLastPresentWitness(witness, error), error);
	MenuNeed(World3DValidateVoxelResources(witness, resized->stamp.surface_generation, true), "resized menu has duplicate engine or Classic overlay/upload");
	std::printf("W36-008 resized logical=%ux%u drawable=%ux%u generation=%llu engine=%u window=%u children=%u workspace=%u upload=%llu overlay=%llu\n",
		resized->camera.extent.logical_width, resized->camera.extent.logical_height, resized->camera.extent.drawable_width, resized->camera.extent.drawable_height,
		static_cast<unsigned long long>(witness.generation), witness.engine, witness.native_windows, witness.renderer_children, witness.workspace,
		static_cast<unsigned long long>(witness.upload_sequence), static_cast<unsigned long long>(witness.overlay_identity));
	MenuCapture(front, "native-resized-menu");
	MenuNeed(Frontend::ProcessRenderGuard().ValidateNativeRun().IsOk(), "native run/zero Classic admission failed");
	MenuNeed(front.UiFocused() == 204, "disabled Load changed restored Settings focus");
	for (uint32_t expected : {205, 200, 204, 205, 200}) { MenuKey(driver, QZ_TAB, @"\t"); MenuNeed(front.UiFocused() == expected, "native Tab skipped an enabled control or wrap"); }
	MenuKey(driver, QZ_RETURN, @"\r"); MenuNeed(front.Menu()->Page() == DialogPage::Generation, "native Enter did not open preview form");
	for (int i = 0; i < 7; ++i) MenuKey(driver, QZ_TAB, @"\t");
	MenuNeed(front.UiFocused() == ControlId(DialogControl::Back), "native form Tab did not reach Back");
	MenuKey(driver, QZ_RETURN, @"\r"); MenuNeed(front.Menu()->Page() == DialogPage::None, "disabled submission also blocked keyboard Back");
	MenuClick(driver, 205); MenuNeed(_exit_game, "native Quit action not dispatched");
}
}
TEST_CASE("native W36-008 actual Cocoa menu settings form and focus integration", "[.world3d-native]")
{
	const char *scratch = std::getenv("TMPDIR"); REQUIRE(scratch); bool ran = false; std::string error;
	std::vector<std::string> values{[NSBundle.mainBundle.executablePath fileSystemRepresentation], "-x", "-Q", "-c", std::string(scratch) + "/menu.cfg", "-r", "800x600",
		"-v", "cocoa:no_threads", "-b", "32bpp-simple", "-s", "null", "-m", "null", "-I", "OpenGFX", "-S", "NoSound", "-M", "NoMusic"};
	std::vector<std::string_view> args; for (const auto &value : values) args.push_back(value);
	std::atomic<bool> done{false}; std::thread observer([&] {
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		while (!done.load()) {
			if (Frontend::ProcessRenderGuard().Trace().native_presents >= 3 || std::chrono::steady_clock::now() > deadline) {
				VideoDriver::GetInstance()->QueueOnMainThread([&] { ran = true; try { ExerciseNativeMenu(); } catch (const std::exception &e) { error = e.what(); } HandleExitGameRequest(); }); return;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	});
	const int result = openttd_main(args); done.store(true); observer.join(); INFO(error);
	CHECK(result == 0); REQUIRE(ran); REQUIRE(error.empty()); CHECK(Map::Size() == 0);
}
#endif
