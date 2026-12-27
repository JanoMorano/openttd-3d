/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#if defined(WORLD3D_V2_M1_RECOVERY_GPU_TEST)
#include <cstdint>
struct FaultMouseWitness {
	uint32_t locks = 0, unlocks = 0;
	bool associated = true;
	void (*on_unlock)(void *) = nullptr;
	void *context = nullptr;
};
#endif

#if defined(WORLD3D_V2_M1_MOUSE_INTERPOSE_ONLY)
#import <ApplicationServices/ApplicationServices.h>
extern "C" __attribute__((visibility("default"))) FaultMouseWitness *World3DTestMouseWitness()
{
	static FaultMouseWitness witness;
	return &witness;
}
namespace {
CGError FaultAssociate(boolean_t connected)
{
	const CGError result = CGAssociateMouseAndMouseCursorPosition(connected);
	if (result == kCGErrorSuccess) {
		auto &witness = *World3DTestMouseWitness(); witness.associated = bool(connected);
		if (connected) ++witness.unlocks; else ++witness.locks;
		if (connected && witness.on_unlock) {
			const auto observe = witness.on_unlock; witness.on_unlock = nullptr; observe(witness.context);
		}
	}
	return result;
}
__attribute__((used)) static const struct { const void *replacement; const void *original; }
fault_associate_interpose __attribute__((section("__DATA,__interpose"))) = {
	reinterpret_cast<const void *>(&FaultAssociate), reinterpret_cast<const void *>(&CGAssociateMouseAndMouseCursorPosition)
};
}
#else
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/recovery.h"

using namespace World3D;
using namespace World3D::Frontend;
namespace {
class RecoverySimulation final : public SimulationPort {
public:
	GenerationProgress progress;
	std::optional<GeneratedWorld> completed;
	std::vector<GenerationTicket> cancellations;
	Backend::Status RequestLandscape(GenerationTicket ticket, const GenerationRequest &) override { this->progress.ticket = ticket; return Backend::Status::Ok(); }
	Backend::Status CancelGeneration(GenerationTicket ticket) override { this->cancellations.push_back(ticket); return Backend::Status::Ok(); }
	GenerationProgress ReadProgress() const override { return this->progress; }
	std::optional<GeneratedWorld> TakeCompletedWorld() override { auto value = std::move(this->completed); this->completed.reset(); return value; }
	void Complete()
	{
		auto root = std::make_shared<Snapshot::WorldSnapshot>();
		root->world_epoch = 1; root->width = root->height = 64;
		root->chunks = std::make_shared<const Snapshot::ChunkDomainsMap>();
		this->progress.finished = true;
		this->completed = GeneratedWorld{this->progress.ticket, 202512, std::move(root)};
	}
};
}

TEST_CASE("W38-005 renderer fault quiesces before menu during generation and in world")
{
	const int phase = GENERATE(0, 1, 2, 3); // No menu owner, menu, generating, world.
	CAPTURE(phase);
	RecoverySimulation native; FrontendSession session(native, [] { return true; });
	FrontendLifecycle surface; REQUIRE(surface.Attach(1, {640, 400, 640, 400}));
	surface.SetFocused(true); REQUIRE(surface.CaptureAllowed());
	if (phase > 0) REQUIRE(session.Start());
	if (phase > 1) REQUIRE(session.BeginLandscape({SeedMode::Exact, 202512, 6, 6, 0, false}));
	if (phase == 3) { native.Complete(); REQUIRE(session.Pump()); REQUIRE(session.World()); }
	const auto pending = surface.Stamp();
	QuiesceAfterRendererFailure(phase ? &session : nullptr, surface);
	CHECK(surface.State() == SurfaceState::Failed); CHECK_FALSE(surface.CaptureAllowed());
	CHECK_FALSE(surface.Admit(pending));
	if (phase) { CHECK(session.CurrentPhase() == Phase::Stopping); CHECK_FALSE(session.World()); }
	if (phase == 2) {
		REQUIRE(native.cancellations == std::vector<GenerationTicket>{1});
		native.Complete(); CHECK_FALSE(session.Pump()); CHECK_FALSE(native.completed); CHECK_FALSE(session.World());
	} else CHECK(native.cancellations.empty());
	const auto stopped = surface.Stamp();
	QuiesceAfterRendererFailure(phase ? &session : nullptr, surface);
	CHECK(surface.Stamp().surface_generation == stopped.surface_generation);
	CHECK(native.cancellations.size() == (phase == 2 ? 1 : 0));
}

