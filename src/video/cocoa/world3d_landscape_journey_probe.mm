/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "../../world3d/coordinate.h"
#include "world3d_landscape_journey_probe.h"
#include "cocoa_v.h"
#include "cocoa_wnd.h"
#include "world3d_cocoa_view_adapter.h"
#include "../../world3d/world3d.h"
#include "../../world3d/landscape/vs1_preview.h"
#include "../../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../../settings_type.h"
#include "../../gfx_type.h"
#include "../../gfx_func.h"
#include "../../openttd.h"
#include "../../clear_map.h"
#include "../../tree_map.h"
#include "../../water_map.h"
#include "../../road_map.h"
#include "../../viewport_func.h"
#include "../../timer/timer_game_tick.h"
#include <mach/mach.h>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <cstdio>
#include "../../safeguards.h"

namespace {
double Now() {return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
double Cpu() {timespec t{};if(clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t)!=0)return -1;return double(t.tv_sec)+double(t.tv_nsec)*1e-9;}
uint64_t Rss() {mach_task_basic_info_data_t info{};mach_msg_type_number_t n=MACH_TASK_BASIC_INFO_COUNT;return task_info(mach_task_self(),MACH_TASK_BASIC_INFO,reinterpret_cast<task_info_t>(&info),&n)==KERN_SUCCESS?info.resident_size:0;}
enum class Phase {Disabled,Admission,Manual,Modes,Cycles,Mutations,Pointer,Soak,Done,Failed};
struct Probe {
	bool configured=false;Phase phase=Phase::Disabled;std::filesystem::path output;FILE *trace=nullptr;
	double started=0,phase_started=0,frame_cpu=0,last_present=0,action_time=0,soak_started=0;
	uint64_t baseline_rss=0,frames=0,classic_frames=0,action_frame=0,action_classic=0,mutation_revision=0;
	uint32_t switches=0,cycles=0,cycle_step=0,mutation=0,quiet=0,waypoint=0;
	uint32_t original_width=0,original_height=0;bool key_pending=false,original_active=false,capture_next=false,previous_capture=false;
	std::string saved_bookmark;World3D::Landscape::LandscapeSceneStats before;
	std::optional<World3D::CameraBookmark> stable_camera;

