/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../video/cocoa/world3d_resource_counts.h"

TEST_CASE("W38-003 stale native resource replies cannot masquerade as a current empty menu")
{
	const World3DResourceCounts current{7, 0, 0, 0, 0};
	CHECK(World3DResourceCountsAdmitted(current, 7));
	CHECK_FALSE(World3DResourceCountsAdmitted(current, 8));
	CHECK_FALSE(World3DResourceCountsAdmitted(current, 0));
	CHECK_FALSE(World3DResourceCountsAdmitted({}, 0));
	CHECK_FALSE(World3DResourceCountsAdmitted({}, 7));
}

#if defined(WORLD3D_V2_M1_LIFECYCLE_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include <mach/mach.h>
#include <atomic>
#include <filesystem>
#include <fstream>
#include <thread>
#include "../3rdparty/nlohmann/json.hpp"
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/cocoa_wnd.h"
#include "../video/cocoa/cocoa_keys.h"
#include "../video/cocoa/world3d_frontend.h"
#include "../video/cocoa/world3d_cocoa_surface.h"
#include "../world3d/frontend/native_simulation.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/landscape/landscape_scene.h"
#include "../openttd.h"
#include "../window_gui.h"
#include "../progress.h"
namespace {
using namespace World3D;
using namespace World3D::Frontend;
using Json = nlohmann::json;
void LifeNeed(bool ok, const std::string &message) { if (!ok) throw std::runtime_error(message); }
void LifePaint(World3DFrontend &front) { std::string error; LifeNeed(front.Present(error), error); }
void LifeEvents()
{
	NSEvent *event = [NSApp nextEventMatchingMask:NSEventMaskAny untilDate:[NSDate dateWithTimeIntervalSinceNow:.01] inMode:NSDefaultRunLoopMode dequeue:YES];
	if (event) [NSApp sendEvent:event];
}
void LifeFocus(VideoDriver_Cocoa &driver)
{
	if (NSApp.isHidden) [NSApp unhide:nil];
	[NSApp activateIgnoringOtherApps:YES]; [driver.window makeKeyAndOrderFront:nil];
	const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(2);
	while ((!NSApp.isActive || !driver.window.isKeyWindow) && std::chrono::steady_clock::now() < until) LifeEvents();
	LifeNeed(NSApp.isActive && driver.window.isKeyWindow, "actual lifecycle focus unavailable");
	std::string error; LifeNeed(driver.world3d_frontend->FocusChanged(true,error),error);
}
void LifeClick(VideoDriver_Cocoa &driver, uint32_t id)
{
	const auto scene = driver.world3d_frontend->Menu()->Scene(); LifeNeed(bool(scene),"lifecycle UI scene missing");
	const auto item = std::find_if(scene->elements.begin(),scene->elements.end(),[=](const auto &e) { return e.id == id; });
	LifeNeed(item != scene->elements.end() && item->enabled,"lifecycle control missing/disabled: " + std::to_string(id));
	const Vec3 p{(item->world_bounds.min.x+item->world_bounds.max.x)/2,(item->world_bounds.min.y+item->world_bounds.max.y)/2,item->world_bounds.max.z};
	const auto &m = scene->camera.matrices.view_projection.values;
	const double x=m[0]*p.x+m[4]*p.y+m[8]*p.z+m[12], y=m[1]*p.x+m[5]*p.y+m[9]*p.z+m[13], w=m[3]*p.x+m[7]*p.y+m[11]*p.z+m[15];
	const auto point = [driver.cocoaview convertPoint:NSMakePoint((x/w+1)*scene->camera.extent.logical_width/2,
		driver.cocoaview.bounds.size.height-(1-y/w)*scene->camera.extent.logical_height/2) toView:nil];
	for (auto type : {NSEventTypeLeftMouseDown,NSEventTypeLeftMouseUp}) {
		auto *event = [NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
		if (type == NSEventTypeLeftMouseDown) [driver.cocoaview mouseDown:event]; else [driver.cocoaview mouseUp:event];
	}
	LifePaint(*driver.world3d_frontend);
}
void LifeKey(VideoDriver_Cocoa &driver, unsigned short code, NSString *text, NSEventType type = NSEventTypeKeyDown)
{
	auto *event = [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber context:nil characters:text charactersIgnoringModifiers:text isARepeat:NO keyCode:code];
	if (type == NSEventTypeKeyDown) [driver.cocoaview keyDown:event]; else [driver.cocoaview keyUp:event];
}
void LifeTap(VideoDriver_Cocoa &driver, unsigned short code, NSString *text)
{
	LifeKey(driver,code,text); LifeKey(driver,code,text,NSEventTypeKeyUp); LifePaint(*driver.world3d_frontend);
}
void LifeMouse(VideoDriver_Cocoa &driver, NSEventType type, double x=400, double y=300)
{
	const auto point = [driver.cocoaview convertPoint:NSMakePoint(x,driver.cocoaview.bounds.size.height-y) toView:nil];
	auto *event = [NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:0 windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
	switch (type) {
		case NSEventTypeRightMouseDown: [driver.cocoaview rightMouseDown:event]; break;
		case NSEventTypeRightMouseDragged: [driver.cocoaview rightMouseDragged:event]; break;
		case NSEventTypeRightMouseUp: [driver.cocoaview rightMouseUp:event]; break;
		case NSEventTypeOtherMouseDown: [driver.cocoaview otherMouseDown:event]; break;
		case NSEventTypeOtherMouseDragged: [driver.cocoaview otherMouseDragged:event]; break;
		case NSEventTypeOtherMouseUp: [driver.cocoaview otherMouseUp:event]; break;
		default: LifeNeed(false,"unsupported lifecycle mouse event");
	}
}
bool LifeSameView(const UI::UiView &a, const UI::UiView &b)
{
	const auto equal=[](Vec3 x, Vec3 y) { return x.x==y.x && x.y==y.y && x.z==y.z; };
	return equal(a.position,b.position) && equal(a.target,b.target) && a.vertical_fov == b.vertical_fov;
}
bool LifeSameCounts(const World3DResourceCounts &a, const World3DResourceCounts &b)
{
	return a.meshes == b.meshes && a.materials == b.materials && a.objects == b.objects && a.instance_batches == b.instance_batches;
}
uint64_t LifeRss()
{
	mach_task_basic_info_data_t info{}; mach_msg_type_number_t size = MACH_TASK_BASIC_INFO_COUNT;
	LifeNeed(task_info(mach_task_self(),MACH_TASK_BASIC_INFO,reinterpret_cast<task_info_t>(&info),&size) == KERN_SUCCESS,"current RSS unavailable");
	return info.resident_size;
}
struct LifecycleJourney {
	enum class Step { Boot, Cancel, Drain, Generate, World, FocusIdle, Resize, Fullscreen, Windowed, Return, Idle, Done } step = Step::Boot;
	Json config, trace = Json::array();
	uint32_t cycle = 0, scale;
	uint64_t rss_baseline = 0, previous_ticket = 0, previous_epoch = 0, ticket = 0, epoch = 0, native_window = 0, native_view = 0;
	World3DResourceCounts menu_baseline{};
	UI::UiView idle_view{};
	bool first_request = true;
	uint32_t fullscreen_enter_events = 0, fullscreen_exit_events = 0;
	std::chrono::steady_clock::time_point surface_change{};
	void Sample(World3DFrontend &front, const char *phase)
	{
		std::string error; World3DResourceCounts counts{}; World3DRuntimeMetalDeviceWitness metal{}; World3DRuntimeFrameWitness frame{};
		LifeNeed(front.Resources().GetResourceCounts(counts,error),error);
		LifeNeed(counts.generation == front.Lifecycle().Stamp().surface_generation,"resource snapshot from stale surface");
		LifeNeed(front.Resources().GetLastPresentWitness(frame,error) && World3DValidateVoxelResources(frame,counts.generation,true),error);
		LifeNeed(front.Resources().GetLastPresentMetalDeviceWitness(metal,error) && metal.available,"actual Metal allocation unavailable");
		const auto rss = LifeRss(); if (!rss_baseline) rss_baseline = rss;
		const auto metrics = World3DReadCocoaViewMetrics(reinterpret_cast<void *>(native_view));
		const bool reference_extent = metrics.logical_width <= config.at("memory_reference_logical").at(0).get<uint32_t>() &&
			metrics.logical_height <= config.at("memory_reference_logical").at(1).get<uint32_t>();
		trace.push_back({{"cycle",cycle},{"phase",phase},{"surface_generation",counts.generation},{"ticket",ticket},{"epoch",epoch},
			{"meshes",counts.meshes},{"materials",counts.materials},{"objects",counts.objects},{"instance_batches",counts.instance_batches},
			{"logical",{metrics.logical_width,metrics.logical_height}},{"drawable",{metrics.drawable_width,metrics.drawable_height}},{"backing_scale",metrics.backing_scale},
			{"rss_bytes",rss},{"rss_baseline_bytes",rss_baseline},{"metal_bytes",metal.current_allocated_size},{"memory_reference_extent",reference_extent},{"present_sequence",frame.present_sequence},
			{"fullscreen_enter_events",fullscreen_enter_events},{"fullscreen_exit_events",fullscreen_exit_events}});
		LifeNeed(rss <= rss_baseline + config.at("incremental_rss_limit_bytes").get<uint64_t>(),"lifecycle incremental RSS exceeds V2-N05");
		LifeNeed(!reference_extent || metal.current_allocated_size <= config.at("metal_limit_bytes").get<uint64_t>(),"lifecycle Metal allocations exceed reference V2-N05");
		LifeNeed(bool(ProcessRenderGuard().CheckNoClassicWork()),"lifecycle ran Classic work");
	}
	void Begin(VideoDriver_Cocoa &driver)
	{
		LifeClick(driver,200); LifeClick(driver,501);
		if (first_request) { LifeClick(driver,504); first_request=false; }
		LifeClick(driver,505); LifeTap(driver,QZ_HOME,@"");
		for (int i=0;i<16;++i) LifeTap(driver,QZ_DELETE,@"");
		LifeTap(driver,QZ_2,@"202512"); LifeClick(driver,507);
		LifeNeed(driver.world3d_frontend->Menu()->CurrentPhase() == Phase::Generating,"desktop Generate failed");
	}
	bool Settled(World3DFrontend &front)
	{
		if (HasModalProgress() || front.Menu()->CurrentPhase() != Phase::World) return false;
		const auto stats=front.Menu()->WorldStatistics();
		return stats.render_batches && stats.ready_batches == stats.render_batches && !stats.pending_jobs;
	}
	void WorldIdentity(World3DFrontend &front)
	{
		const auto accepted=front.Menu()->AcceptedWorld();
		LifeNeed(accepted && accepted->ticket == ticket && accepted->snapshot->world_epoch == epoch,"surface/focus replaced accepted world");
	}
	void ReleasedPan(VideoDriver_Cocoa &driver)
	{
		auto &front=*driver.world3d_frontend; WorldIdentity(front);
		const auto view=front.Menu()->Scene()->view;
		LifeMouse(driver,NSEventTypeOtherMouseDragged,490,340); LifeMouse(driver,NSEventTypeOtherMouseUp,490,340); LifePaint(front);
		LifeNeed(LifeSameView(view,front.Menu()->Scene()->view),"surface transition retained held pan");
	}
	void Tick()
	{
		auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()); auto &front=*driver.world3d_frontend;
		std::string error;
		if (step == Step::Boot) {
			LifeFocus(driver); native_window=reinterpret_cast<uintptr_t>(driver.window); native_view=reinterpret_cast<uintptr_t>(driver.cocoaview);
			LifePaint(front); Sample(front,"boot");
			LifeNeed(front.Resources().GetResourceCounts(menu_baseline,error),error);
			const auto metrics=World3DReadCocoaViewMetrics(driver.cocoaview);
			LifeNeed(metrics.backing_scale == scale && metrics.drawable_width == metrics.logical_width*scale && metrics.drawable_height == metrics.logical_height*scale,
				"requested backing " + std::to_string(scale) + " unavailable; actual " + std::to_string(metrics.backing_scale));
			World3DResourceCounts rejected{};
			bool denied=false;
			std::thread foreign([&] { denied=!front.Resources().GetResourceCounts(rejected,error); }); foreign.join();
			LifeNeed(denied,"foreign thread admitted native resource read");
			LifeNeed(rejected.generation == 0,"rejected read retained stale counts"); Begin(driver); step=Step::Cancel; return;
		}
		if (step == Step::Cancel) {
			const auto progress=NativeSimulation().ReadProgress();
			LifeNeed(!progress.finished && !progress.error,"lifecycle missed actual cancellable generation");
			if (!HasModalProgress() || !progress.total || !progress.percent) return;
			LifePaint(front); Sample(front,"native-progress-cancel"); LifeClick(driver,601); step=Step::Drain; return;
		}
		if (step == Step::Drain || step == Step::Return) {
			if (HasModalProgress()) return;
			LifePaint(front); const auto stats=front.Menu()->WorldStatistics();
			LifeNeed(front.Menu()->CurrentPhase() == Phase::Menu && !front.Menu()->AcceptedWorld() && !front.Menu()->Scene()->stamp.world_epoch && !stats.render_batches && !stats.pending_jobs,"retired/cancelled world escaped into menu");
			World3DResourceCounts counts{}; LifeNeed(front.Resources().GetResourceCounts(counts,error),error);
			LifeNeed(LifeSameCounts(counts,menu_baseline),"native resources did not return to initial menu baseline");
			Sample(front,step == Step::Drain ? "cancelled-menu" : "returned-menu");
			if (step == Step::Drain) step=Step::Generate;
			else { idle_view=front.Menu()->Scene()->view; step=Step::Idle; }
			return;
		}
		if (step == Step::Generate) { Begin(driver); step=Step::World; return; }
		if (step == Step::World) {
			if (!Settled(front)) return;
			const auto accepted=front.Menu()->AcceptedWorld(); LifeNeed(bool(accepted),"settled lifecycle world absent");
			ticket=accepted->ticket; epoch=accepted->snapshot->world_epoch;
			LifeNeed(ticket > previous_ticket && epoch > previous_epoch && accepted->resolved_seed == config.at("seed").get<uint32_t>(),"restart reused stale world identity or wrong seed");
			previous_ticket=ticket; previous_epoch=epoch; Sample(front,"settled-world");
			World3DResourceCounts live{}; LifeNeed(front.Resources().GetResourceCounts(live,error),error);
			LifeNeed(live.meshes>0 && live.instance_batches>0 && !LifeSameCounts(live,menu_baseline),"native live counters do not observe actual world allocations");
			LifeMouse(driver,NSEventTypeRightMouseDown); LifeMouse(driver,NSEventTypeRightMouseDragged,430,280); LifePaint(front);
			LifeKey(driver,QZ_w,@"w"); LifePaint(front); [NSApp hide:nil];
			const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(2);
			while (driver.window.isKeyWindow && std::chrono::steady_clock::now()<until) LifeEvents();
			LifeNeed(!driver.window.isKeyWindow,"actual focus loss unavailable"); LifeNeed(front.FocusChanged(false,error),error);
			const auto lost=front.Menu()->Scene()->view; LifeMouse(driver,NSEventTypeRightMouseDragged,470,240);
			LifeFocus(driver); LifeMouse(driver,NSEventTypeRightMouseDragged,500,220); LifeMouse(driver,NSEventTypeRightMouseUp,500,220);
			LifePaint(front); LifeNeed(LifeSameView(lost,front.Menu()->Scene()->view),"focus loss retained held camera input");
			idle_view=lost; step=Step::FocusIdle; return;
		}
		if (step == Step::FocusIdle) {
			LifePaint(front); LifeNeed(LifeSameView(idle_view,front.Menu()->Scene()->view),"focus recovery retained held keyboard motion");
			LifeKey(driver,QZ_w,@"w",NSEventTypeKeyUp); WorldIdentity(front); Sample(front,"focus-release");
			LifeMouse(driver,NSEventTypeOtherMouseDown); [driver.window setContentSize:NSMakeSize(cycle%2 ? 800 : 900,cycle%2 ? 600 : 650)];
			LifeNeed(front.SurfaceChanged(error),error); surface_change=std::chrono::steady_clock::now(); step=Step::Resize; return;
		}
		if (step == Step::Resize || step == Step::Fullscreen || step == Step::Windowed) {
			if (step == Step::Fullscreen && !fullscreen_enter_events) return;
			if (step == Step::Windowed && !fullscreen_exit_events) return;
			if (std::chrono::steady_clock::now()-surface_change<std::chrono::milliseconds(700) || !driver.window.isKeyWindow || !Settled(front)) return;
			LifeNeed(reinterpret_cast<uintptr_t>(driver.window)==native_window && reinterpret_cast<uintptr_t>(driver.cocoaview)==native_view,"native host/window identity replaced");
			if (step != Step::Resize) LifeNeed(bool(driver.window.styleMask & NSWindowStyleMaskFullScreen) == (step == Step::Fullscreen),"actual fullscreen state mismatch");
			ReleasedPan(driver); Sample(front,step == Step::Resize ? "resize-release" : step == Step::Fullscreen ? "fullscreen-release" : "windowed-release");
			if (cycle == 0 && step != Step::Windowed) {
				LifeMouse(driver,NSEventTypeOtherMouseDown); LifeNeed(driver.ToggleFullscreen(step == Step::Resize),"native fullscreen toggle rejected");
				surface_change=std::chrono::steady_clock::now(); step=step == Step::Resize ? Step::Fullscreen : Step::Windowed; return;
			}
			LifeTap(driver,QZ_ESCAPE,@""); step=Step::Return; return;
		}
		if (step == Step::Idle) {
			LifePaint(front); LifeNeed(LifeSameView(idle_view,front.Menu()->Scene()->view),"released navigation continued moving menu");
			if (++cycle == config.at("cycles_per_profile").get<uint32_t>()) { LifeClick(driver,205); step=Step::Done; }
			else { Begin(driver); step=Step::Cancel; }
		}
	}
};
}

TEST_CASE("native W38-003 ten-cycle desktop lifecycle actual backing resources focus resize fullscreen", "[.world3d-native]")
{
	const char *scratch=std::getenv("TMPDIR"), *scale=std::getenv("OPENTTD_V2_LIFECYCLE_SCALE"); REQUIRE(scratch); REQUIRE(scale);
	std::ifstream input(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"tests/data/world3d/v2/m1-lifecycle.json");
	LifecycleJourney journey; input >> journey.config; journey.scale=std::stoul(scale); REQUIRE((journey.scale==1 || journey.scale==2));
	auto *journey_pointer=&journey;
	id enter_observer=[NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidEnterFullScreenNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
		if (reinterpret_cast<uintptr_t>(note.object)==journey_pointer->native_window) ++journey_pointer->fullscreen_enter_events;
	}];
	id exit_observer=[NSNotificationCenter.defaultCenter addObserverForName:NSWindowDidExitFullScreenNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
		if (reinterpret_cast<uintptr_t>(note.object)==journey_pointer->native_window) ++journey_pointer->fullscreen_exit_events;
	}];
	std::vector<std::string> values{[NSBundle.mainBundle.executablePath fileSystemRepresentation],"-x","-Q","-c",std::string(scratch)+"/lifecycle.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null"};
	std::vector<std::string_view> args; for (const auto &value:values) args.push_back(value);
	std::atomic<bool> done{false}; std::string error;
	const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(journey.config.at("timeout_seconds").get<int>());
	std::function<void()> on_owner;
	on_owner=[&] {
		try {
			LifeNeed(std::chrono::steady_clock::now()<until,"native lifecycle timeout"); journey.Tick();
			if (journey.step!=LifecycleJourney::Step::Done) VideoDriver::GetInstance()->QueueOnMainThread(std::function<void()>(on_owner));
		} catch (const std::exception &e) { error=e.what(); HandleExitGameRequest(); }
	};
	std::thread observer([&] {
		while (!done) {
			if (ProcessRenderGuard().Trace().native_presents>=3 || std::chrono::steady_clock::now()>until) {
				VideoDriver::GetInstance()->QueueOnMainThread(std::function<void()>(on_owner)); return;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	});
	const int result=openttd_main(args); done=true; observer.join();
	[NSNotificationCenter.defaultCenter removeObserver:enter_observer]; [NSNotificationCenter.defaultCenter removeObserver:exit_observer];
	std::ofstream receipt(std::filesystem::path(scratch).parent_path()/"lifecycle-result.json");
	receipt << Json{{"schema","openttd-v2-m1-lifecycle-result-1"},{"expected_backing",journey.scale},{"cycles",journey.cycle},{"exit_code",result},{"complete",journey.step==LifecycleJourney::Step::Done},{"error",error},{"trace",journey.trace}}.dump(2) << '\n';
	INFO(error); CHECK(result==0); REQUIRE(error.empty()); CHECK(journey.step==LifecycleJourney::Step::Done);
	CHECK(journey.cycle==journey.config.at("cycles_per_profile").get<uint32_t>()); CHECK(ProcessRenderGuard().ValidateNativeRun());
}
#endif