#if defined(WORLD3D_V2_M1_RECOVERY_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <thread>
#include <dlfcn.h>
#include "../3rdparty/nlohmann/json.hpp"
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/cocoa_wnd.h"
#include "../video/cocoa/world3d_frontend.h"
#include "../world3d/frontend/native_simulation.h"
#include "../world3d/frontend/launch_profile.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/landscape/landscape_scene.h"
#include "../openttd.h"
#include "../window_gui.h"
#include "../progress.h"
namespace {
void FaultNeed(bool ok, const std::string &message) { if (!ok) throw std::runtime_error(message); }
void FaultFocus(VideoDriver_Cocoa &driver)
{
	if (NSApp.isHidden) [NSApp unhide:nil];
	[NSApp activateIgnoringOtherApps:YES]; [driver.window makeKeyAndOrderFront:nil];
	const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while ((!NSApp.isActive || !driver.window.isKeyWindow) && std::chrono::steady_clock::now() < until) {
		NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:.01] inMode:NSDefaultRunLoopMode dequeue:YES];
		if (event) [NSApp sendEvent:event];
	}
	FaultNeed(NSApp.isActive && driver.window.isKeyWindow, "actual fault-test focus unavailable");
	std::string error; FaultNeed(driver.world3d_frontend->FocusChanged(true, error), error);
}
void FaultClick(VideoDriver_Cocoa &driver, uint32_t id)
{
	const auto scene = driver.world3d_frontend->Menu()->Scene(); FaultNeed(bool(scene), "fault UI scene missing");
	const auto item = std::find_if(scene->elements.begin(), scene->elements.end(), [=](const auto &e) { return e.id == id; });
	FaultNeed(item != scene->elements.end() && item->enabled, "fault control missing/disabled: " + std::to_string(id));
	const Vec3 p{(item->world_bounds.min.x + item->world_bounds.max.x) / 2, (item->world_bounds.min.y + item->world_bounds.max.y) / 2, item->world_bounds.max.z};
	const auto &m = scene->camera.matrices.view_projection.values;
	const double x = m[0]*p.x + m[4]*p.y + m[8]*p.z + m[12], y = m[1]*p.x + m[5]*p.y + m[9]*p.z + m[13], w = m[3]*p.x + m[7]*p.y + m[11]*p.z + m[15];
	const auto point = [driver.cocoaview convertPoint:NSMakePoint((x/w + 1)*scene->camera.extent.logical_width/2,
		driver.cocoaview.bounds.size.height - (1 - y/w)*scene->camera.extent.logical_height/2) toView:nil];
	for (auto type : {NSEventTypeLeftMouseDown, NSEventTypeLeftMouseUp}) {
		auto *event = [NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
		if (type == NSEventTypeLeftMouseDown) [driver.cocoaview mouseDown:event]; else [driver.cocoaview mouseUp:event];
	}
	std::string error; FaultNeed(driver.world3d_frontend->Present(error), error);
}
void FaultHoldRotate(VideoDriver_Cocoa &driver)
{
	for (auto type : {NSEventTypeRightMouseDown, NSEventTypeRightMouseDragged}) {
		const auto point = [driver.cocoaview convertPoint:NSMakePoint(type == NSEventTypeRightMouseDown ? 400 : 430, 300) toView:nil];
		auto *event = [NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
		if (type == NSEventTypeRightMouseDown) [driver.cocoaview rightMouseDown:event]; else [driver.cocoaview rightMouseDragged:event];
	}
}
}

TEST_CASE("native W38-005 renderer faults before menu during generation and in world", "[.world3d-native]")
{
	const char *scratch = std::getenv("TMPDIR"), *phase_value = std::getenv("OPENTTD_V2_FAULT_PHASE");
	REQUIRE(scratch); REQUIRE(phase_value); const std::string phase = phase_value;
	REQUIRE((phase == "boot" || phase == "generation" || phase == "world"));
	const auto witness_entry = reinterpret_cast<FaultMouseWitness *(*)()>(dlsym(RTLD_DEFAULT, "World3DTestMouseWitness"));
	REQUIRE(witness_entry); auto &mouse = *witness_entry();
	const std::filesystem::path executable = [NSBundle.mainBundle.executablePath fileSystemRepresentation];
	const auto media = executable.parent_path().parent_path()/"Resources/World3D/menu.pack.json";
	const auto withheld = std::filesystem::path(scratch)/"withheld-menu.pack.json";
	if (phase == "boot") std::filesystem::rename(media, withheld);
	std::vector<std::string> values{executable.string(), "-x", "-Q", "-c", std::string(scratch) + "/recovery.cfg", "-r", "800x600", "-v", "cocoa:no_threads", "-b", "32bpp-simple", "-s", "null", "-m", "null"};
	std::vector<std::string_view> args; for (const auto &value : values) args.push_back(value);
	std::atomic<bool> done{false}; std::string error; bool began = false, injected = false, observed_progress = false;
	uint64_t ticket = 0, epoch = 0, presents_at_fault = 0; uint32_t unlocks_at_fault = 0;
	bool quiesced = false, owner_retired = false;
	std::function<void()> on_unlock;
	const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(60);
	std::function<void()> on_owner;
	on_owner = [&] {
		try {
			FaultNeed(std::chrono::steady_clock::now() < until, "native fault journey timed out");
			auto &driver = *static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()); auto &front = *driver.world3d_frontend;
			if (!began) {
				FaultFocus(driver); FaultClick(driver, 200); FaultClick(driver, 507);
				FaultNeed(front.Menu()->CurrentPhase() == Phase::Generating, "fault journey did not begin generation"); began = true;
			} else {
				const auto progress = NativeSimulation().ReadProgress();
				const auto stats = front.Menu()->WorldStatistics();
				const bool generating = HasModalProgress() && progress.total && progress.percent && !progress.finished && !progress.aborted;
				const bool world = !HasModalProgress() && front.Menu()->CurrentPhase() == Phase::World && stats.render_batches && stats.ready_batches == stats.render_batches && !stats.pending_jobs;
				if ((phase == "generation" && generating) || (phase == "world" && world)) {
					observed_progress = generating; ticket = progress.ticket;
					if (world) {
						const auto accepted = front.Menu()->AcceptedWorld(); FaultNeed(bool(accepted), "fault world not accepted");
						ticket = accepted->ticket; epoch = accepted->snapshot->world_epoch; FaultHoldRotate(driver);
					}
					// Also stress native OS lock retirement, independent of the UI's logical drag.
					FaultNeed(driver.SetMouseLocked(true), "native fault pointer lock rejected");
					FaultNeed(mouse.locks > 0 && !mouse.associated, "native pointer interposition did not witness lock");
					unlocks_at_fault = mouse.unlocks; presents_at_fault = ProcessRenderGuard().Trace().native_presents;
					on_unlock = [&] {
						quiesced = front.Lifecycle().State() == SurfaceState::Failed && !front.Lifecycle().CaptureAllowed() &&
							front.Menu()->CurrentPhase() == Phase::Stopping && !front.Menu()->AcceptedWorld() && !front.UiFocused();
						World3DResourceCounts counts{}; World3DRuntimeFrameWitness frame{}; std::string reason;
						owner_retired = !front.Resources().GetResourceCounts(counts, reason) && !counts.generation && !counts.meshes && !counts.materials &&
							!counts.objects && !counts.instance_batches && !front.Resources().GetLastPresentWitness(frame, reason);
					};
					mouse.context = &on_unlock;
					mouse.on_unlock = [](void *context) { (*static_cast<std::function<void()> *>(context))(); };
					std::string reason; FaultNeed(front.Resources().SetActive(false, reason), reason);
					injected = true; return; // The original loop's next Paint must diagnose and retire.
				}
			}
			VideoDriver::GetInstance()->QueueOnMainThread(std::function<void()>(on_owner));
		} catch (const std::exception &e) { error = e.what(); HandleExitGameRequest(); }
	};
	std::thread observer([&] {
		while (!done) {
			if (phase != "boot" && (ProcessRenderGuard().Trace().native_presents >= 3 || std::chrono::steady_clock::now() > until)) {
				VideoDriver::GetInstance()->QueueOnMainThread(std::function<void()>(on_owner)); return;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	});
	const int result = openttd_main(args); done = true; observer.join(); mouse.on_unlock = nullptr; mouse.context = nullptr;
	if (phase == "boot") std::filesystem::rename(withheld, media);
	const auto progress = NativeSimulation().ReadProgress(); const auto trace = ProcessRenderGuard().Trace();
	const bool late_world = bool(NativeSimulation().TakeCompletedWorld());
	const bool released = mouse.associated && mouse.unlocks > unlocks_at_fault;
	std::ofstream receipt(std::filesystem::path(scratch).parent_path()/"recovery-result.json");
	receipt << nlohmann::json{{"schema", "openttd-v2-m1-recovery-1"}, {"phase", phase}, {"game_exit_code", result}, {"error", error},
		{"injected", injected}, {"observed_native_progress", observed_progress}, {"ticket", ticket}, {"epoch", epoch},
		{"native_ticks", trace.native_ticks}, {"native_presents", trace.native_presents}, {"presents_at_fault", presents_at_fault}, {"classic", trace.classic},
		{"launch_failed", LaunchFailed()}, {"late_world", late_world}, {"generation_aborted", progress.aborted},
		{"quiesced", quiesced}, {"owner_retired", owner_retired},
		{"os_locks", mouse.locks}, {"os_unlocks", mouse.unlocks}, {"os_unlocks_at_fault", unlocks_at_fault}, {"pointer_released", released}}.dump(2) << '\n';
	INFO(error); REQUIRE(error.empty()); CHECK(result == 1); CHECK(LaunchFailed());
	CHECK_FALSE(late_world); CHECK(ProcessRenderGuard().CheckNoClassicWork());
	if (phase == "boot") { CHECK(trace.native_presents == 0); CHECK(mouse.locks == 0); }
	else {
		CHECK(injected); CHECK(ticket > 0); CHECK(presents_at_fault >= 3); CHECK(released); CHECK(quiesced); CHECK(owner_retired);
		if (phase == "generation") { CHECK(observed_progress); CHECK(progress.aborted); CHECK(epoch == 0); }
		else { CHECK(epoch > 0); CHECK_FALSE(progress.aborted); }
	}
}
#endif
#endif