	std::vector<id> window_observers;
	bool fullscreen_entered=false,fullscreen_exited=false;
	double cycle_observed_at=0;uint32_t cycle_observed_step=UINT32_MAX;
	double route_requested_at=0,route_observed_at=0;
	World3DLandscapeJourneyClock route_clock;
	uint32_t pointer_sample=0,pointer_step=0;
	bool pointer_complete=false;
	double pointer_at=0;float pointer_yaw=0;
	std::vector<uint8_t> pointer_before;
	World3DRuntimeExtent pointer_extent{};
	~Probe(){for(id observer:window_observers) {[[NSNotificationCenter defaultCenter] removeObserver:observer];[observer release];}if(trace)std::fclose(trace);}
	void Write(std::string_view s) {if(trace && (std::fwrite(s.data(),1,s.size(),trace)!=s.size() || std::fflush(trace)!=0)) {_exit_game=true;phase=Phase::Failed;}}
	void Event(std::string_view name) {Write(fmt::format("{{\"type\":\"event\",\"event\":\"{}\",\"seconds\":{},\"switches\":{},\"cycles\":{}}}\n",name,Now(),switches,cycles));}
	void ObserveWindow(NSWindow *window) {
		if(!window_observers.empty())return;
		for(NSString *name in @[NSWindowWillEnterFullScreenNotification,NSWindowDidEnterFullScreenNotification,NSWindowWillExitFullScreenNotification,NSWindowDidExitFullScreenNotification]) {
			id observer=[[NSNotificationCenter defaultCenter] addObserverForName:name object:window queue:nil usingBlock:^(NSNotification *note) {
				if([note.name isEqualToString:NSWindowDidEnterFullScreenNotification])this->fullscreen_entered=true;
				if([note.name isEqualToString:NSWindowDidExitFullScreenNotification])this->fullscreen_exited=true;
				this->Write(fmt::format("{{\"type\":\"window_notification\",\"name\":\"{}\",\"seconds\":{},\"step\":{},\"cycles\":{}}}\n",note.name.UTF8String,Now(),this->cycle_step,this->cycles));
			}];
			window_observers.push_back([observer retain]);
		}
	}
	void Fail(std::string_view reason) {Write(fmt::format("{{\"type\":\"failure\",\"reason\":\"{}\",\"seconds\":{}}}\n",reason,Now()));phase=Phase::Failed;_exit_game=true;}
	void Configure() {
		if(configured)return;configured=true;const char *mode=std::getenv("OPENTTD_W09_029"),*directory=std::getenv("OPENTTD_W09_029_OUTPUT");
		if(!mode || std::string_view(mode)!="journey-v1")return;
		if(!directory) {Fail("missing output");return;}
		std::error_code error;output=std::filesystem::canonical(directory,error);
		if(error || !output.string().starts_with("/Volumes/PROJECTS_FILES/SOURCE_CODE/") || std::filesystem::exists(output/"journey.jsonl")) {Fail("output unavailable or already used");return;}
		trace=std::fopen((output/"journey.jsonl").c_str(),"wx");if(!trace) {Fail("trace open failed");return;}
		std::filesystem::create_directory(output/"screenshots",error);if(error) {Fail("screenshot directory rejected");return;}
		baseline_rss=Rss();started=phase_started=Now();phase=Phase::Admission;saved_bookmark=_settings_client.gui.world3d_camera_bookmarks[9];
		if(!baseline_rss) {Fail("RSS unavailable");return;}
		Write(fmt::format("{{\"type\":\"start\",\"seconds\":{},\"rss_baseline_bytes\":{},\"rss_baseline_kind\":\"pre_runtime_boot_upper_bound_includes_native_load\",\"gpu_timer\":null}}\n",started,baseline_rss));
	}
	bool Key(VideoDriver_Cocoa *driver) {
		NSEvent *event=[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSMakePoint(0,0) modifierFlags:NSEventModifierFlagControl timestamp:0 windowNumber:driver->window.windowNumber context:nil characters:@"" charactersIgnoringModifiers:@"" isARepeat:NO keyCode:99];
		if(!event)return false;[NSApp postEvent:event atStart:NO];return true;
	}
	bool Pointer(VideoDriver_Cocoa *driver,NSEventType type,float dx) {
		const NSRect bounds=[driver->cocoaview bounds];
		const NSPoint point=[driver->cocoaview convertPoint:NSMakePoint(bounds.size.width*.5+dx,bounds.size.height*.5) toView:nil];
		NSEvent *event=[NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:[NSProcessInfo processInfo].systemUptime windowNumber:driver->window.windowNumber context:nil eventNumber:0 clickCount:1 pressure:type==NSEventTypeRightMouseUp?0:1];
		if(!event)return false;[NSApp postEvent:event atStart:NO];return true;
	}
	void Camera(VideoDriver_Cocoa *driver,World3D::CameraBookmark camera) {
		route_requested_at=Now();
		if(!World3D::IsActive())return;
		const auto tile=TileXY(uint32_t(camera.target.x),uint32_t(camera.target.z));camera.target.y=TileHeight(tile)*World3D::Coordinate::HEIGHT_SCALE;
		const auto encoded=World3D::EncodeCameraBookmark(camera);const NSRect bounds=[driver->cocoaview bounds];
		if(!encoded || bounds.size.height<=0) {Fail("camera rejected");return;}
		_settings_client.gui.world3d_camera_bookmarks[9]=*encoded;
		if(!World3D::HandleBookmarkKeypress(WKC_CTRL|WKC_ALT|'9',float(bounds.size.width/bounds.size.height),false))Fail("camera bookmark route rejected");
	}
	void Screenshot(VideoDriver_Cocoa *driver,std::string_view label) {
		std::vector<uint8_t> rgba;World3DRuntimeExtent extent{};std::string error;
		if(!driver->world3d_runtime_owner->ReadbackRGBA8(rgba,extent,error)) {Fail("composite readback rejected");return;}
		NSBitmapImageRep *bitmap=[[NSBitmapImageRep alloc] initWithBitmapDataPlanes:nil pixelsWide:extent.width pixelsHigh:extent.height bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:size_t(extent.width)*4 bitsPerPixel:32];
		if(!bitmap) {Fail("PNG allocation failed");return;}
		std::copy(rgba.begin(),rgba.end(),bitmap.bitmapData);NSData *data=[bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
		const auto path=output/"screenshots"/(std::string(label)+".png");const bool ok=data && [data writeToFile:[NSString stringWithUTF8String:path.c_str()] atomically:YES];[bitmap release];
		if(!ok) {Fail("PNG write failed");return;}previous_capture=true;
		Write(fmt::format("{{\"type\":\"capture\",\"label\":\"{}\",\"width\":{},\"height\":{},\"seconds\":{}}}\n",label,extent.width,extent.height,Now()));
	}
};
Probe &Data(){static Probe probe;return probe;}
}

void TickWorld3DLandscapeJourney(VideoDriver_Cocoa *driver)
{
	auto &p=Data();p.Configure();if(p.phase==Phase::Disabled || p.phase==Phase::Failed || p.phase==Phase::Done)return;
	if(![NSThread isMainThread] || !driver || driver->world3d_runtime_failed) {p.Fail("native renderer failed");return;}
	const double now=Now();if(now-p.started>1000) {p.Fail("journey watchdog");return;}
	if(p.phase==Phase::Admission) {
		if(!World3D::Landscape::vs1_preview.Active() || !driver->world3d_runtime_owner)return;
		if(!p.key_pending && !World3D::IsActive() && driver->window.isKeyWindow) {if(!p.Key(driver))p.Fail("initial CtrlF3 rejected");p.key_pending=true;}
		return;
	}
	if(p.phase==Phase::Manual) {
		if(!std::filesystem::exists(p.output/"start-soak"))return;
		if(!World3D::IsActive()) {if(!p.key_pending) {p.action_frame=p.frames;p.key_pending=true;if(!p.Key(driver))p.Fail("resume Voxel rejected");}return;}
		if(p.key_pending && p.frames<=p.action_frame)return;
		std::filesystem::remove(p.output/"start-soak");p.phase=Phase::Modes;p.phase_started=now;p.key_pending=false;p.original_active=World3D::IsActive();p.Event("manual_phase_finished");
	}
	if(p.phase==Phase::Modes) {
		if(now-p.phase_started>90) {p.Fail("mode sequence timeout");return;}
		if(p.key_pending && World3D::IsActive()!=p.original_active && (World3D::IsActive()?p.frames>p.action_frame:p.classic_frames>p.action_classic)) {++p.switches;p.key_pending=false;p.Event("mode_switch");}
		if(p.switches==20) {const NSRect bounds=[driver->cocoaview bounds];p.phase=Phase::Cycles;p.phase_started=now;p.cycle_step=0;p.original_width=uint32_t(bounds.size.width);p.original_height=uint32_t(bounds.size.height);return;}
		if(!p.key_pending && now-p.action_time>.3) {p.original_active=World3D::IsActive();p.action_frame=p.frames;p.action_classic=p.classic_frames;p.action_time=now;p.key_pending=true;if(!p.Key(driver))p.Fail("mode CtrlF3 rejected");}
	}
	if(p.phase==Phase::Cycles) {
		p.ObserveWindow(driver->window);
		if(p.cycle_step!=p.cycle_observed_step || now-p.cycle_observed_at>=1) {
			p.Write(fmt::format("{{\"type\":\"window_step\",\"seconds\":{},\"step\":{},\"cycles\":{},\"frames\":{},\"action_frame\":{},\"fullscreen\":{},\"miniaturized\":{},\"key\":{},\"logical\":[{},{}]}}\n",now,p.cycle_step,p.cycles,p.frames,p.action_frame,(driver->window.styleMask&NSWindowStyleMaskFullScreen)!=0,bool(driver->window.isMiniaturized),bool(driver->window.isKeyWindow),[driver->cocoaview bounds].size.width,[driver->cocoaview bounds].size.height));
			p.cycle_observed_step=p.cycle_step;p.cycle_observed_at=now;
		}
		if(now-p.phase_started>120) {p.Fail("window cycle timeout");return;}
		const bool fullscreen=(driver->window.styleMask & NSWindowStyleMaskFullScreen)!=0;
		switch(p.cycle_step) {
			case 0: if(!driver->ChangeResolution(std::max(640u,p.original_width-80),std::max(400u,p.original_height-40))) {p.Fail("resize rejected");return;}p.action_frame=p.frames;p.cycle_step=1;break;
			case 1: if(p.frames<p.action_frame+2)return;p.fullscreen_entered=false;if(!driver->ToggleFullscreen(true)) {p.Fail("fullscreen rejected");return;}p.action_frame=p.frames;p.cycle_step=2;break;
			case 2: if(!World3DLandscapeJourneyFullscreenReady(true,fullscreen,p.fullscreen_entered) || p.frames<p.action_frame+2)return;p.fullscreen_exited=false;if(!driver->ToggleFullscreen(false)) {p.Fail("window return rejected");return;}p.action_frame=p.frames;p.cycle_step=3;break;
			case 3: if(!World3DLandscapeJourneyFullscreenReady(false,fullscreen,p.fullscreen_exited) || p.frames<p.action_frame+2)return;[driver->window miniaturize:nil];p.action_time=now;p.cycle_step=4;break;
			case 4: if(!driver->window.isMiniaturized || now-p.action_time<.3)return;[driver->window deminiaturize:nil];[NSApp activateIgnoringOtherApps:YES];[driver->window makeKeyAndOrderFront:nil];p.action_frame=p.frames;p.cycle_step=5;break;
			case 5: if(driver->window.isMiniaturized || !driver->window.isKeyWindow || p.frames<p.action_frame+2)return;if(!driver->ChangeResolution(p.original_width,p.original_height)) {p.Fail("size restore rejected");return;}++p.cycles;p.Event("window_cycle");p.cycle_step=0;p.phase_started=now;if(p.cycles==10) {p.phase=Phase::Mutations;p.phase_started=now;p.quiet=0;}break;
		}
	}
	if(p.phase==Phase::Soak) {
		const auto focus=World3D::GetStrategyKeyboardFocus();
		const bool active=driver->window.isKeyWindow && !driver->window.isMiniaturized && focus.viewport_active && !focus.edit_box_focused && !focus.modal_open;
		const bool previous=p.route_clock.Active();
		if(!p.route_clock.Observe(now,active)) {p.Fail("invalid route clock");return;}
		if(previous!=active)p.Event(active?"route_resumed":"route_paused");
	}
}

void BeginWorld3DLandscapeJourneyFrame(VideoDriver_Cocoa *driver)
{
	auto &p=Data();if(p.phase==Phase::Disabled || p.phase==Phase::Failed || p.phase==Phase::Done)return;p.frame_cpu=Cpu();if(p.frame_cpu<0) {p.Fail("CPU clock unavailable");return;}
	if(p.phase==Phase::Soak && p.route_clock.Active()) {const auto camera=World3DLandscapeJourneyCamera(std::min(600.0,p.route_clock.Elapsed()));if(camera)p.Camera(driver,*camera);}
	if(p.phase!=Phase::Mutations)return;
	constexpr std::array<std::pair<uint32_t,uint32_t>,4> sites{{{272,272},{112,256},{256,264},{264,256}}};
	if(p.mutation>=4) {
		p.Camera(driver,*World3DLandscapeJourneyCamera(0));
		const auto viewport=World3D::GetNativeStrategyViewport();const auto frame=viewport?World3D::GetStrategyFrameCamera(*viewport):std::nullopt;
		if(!frame || !World3DLandscapeJourneyPoseMatches({frame->camera.target,frame->camera.yaw,frame->camera.pitch,frame->camera.distance},0,.05f))return;
		[NSApp activateIgnoringOtherApps:YES];[driver->window makeKeyAndOrderFront:nil];
		if(!p.pointer_complete) {p.phase=Phase::Pointer;p.phase_started=Now();return;}
		p.phase=Phase::Soak;p.soak_started=Now();p.route_clock.Observe(p.soak_started,true);p.Event("soak_begin");return;
	}
	const auto [x,y]=sites[p.mutation];p.Camera(driver,{{float(x),0,float(y)},45,55,12});
	if(p.mutation_revision || !driver->world3d_landscape_runtime)return;
	const auto stats=driver->world3d_landscape_runtime->Statistics();if(stats.pending_jobs || stats.ready_batches!=stats.render_batches) {p.quiet=0;return;}
	const auto viewport=World3D::GetNativeStrategyViewport();const auto frame=viewport?World3D::GetStrategyFrameCamera(*viewport):std::nullopt;if(!frame) {p.Fail("mutation camera missing");return;}
	const World3D::CameraBookmark pose{frame->camera.target,frame->camera.yaw,frame->camera.pitch,frame->camera.distance};
	const auto same=[](const auto &a,const auto &b){return std::tie(a.target.x,a.target.y,a.target.z,a.yaw,a.pitch,a.distance)==std::tie(b.target.x,b.target.y,b.target.z,b.yaw,b.pitch,b.distance);};
	if(!p.stable_camera || !same(*p.stable_camera,pose)) {p.stable_camera=pose;p.quiet=0;return;}
	if(++p.quiet<4)return;p.before=stats;const auto root=World3D::Snapshot::LatestTickSnapshot();if(!root) {p.Fail("mutation root missing");return;}
	p.action_time=Now();p.mutation_revision=root->revision;const auto tile=TileXY(x,y);
	if(p.mutation==0) {if(TileHeight(tile)!=8) {p.Fail("terrain input drift");return;}SetTileHeight(tile,9);}
	if(p.mutation==1) {if(!IsTileType(tile,TileType::Water)) {p.Fail("water input drift");return;}MakeClear(tile,ClearGround::Grass,3);}
	if(p.mutation==2) {auto bits=GetRoadBits(tile,RoadTramType::Road);if(bits.Test(RoadBit::NE))bits.Reset(RoadBit::NE);else bits.Set(RoadBit::NE);SetRoadBits(tile,bits,RoadTramType::Road);}
	if(p.mutation==3) {if(GetTreeCount(tile)!=1) {p.Fail("tree input drift");return;}AddTreeCount(tile,1);}
	MarkTileDirtyByTile(tile);p.Event("native_mutation");
}

void PresentWorld3DLandscapeJourneyFrame(VideoDriver_Cocoa *driver)
{
	auto &p=Data();if(p.phase==Phase::Disabled || p.phase==Phase::Failed || p.phase==Phase::Done || !driver->world3d_landscape_runtime)return;
	const double finished_cpu=Cpu(),now=Now();const uint64_t rss=Rss();if(finished_cpu<0 || !rss) {p.Fail("native measurement unavailable");return;}
	const double cpu_ms=(finished_cpu-p.frame_cpu)*1000;World3DRuntimeFrameWitness witness{};World3DRuntimeMetalDeviceWitness device{};std::string error;
	if(!driver->world3d_runtime_owner->GetLastPresentWitness(witness,error) || witness.engine!=1 || witness.native_windows!=1 || witness.active!=1) {p.Fail("present witness rejected");return;}
	driver->world3d_runtime_owner->GetLastPresentMetalDeviceWitness(device,error);++p.frames;const auto stats=driver->world3d_landscape_runtime->Statistics();
	const double frame_ms=p.last_present?(now-p.last_present)*1000:0;p.last_present=now;
	const bool focused=driver->window.isKeyWindow && !driver->window.isMiniaturized;
	const bool soak=p.phase==Phase::Soak && p.route_clock.Active() && focused;
	p.Write(fmt::format("{{\"type\":\"frame\",\"seconds\":{},\"soak\":{},\"elapsed\":{},\"diagnostic\":{},\"cpu_ms\":{},\"frame_ms\":{},\"rss_bytes\":{},\"gpu_bytes\":{},\"generation\":{},\"present\":{},\"ready\":{},\"batches\":{},\"pending\":{},\"resident\":{},\"terrain_builds\":{},\"uploads\":{},\"charged_upload_bytes\":{},\"trees\":{},\"water_faces\":{},\"road_faces\":{},\"logical\":[{},{}]}}\n",now,soak,soak?now-p.soak_started:0,p.previous_capture,cpu_ms,frame_ms,Rss(),device.available?fmt::format("{}",device.current_allocated_size):"null",witness.generation,witness.present_sequence,stats.ready_batches,stats.render_batches,stats.pending_jobs,stats.detailed_resident,stats.terrain_builds,stats.uploads,stats.frame_uploaded_bytes,stats.tree_instances,stats.water_faces,stats.road_faces,uint32_t([driver->cocoaview bounds].size.width),uint32_t([driver->cocoaview bounds].size.height)));
	p.previous_capture=false;if(stats.render_batches>256 || stats.detailed_resident>256) {p.Fail("residency bound");return;}
	const auto viewport=World3D::GetNativeStrategyViewport();const auto camera=viewport?World3D::GetStrategyFrameCamera(*viewport):std::nullopt;
	if(!camera) {p.Fail("presented camera missing");return;}
	if(soak && now-p.route_observed_at>=1) {
		p.route_observed_at=now;
		const NSRect bounds=[driver->cocoaview bounds];
		const auto desired=World3D::GetStrategyCameraState(float(bounds.size.width/bounds.size.height));
		const auto focus=World3D::GetStrategyKeyboardFocus();
		p.Write(fmt::format("{{\"type\":\"route_diagnostic\",\"seconds\":{},\"elapsed\":{},\"request_age\":{},\"key\":{},\"miniaturized\":{},\"viewport_active\":{},\"edit\":{},\"modal\":{},\"desired\":{}}}\n",now,now-p.soak_started,now-p.route_requested_at,bool(driver->window.isKeyWindow),bool(driver->window.isMiniaturized),focus.viewport_active,focus.edit_box_focused,focus.modal_open,desired?fmt::format("[{}, {}, {}, {}]",desired->target.x,desired->target.y,desired->target.z,desired->yaw):"null"));
	}
	p.Write(fmt::format("{{\"type\":\"camera\",\"seconds\":{},\"soak\":{},\"focused\":{},\"elapsed\":{},\"target\":[{},{},{}],\"yaw\":{},\"pitch\":{},\"distance\":{}}}\n",now,soak,focused,soak?std::min(600.0,p.route_clock.Elapsed()):0,camera->camera.target.x,camera->camera.target.y,camera->camera.target.z,camera->camera.yaw,camera->camera.pitch,camera->camera.distance));
	if(p.phase==Phase::Admission && !stats.pending_jobs && stats.ready_batches==stats.render_batches && stats.render_batches) {p.phase=Phase::Manual;p.key_pending=false;p.Event("manual_ready");p.Screenshot(driver,"initial");}
	if(p.phase==Phase::Mutations && p.mutation_revision && stats.source_revision>p.mutation_revision) {
		bool done=true;for(size_t i=0;i<4;++i) {const bool required=p.mutation==0?i==0:p.mutation==1?i<=1:p.mutation==2?i==2:i==3;if(required)done&=stats.component_uploads[i]>p.before.component_uploads[i];else if(stats.component_builds[i]!=p.before.component_builds[i] || stats.component_uploads[i]!=p.before.component_uploads[i]) {p.Fail("unrelated mutation component work");return;}}
		if(done && !stats.pending_jobs) {const double ms=(now-p.action_time)*1000;p.Write(fmt::format("{{\"type\":\"mutation\",\"domain\":{},\"latency_ms\":{},\"latency_kind\":\"accepted_mutation_to_present_submission\",\"tick\":{}}}\n",p.mutation,ms,TimerGameTick::counter));p.Screenshot(driver,fmt::format("mutation-{}",p.mutation));++p.mutation;p.mutation_revision=0;p.quiet=0;p.stable_camera.reset();if(ms>27+1000.0/60) {p.Fail("native mutation latency");return;}}
	}
	if(p.phase==Phase::Pointer) {
		if(now-p.phase_started>30) {p.Fail("pointer sequence timeout");return;}
		if(!focused) {p.Fail("pointer test lost focus");return;}
		const float dx=p.pointer_sample%2?-8:8;
		if(p.pointer_step==0) {
			std::string error;
			if(!driver->world3d_runtime_owner->ReadbackRGBA8(p.pointer_before,p.pointer_extent,error) || !p.Pointer(driver,NSEventTypeRightMouseDown,0)) {p.Fail("pointer baseline/down rejected");return;}
			p.pointer_yaw=camera->camera.yaw;p.action_frame=p.frames;p.pointer_step=1;
		} else if(p.pointer_step==1 && p.frames>=p.action_frame+2) {
			if(!World3D::IsMouseCaptured()) {p.Fail("pointer down did not capture camera");return;}
			p.pointer_at=Now();if(!p.Pointer(driver,NSEventTypeRightMouseDragged,dx)) {p.Fail("pointer drag rejected");return;}p.pointer_step=2;
		} else if(p.pointer_step==2) {
			const float yaw_error=std::abs(std::remainder(camera->camera.yaw-p.pointer_yaw-dx*.25f,360.0f));
			if(yaw_error>.05f) {if(now-p.pointer_at>.5)p.Fail("queued pointer did not rotate camera");return;}
			std::vector<uint8_t> after;World3DRuntimeExtent extent{};std::string error;
			if(!driver->world3d_runtime_owner->ReadbackRGBA8(after,extent,error) || extent.width!=p.pointer_extent.width || extent.height!=p.pointer_extent.height) {p.Fail("pointer changed-frame readback rejected");return;}
			const double latency=(Now()-p.pointer_at)*1000;size_t changed=0;
			for(uint32_t y=extent.height/4;y<extent.height*3/4 && changed<=8192;++y)for(uint32_t x=extent.width/4;x<extent.width*3/4 && changed<=8192;++x) {
				const size_t offset=(size_t(y)*extent.width+x)*4;
				changed+=!std::equal(after.begin()+offset,after.begin()+offset+3,p.pointer_before.begin()+offset);
			}
			if(changed<=8192) {p.Fail("pointer preview pixels did not change");return;}
			p.Write(fmt::format("{{\"type\":\"pointer\",\"sample\":{},\"latency_ms\":{},\"changed_world_pixels\":{},\"yaw_error\":{},\"kind\":\"queued_RMB_drag_to_GPU_completed_changed_frame\"}}\n",p.pointer_sample,latency,changed,yaw_error));
			if(!p.Pointer(driver,NSEventTypeRightMouseUp,dx)) {p.Fail("pointer up rejected");return;}p.pointer_step=3;p.action_frame=p.frames;
		} else if(p.pointer_step==3 && p.frames>=p.action_frame+2) {
			if(World3D::IsMouseCaptured()) {p.Fail("pointer up retained capture");return;}
			p.pointer_step=0;if(++p.pointer_sample==20) {p.pointer_before=std::vector<uint8_t>{};p.pointer_complete=true;p.phase=Phase::Mutations;}
		}
	}
	if(soak) {
		if(!World3DLandscapeJourneyPoseMatches({camera->camera.target,camera->camera.yaw,camera->camera.pitch,camera->camera.distance},std::min(600.0,p.route_clock.Elapsed()))) {p.Fail("actual camera does not follow contract route");return;}
		constexpr std::array<double,5> capture_times{0,120,240,420,600};
		if(p.waypoint<capture_times.size() && p.route_clock.Elapsed()>=capture_times[p.waypoint] && !stats.pending_jobs) {p.Screenshot(driver,fmt::format("soak-{}",p.waypoint));++p.waypoint;}
		if(p.route_clock.Elapsed()>=600 && p.waypoint==5) {p.Event("soak_complete");p.phase=Phase::Done;_exit_game=true;}
	}
}

void ClassicWorld3DLandscapeJourneyFrame()
{
	auto &p=Data();if(p.trace && !World3D::IsActive()) {++p.classic_frames;p.Event("classic_completed");}
}

void FinishWorld3DLandscapeJourney(VideoDriver_Cocoa *driver)
{
	auto &p=Data();if(!p.trace || !_exit_game)return;World3DRuntimeCleanupWitness cleanup{};std::string error;
	const bool clean=driver->world3d_runtime_owner && driver->world3d_runtime_owner->GetLastCleanupWitness(cleanup,error) && cleanup.destroy_completed && cleanup.library_close_completed && !cleanup.engine && !cleanup.renderer_children;
	p.Write(fmt::format("{{\"type\":\"finish\",\"soak_complete\":{},\"cleanup\":{},\"frames\":{},\"seconds\":{}}}\n",p.phase==Phase::Done,clean,p.frames,Now()));
	_settings_client.gui.world3d_camera_bookmarks[9]=p.saved_bookmark;
}
