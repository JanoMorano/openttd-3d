/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "world3d_frontend_probe.h"
#include "../../world3d/ui/scene.h"
#include "cocoa_v.h"
#include "cocoa_wnd.h"
#include "cocoa_keys.h"
#include "../../openttd.h"
#include "../../world3d/frontend/native_simulation.h"
#include "../../world3d/frontend/render_guard.h"
#include "../../world3d/frontend/launch_profile.h"
#include "../../world3d/landscape/landscape_scene.h"
#include "../../3rdparty/nlohmann/json.hpp"
#include <filesystem>
#include <fstream>
namespace {
using namespace World3D;
using namespace World3D::Frontend;
using json = nlohmann::json;
void Need(bool ok, const char *reason) { if (!ok) throw std::runtime_error(reason); }
struct Probe {
	std::filesystem::path output;
	json trace{{"schema",1},{"result","running"},{"captures",json::array()},{"inputs",json::array()}};
	std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	uint64_t last_present = 0;
	unsigned step = 0, deleted = 0;
	bool progress_saved = false, finished = false;
	bool visual = false;
	bool construction = false;
	unsigned construction_step = 0, construction_point = 0;
	uint64_t before_revision = 0, before_terrain = 0;
	uint64_t before_displayed = 0;
	Picking::PickTile construction_tile{};
	unsigned climate = 0, yaw = 0;
	explicit Probe(const char *path) : output(path)
	{
		const char *flag=std::getenv("OPENTTD_V2_VISUAL_CAPTURE"); this->visual=flag && std::string_view(flag)=="1";
		if(this->visual) { this->trace["mode"]="visual-matrix"; this->trace["progresses"]=json::array(); this->trace["worlds"]=json::array(); }
		const char *construction=std::getenv("OPENTTD_V2_CONSTRUCTION"); this->construction=construction && std::string_view(construction)=="1";
		Need(!this->construction || !this->visual,"probe modes are mutually exclusive");
		if (this->construction) this->trace["mode"]="construction";
		const auto base = std::filesystem::canonical(std::filesystem::current_path()/"build/v2");
		const auto physical = std::filesystem::canonical(this->output);
		const auto relative = physical.lexically_relative(base);
		Need(this->output.is_absolute() && this->output.lexically_normal() == physical && !relative.empty() && *relative.begin() != ".." && physical != base && std::filesystem::is_directory(physical),"probe directory outside physical build/v2");
		Need(!std::filesystem::exists(this->output/"trace.json"),"probe trace already exists");
	}
	void Save()
	{
		this->trace["classic"] = ProcessRenderGuard().Trace().classic;
		std::ofstream file(this->output/"trace.json.tmp"); file << this->trace.dump(2) << '\n'; file.close();
		Need(bool(file),"probe trace write failed"); std::filesystem::rename(this->output/"trace.json.tmp",this->output/"trace.json");
	}
	void Capture(VideoDriver_Cocoa &driver, const char *name, const World3DProbeFrame &frame)
	{
		auto &front = *driver.world3d_frontend; std::vector<uint8_t> pixels; World3DRuntimeExtent extent{}; std::string error;
		Need(front.Resources().ReadbackRGBA8(pixels,extent,error),"probe Metal readback failed");
		json diagnostic;
		if(this->visual) {
			World3DVisualCapture capture; if(!front.Resources().CaptureVisual(capture,error)) throw std::runtime_error(error);
			Need(capture.colour==pixels && capture.ids.width==extent.width && capture.ids.height==extent.height,"visual capture changed actual frame");
			const auto save=[&](const std::string &suffix,const auto &data) {
				std::ofstream file(this->output/(std::string(name)+suffix),std::ios::binary); file.write(reinterpret_cast<const char *>(data.data()),data.size()*sizeof(data[0])); file.close(); Need(bool(file),"visual buffer write failed");
			};
			save(".colour.rgba",capture.colour); save(".ids.rgba",capture.ids.rgba); save(".depth.f32",capture.depth);
			json keys=json::array(); for(const auto &key:capture.ids.table.Keys()) keys.push_back({uint32_t(key.object.category),key.object.authoritative_id,std::to_string(key.object.generation),uint32_t(key.layer)});
			diagnostic={{"width",extent.width},{"height",extent.height},{"generation",capture.generation},{"present_sequence",capture.present_sequence},{"reverse_depth",capture.reverse_depth},{"keys",std::move(keys)}};
			const auto scene=front.Menu()->Scene(); Need(bool(scene),"visual capture lacks presented camera");
			diagnostic["scene_revision"]=std::to_string(scene->stamp.scene_revision);
			const auto selected_view=World3D::UI::CaptureSceneView(*scene,front.Menu()->WorldView()); Need(bool(selected_view),"visual capture lacks presented world camera"); const auto &view=*selected_view;
			diagnostic["camera"]={{"position",{view.position.x,view.position.y,view.position.z}},{"target",{view.target.x,view.target.y,view.target.z}},{"fov",view.vertical_fov}};
		}
		unsigned char *planes[5]{pixels.data(),nullptr,nullptr,nullptr,nullptr};
		NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:planes pixelsWide:extent.width pixelsHigh:extent.height bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO colorSpaceName:NSDeviceRGBColorSpace bitmapFormat:NSBitmapFormatAlphaNonpremultiplied bytesPerRow:extent.width*4 bitsPerPixel:32];
		Need(bitmap != nil,"probe bitmap failed"); NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
		const auto file = std::string(name)+".png"; const auto path = (this->output/file).string();
		const bool saved = png && [png writeToFile:[NSString stringWithUTF8String:path.c_str()] atomically:YES]; [bitmap release]; Need(saved,"probe PNG save failed");
		const auto world = front.Menu()->AcceptedWorld();
		this->trace["captures"].push_back({{"name",name},{"file",file},{"focused",frame.focused},{"presents",frame.presents},{"ticks",frame.ticks},
			{"phase",uint8_t(front.Menu()->CurrentPhase())},{"ticket",world?world->ticket:0},{"epoch",world?world->snapshot->world_epoch:0}});
		if(this->visual) this->trace["captures"].back()["visual"]=std::move(diagnostic);
		this->Save();
	}
	void Click(VideoDriver_Cocoa &driver, uint32_t id)
	{
		Need(World3DProbeAllowsControl(id,this->construction),"probe action denied"); const auto scene = driver.world3d_frontend->Menu()->Scene(); Need(bool(scene),"probe click without presented scene");
		const auto item = std::find_if(scene->elements.begin(),scene->elements.end(),[=](const auto &e) { return e.id==id && e.enabled; }); Need(item!=scene->elements.end(),"probe control missing or unavailable");
		const Vec3 p{(item->world_bounds.min.x+item->world_bounds.max.x)/2,(item->world_bounds.min.y+item->world_bounds.max.y)/2,item->world_bounds.max.z}; const auto &m = scene->camera.matrices.view_projection.values;
		const double x=m[0]*p.x+m[4]*p.y+m[8]*p.z+m[12],y=m[1]*p.x+m[5]*p.y+m[9]*p.z+m[13],w=m[3]*p.x+m[7]*p.y+m[11]*p.z+m[15];
		Need(std::isfinite(w) && w>0,"probe control behind camera");
		const auto point = [driver.cocoaview convertPoint:NSMakePoint((x/w+1)*scene->camera.extent.logical_width/2,driver.cocoaview.bounds.size.height-(1-y/w)*scene->camera.extent.logical_height/2) toView:nil];
		for (auto type : {NSEventTypeLeftMouseDown,NSEventTypeLeftMouseUp}) {
			NSEvent *event = [NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
			if (type==NSEventTypeLeftMouseDown) [driver.cocoaview mouseDown:event]; else [driver.cocoaview mouseUp:event];
		}
		this->trace["inputs"].push_back({{"kind","click"},{"control",id},{"route","AppKit callback"},{"presents",this->last_present}}); this->Save();
	}
	void Key(VideoDriver_Cocoa &driver, unsigned short code, NSString *text, bool shift=false)
	{
		Need(code==QZ_ESCAPE || code==QZ_HOME || code==QZ_DELETE || code==QZ_2 || (this->visual && code==QZ_e && shift),"probe key denied");
		for (auto type : {NSEventTypeKeyDown,NSEventTypeKeyUp}) {
			NSEvent *event = [NSEvent keyEventWithType:type location:NSZeroPoint modifierFlags:shift?NSEventModifierFlagShift:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:driver.window.windowNumber context:nil characters:text charactersIgnoringModifiers:text isARepeat:NO keyCode:code];
			if (type==NSEventTypeKeyDown) [driver.cocoaview keyDown:event]; else [driver.cocoaview keyUp:event];
		}
		this->trace["inputs"].push_back({{"kind","key"},{"key",code},{"shift",shift},{"route","AppKit callback"},{"presents",this->last_present}}); this->Save();
	}
	void ConstructionPointer(VideoDriver_Cocoa &driver, bool click)
	{
		Need(this->construction && this->construction_point<5,"probe construction pointer denied");
		const double x=320+40*this->construction_point, y=360;
		const auto point=[driver.cocoaview convertPoint:NSMakePoint(x,driver.cocoaview.bounds.size.height-y) toView:nil];
		for (auto type : click ? std::vector<NSEventType>{NSEventTypeLeftMouseDown,NSEventTypeLeftMouseUp} : std::vector<NSEventType>{NSEventTypeMouseMoved}) {
			NSEvent *event=[NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:click?1:0 pressure:click?1:0];
			if (type==NSEventTypeLeftMouseDown) [driver.cocoaview mouseDown:event];
			else if (type==NSEventTypeLeftMouseUp) [driver.cocoaview mouseUp:event];
			else [driver.cocoaview mouseMoved:event];
		}
		this->trace["inputs"].push_back({{"kind","pointer"},{"action",click?"click":"move"},{"x",x},{"y",y},{"route","AppKit callback"},{"presents",this->last_present}}); this->Save();
	}
	static uint64_t TerrainHash(const Snapshot::WorldSnapshot &root)
	{
		uint64_t hash=14695981039346656037ULL;
		for (const auto &[key,chunk] : *root.chunks) for (const auto &tile : *chunk.terrain) { (void)key; hash=(hash^tile.base_height)*1099511628211ULL; hash=(hash^tile.slope)*1099511628211ULL; }
		return hash;
	}
	bool ConstructionTick(VideoDriver_Cocoa &driver,const World3DProbeFrame &frame)
	{
		auto &menu=*driver.world3d_frontend->Menu(); const auto root=menu.AcceptedWorld()->snapshot;
		switch (this->construction_step) {
			case 0: this->Capture(driver,"world",frame); this->Click(driver,8301); ++this->construction_step; break;
			case 1: Need(menu.LandscapeTool().kind==LandscapeTool::Raise,"native toolbar selection missing"); this->ConstructionPointer(driver,false); ++this->construction_step; break;
			case 2: {
				const auto query=menu.ConstructionEstimate();
				if (!query || query->disposition!=ConstructionDisposition::Estimated) {
					Need(++this->construction_point<5,"no valid native raise target in five candidates"); this->ConstructionPointer(driver,false); break;
				}
				this->Capture(driver,"construction-preview",frame); this->before_revision=root->revision; this->before_terrain=TerrainHash(*root);
				Need(bool(menu.ConstructionTarget()),"native construction target missing"); this->construction_tile=*menu.ConstructionTarget();
				this->before_displayed=menu.DisplayedTerrainHash(this->construction_tile); Need(this->before_displayed!=0,"construction target is not displayed");
				this->ConstructionPointer(driver,true); Need(menu.ConstructionCommits()==1,"construction command was not submitted exactly once");
				Need(menu.LastConstruction() && menu.LastConstruction()->disposition==ConstructionDisposition::Executed,"native construction failed"); ++this->construction_step; break;
			}
			case 3: if (root->revision>this->before_revision && TerrainHash(*root)!=this->before_terrain && menu.DisplayedTerrainHash(this->construction_tile) && menu.DisplayedTerrainHash(this->construction_tile)!=this->before_displayed) {
				this->trace["construction"]={{"beforeRevision",this->before_revision},{"afterRevision",root->revision},{"commits",menu.ConstructionCommits()},{"disposition",int(menu.LastConstruction()->disposition)},{"terrainChanged",true},
					{"beforeDisplayed",std::to_string(this->before_displayed)},{"afterDisplayed",std::to_string(menu.DisplayedTerrainHash(this->construction_tile))},{"target",{this->construction_tile.x,this->construction_tile.y}}};
				this->Capture(driver,"construction-edited",frame); this->Key(driver,QZ_ESCAPE,@""); ++this->construction_step;
			} break;
			case 4:
				Need(menu.CurrentPhase()==Phase::World && menu.LandscapeTool().kind==LandscapeTool::None && menu.ConstructionCommits()==1,"Escape cancellation or exactly-once invariant failed");
				this->trace["construction"]["canceled"]=true; this->Capture(driver,"construction-canceled",frame); this->Key(driver,QZ_ESCAPE,@""); return true;
		}
		return false;
	}
	void VisualTick(VideoDriver_Cocoa &driver,const World3DProbeFrame &frame)
	{
		auto &menu=*driver.world3d_frontend->Menu(); const auto phase=menu.CurrentPhase();
		if(phase==Phase::Generating && !this->progress_saved) {
			const auto p=NativeSimulation().ReadProgress();
			if(p.ticket && p.percent>0 && p.percent<100 && !p.finished && !p.aborted && !p.error) {
				this->trace["progresses"].push_back({{"climate",this->climate},{"ticket",p.ticket},{"stage",p.stage},{"percent",p.percent},{"finished",false}});
				this->Capture(driver,("progress-c"+std::to_string(this->climate)).c_str(),frame); this->progress_saved=true;
			}
		}
		switch(this->step) {
			case 0: this->Capture(driver,"menu",frame); this->Click(driver,200); ++this->step; break;
			case 1: if(menu.Page()==UI::DialogPage::Generation) {
				this->Click(driver,this->climate?501:504); ++this->step;
			} break;
			case 2: this->Capture(driver,("generation-form-c"+std::to_string(this->climate)).c_str(),frame); this->Click(driver,505); ++this->step; break;
			case 3: this->Key(driver,QZ_HOME,@""); ++this->step; break;
			case 4: this->Key(driver,QZ_DELETE,@""); if(++this->deleted==16) ++this->step; break;
			case 5: this->Key(driver,QZ_2,@"202512"); ++this->step; break;
			case 6: this->Click(driver,507); ++this->step; break;
			case 7: if(phase==Phase::World) {
				const auto stats=menu.WorldStatistics(); if(!stats.render_batches || stats.ready_batches!=stats.render_batches || stats.pending_jobs) break;
				const auto world=menu.AcceptedWorld(); Need(this->progress_saved && world && world->snapshot,"visual world lacks actual progress/root");
				Need(world->snapshot->presentation && world->snapshot->presentation->climate==this->climate && world->resolved_seed==202512,"visual generated climate/seed differs from requested matrix");
				if(!this->yaw) this->trace["worlds"].push_back({{"climate",world->snapshot->presentation->climate},{"ticket",world->ticket},{"epoch",world->snapshot->world_epoch},{"seed",world->resolved_seed},{"width",world->snapshot->width},{"height",world->snapshot->height}});
				this->Capture(driver,("world-c"+std::to_string(this->climate)+"-y"+std::to_string(this->yaw)).c_str(),frame);
				if(++this->yaw<4) for(unsigned i=0;i<18;++i) this->Key(driver,QZ_e,@"e",true);
				else { this->Key(driver,QZ_ESCAPE,@""); ++this->step; }
			} break;
			case 8: if(phase==Phase::Menu) {
				this->Capture(driver,("returned-menu-c"+std::to_string(this->climate)).c_str(),frame);
				if(++this->climate<4) { this->progress_saved=false; this->yaw=0; this->deleted=0; this->Click(driver,200); this->step=1; }
				else { this->Click(driver,204); ++this->step; }
			} break;
			case 9: if(menu.Page()==UI::DialogPage::Settings) { this->Capture(driver,"settings",frame); this->Key(driver,QZ_ESCAPE,@""); ++this->step; } break;
			case 10: if(phase==Phase::Menu && menu.Page()==UI::DialogPage::None) {
				this->Capture(driver,"final-menu",frame); this->Click(driver,205); Need(_exit_game,"visual ordinary Quit not delivered");
				this->trace["result"]="complete"; this->Save(); this->finished=true;
			} break;
			default: Need(false,"invalid visual stage");
		}
	}
	void Tick(VideoDriver_Cocoa &driver)
	{
		if (this->finished) return;
		Need(std::chrono::steady_clock::now()-this->start<std::chrono::seconds(this->visual?110:45),"probe native journey timeout or missing focus");
		const auto actual = ProcessRenderGuard().Trace(); const World3DProbeFrame frame{NSApp.isActive && driver.window.isKeyWindow && !driver.window.isMiniaturized,actual.native_ticks,actual.native_presents,actual.classic};
		Need(bool(ProcessRenderGuard().CheckNoClassicWork()),"probe observed Classic work");
		if (!World3DProbeCanAct(true,frame) || frame.presents<=this->last_present) return; this->last_present=frame.presents;
		auto &menu = *driver.world3d_frontend->Menu(); const auto phase = menu.CurrentPhase();
		Need(phase!=Phase::Error && phase!=Phase::Stopping,"probe frontend failed or stopped early");
		if(this->visual) { this->VisualTick(driver,frame); return; }
		if (phase==Phase::Generating && !this->progress_saved) {
			const auto p = NativeSimulation().ReadProgress();
			if (p.ticket && p.percent>0 && p.percent<100 && !p.finished && !p.aborted && !p.error) {
				this->trace["progress"]={{"ticket",p.ticket},{"stage",p.stage},{"percent",p.percent},{"completed",p.completed},{"total",p.total},{"finished",p.finished}};
				this->Capture(driver,"progress",frame); this->progress_saved=true;
			}
		}
		switch (this->step) {
			case 0: if (phase==Phase::Menu && menu.Page()==UI::DialogPage::None) { this->Capture(driver,"menu",frame); this->Click(driver,200); ++this->step; } break;
			case 1: if (menu.Page()==UI::DialogPage::Generation) { this->Capture(driver,"generation-form",frame); this->Click(driver,504); ++this->step; } break;
			case 2: this->Click(driver,505); ++this->step; break;
			case 3: this->Key(driver,QZ_HOME,@""); ++this->step; break;
			case 4: this->Key(driver,QZ_DELETE,@""); if (++this->deleted==16) ++this->step; break;
			case 5: this->Key(driver,QZ_2,@"202512"); ++this->step; break;
			case 6: this->Click(driver,507); ++this->step; break;
			case 7: if (phase==Phase::World) {
				const auto stats=menu.WorldStatistics(); if (!stats.render_batches || stats.ready_batches!=stats.render_batches || stats.pending_jobs) break;
				Need(this->progress_saved,"probe missed real generation progress"); const auto world=menu.AcceptedWorld(); Need(world && world->ticket && world->snapshot && world->snapshot->world_epoch,"probe accepted world identity missing");
				this->trace["world"]={{"ticket",world->ticket},{"epoch",world->snapshot->world_epoch},{"seed",world->resolved_seed}};
				if (this->construction) { if (this->ConstructionTick(driver,frame)) ++this->step; break; }
				this->Capture(driver,"world",frame); this->Key(driver,QZ_ESCAPE,@""); ++this->step;
			} break;
			case 8: if (phase==Phase::Menu && menu.Page()==UI::DialogPage::None) { this->Capture(driver,"returned-menu",frame); this->Click(driver,204); ++this->step; } break;
			case 9: if (menu.Page()==UI::DialogPage::Settings) { this->Capture(driver,"settings",frame); this->Key(driver,QZ_ESCAPE,@""); ++this->step; } break;
			case 10: if (phase==Phase::Menu && menu.Page()==UI::DialogPage::None) {
				this->Capture(driver,"final-menu",frame); this->Click(driver,205); Need(_exit_game,"probe ordinary menu Quit was not delivered");
				this->trace["result"]="complete"; this->Save(); this->finished=true;
			} break;
			default: Need(false,"probe invalid stage");
		}
	}
};
}
void TickWorld3DFrontendProbe(VideoDriver_Cocoa &driver)
{
	const char *path = std::getenv("OPENTTD_V2_JOURNEY"); if (!path || !*path) return;
	static std::unique_ptr<Probe> probe;
	try {
		if (!probe) { probe=std::make_unique<Probe>(path); [NSApp activateIgnoringOtherApps:YES]; [driver.window makeKeyAndOrderFront:nil]; }
		probe->Tick(driver);
	} catch (const std::exception &e) {
		if (probe) { probe->trace["result"]="fail";probe->trace["reason"]=e.what();probe->finished=true; try {probe->Save();} catch (...) {} }
		RecordLaunchFailure(e.what()); HandleExitGameRequest();
	}
}
