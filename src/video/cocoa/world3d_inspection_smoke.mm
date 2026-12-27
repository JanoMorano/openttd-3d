/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "../../os/macosx/macos_objective_c.h"
#include "world3d_inspection_smoke.h"
#include "cocoa_v.h"
#include "cocoa_wnd.h"
#include "../../world3d/world3d.h"
#include "../../world3d/picking/selection_focus.h"
#include "../../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../../window_func.h"
#include "../../window_gui.h"
#include "../../gfx_func.h"
#include "../../company_gui.h"
#include "../../company_base.h"
#include "../../company_func.h"
#include "../../zoom_func.h"
#include "../../tile_map.h"
#include "../../town_map.h"
#include "../../object_base.h"
#include "../../object_type.h"
#include "../../depot_map.h"
#include "../../vehicle_base.h"
#include "../../station_base.h"
#include "../../transparency.h"
#include "../../screenshot_type.h"
#include "../../openttd.h"
#include <cstdio>
#include <unistd.h>
#include "../../safeguards.h"
namespace {
using namespace World3D;using namespace World3D::Picking;
double Now() {return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();}
struct Target {std::string name;RenderObjectKey key;Bounds3 bounds;PickTile tile;WindowClass window;uint32_t id;};
enum class Step {Await,Prepare,Hover,Click,TintOff,TintOn,Window,Keyboard,KeyboardCheck,Overlap,OverlapCheck,Finish};
struct Probe {
	Step step=Step::Await;double since=Now(),last_click=-INFINITY;bool entered=false,done=false,vehicles=false,wait_logged=false;
	std::vector<Target> targets;size_t index=0;uint64_t present=0;Backend::DrawablePoint pointer{};
	std::vector<std::string> observations;std::optional<RenderObjectKey> keyboard;
	std::pair<WindowClass,uint32_t> keyboard_window{WindowClass::LandInfo,0};
	std::vector<Colour> tinted;
	int diagnostic=-1;
};
Probe &State() {static Probe p;return p;}
void Trace(const std::string &text) {std::fwrite(text.data(),1,text.size(),stderr);std::fflush(stderr);}
void Advance(Step step,uint64_t present) {auto &p=State();p.step=step;p.since=Now();p.present=present;p.wait_logged=false;Trace(fmt::format("W10-017 step={} target={} present={}\n",unsigned(step),p.index,present));}
void Record(std::string_view name,bool pass) {State().observations.push_back(fmt::format("{{\"check\":\"{}\",\"pass\":{}}}",name,pass));}
void Finish(bool pass,std::string_view reason) {
	auto &p=State();if(p.done)return;p.done=true;
	std::string body=fmt::format("{{\"schema_version\":1,\"task\":\"W10-017\",\"result\":\"{}\",\"reason\":\"{}\",\"pid\":{},\"normal_exit_requested\":true,\"observations\":[",pass?"pass":"fail",reason,getpid());
	for(size_t i=0;i<p.observations.size();++i) {if(i)body+=",";body+=p.observations[i];}body+="]}\n";
	const auto path=fmt::format("{}/result.json",std::getenv("OUTPUT"));
	if(FILE *file=std::fopen(path.c_str(),"wb")) {std::fwrite(body.data(),1,body.size(),file);std::fclose(file);}
	std::fwrite(body.data(),1,body.size(),stdout);std::fflush(nullptr);_exit_game=true;
}
bool Check(std::string_view name,bool pass) {Record(name,pass);if(!pass)Finish(false,name);return pass;}
uint64_t Presented(VideoDriver_Cocoa *driver) {
	World3DRuntimeFrameWitness witness{};std::string error;
	return driver->world3d_runtime_owner && driver->world3d_runtime_owner->GetLastPresentWitness(witness,error) && witness.active && witness.native_windows==1 && witness.native_window_identity && witness.generation?witness.present_sequence:0;
}
bool Image(VideoDriver_Cocoa *driver,std::string_view name,std::vector<Colour> *copy=nullptr) {
	std::vector<Colour> pixels;Dimension size{};if(!driver->CaptureComposedViewport(pixels,size) || !size.width || !size.height || pixels.size()!=size_t(size.width)*size.height)return false;
	const auto &providers=ProviderManager<ScreenshotProvider>::GetProviders();const auto png=std::ranges::find(providers,"png",&ScreenshotProvider::GetName);if(png==providers.end())return false;
	const bool written=(*png)->MakeImage(fmt::format("{}/{}.png",std::getenv("OUTPUT"),name),[&](void *data,uint y,uint pitch,uint n) {for(uint row=0;row<n;++row)std::copy_n(pixels.data()+size_t(y+row)*size.width,size.width,static_cast<Colour *>(data)+size_t(row)*pitch);},size.width,size.height,32,nullptr);
	if(written && copy)*copy=std::move(pixels);return written;
}
void Click(Backend::DrawablePoint point) {
	_cursor.UpdateCursorPosition(point.x,point.y);_cursor.in_window=true;_left_button_down=true;_left_button_clicked=false;HandleMouseEvents();
	_left_button_down=false;_left_button_clicked=false;HandleMouseEvents();State().last_click=Now();
}
unsigned Count(WindowClass type,uint32_t id) {unsigned count=0;for(const auto *w:Window::Iterate())count+=w->window_class==type && w->window_number==id;return count;}
std::pair<WindowClass,uint32_t> ExpectedKeyboardWindow(RenderObjectKey key) {
	switch(key.category) {
		case RenderObjectCategory::Vehicle:return {WindowClass::VehicleView,key.authoritative_id};
		case RenderObjectCategory::Industry:return {WindowClass::IndustryView,key.authoritative_id};
		case RenderObjectCategory::Station:return {WindowClass::StationView,key.authoritative_id};
		case RenderObjectCategory::House:return {WindowClass::TownView,GetTownIndex(TileIndex{key.authoritative_id}).base()};
		case RenderObjectCategory::Object: {const auto *o=Object::GetIfValid(ObjectID{key.authoritative_id});if(o && o->type==OBJECT_HQ)return {WindowClass::Company,GetTileOwner(o->location.tile).base()};break;}
		case RenderObjectCategory::Tile:if(IsDepotTile(TileIndex{key.authoritative_id}))return {WindowClass::VehicleDepot,key.authoritative_id};break;
		default:break;
	}return {WindowClass::LandInfo,0};
}
bool BuildTargets(World3DLandscapeRuntime &runtime) {
	auto &targets=State().targets;const auto &frame=runtime.InspectionFrame();
	if(!frame.source || frame.source->width!=512 || frame.source->height!=512)return false;
	for(const auto &mesh:frame.meshes)for(size_t face=0;face<mesh->faces.size();++face) {
		const auto &f=mesh->faces[face];const TileIndex tile{f.owner.authoritative_id};
		if(f.wall || !IsValidTile(tile) || !IsTileType(tile,TileType::Clear))continue;
		const auto a=mesh->vertices[mesh->indices[face*3]].position,b=mesh->vertices[mesh->indices[face*3+1]].position,c=mesh->vertices[mesh->indices[face*3+2]].position;
		const Vec3 centre{(a.x+b.x+c.x)/3,(a.y+b.y+c.y)/3,(a.z+b.z+c.z)/3};targets.push_back({"land",f.owner,{centre,centre},{f.x,f.y},WindowClass::LandInfo,0});break;
	} // Only the first ready clear face is needed; batched meshes may add duplicates below.
	if(targets.empty())return false;targets.resize(1);
	const auto actors=runtime.InspectionProxies();
	const auto add=[&](std::string name,auto match,auto expected) {for(const auto &view:actors)if(match(view.actor)) {const auto result=expected(view.actor);targets.push_back({std::move(name),view.actor.key,view.actor.pick.bounds,view.actor.pick.tile,result.first,result.second});return true;}return false;};
	if(!add("town",[](const auto &a){return a.key.category==RenderObjectCategory::House;},[](const auto &a){return std::pair{WindowClass::TownView,uint32_t(GetTownIndex(TileIndex{a.key.authoritative_id}).base())};}))return false;
	if(!add("industry",[](const auto &a){return a.key.category==RenderObjectCategory::Industry;},[](const auto &a){return std::pair{WindowClass::IndustryView,a.key.authoritative_id};}))return false;
	if(!add("station",[](const auto &a){return a.key.category==RenderObjectCategory::Station && Station::IsValidID(StationID{uint16_t(a.key.authoritative_id)});},[](const auto &a){return std::pair{WindowClass::StationView,a.key.authoritative_id};}))return false;
	if(!add("depot",[](const auto &a){return a.key.category==RenderObjectCategory::Tile && IsDepotTile(TileIndex{a.key.authoritative_id});},[](const auto &a){return std::pair{WindowClass::VehicleDepot,a.key.authoritative_id};}))return false;
	for(const bool hq:{false,true})if(!add(hq?"headquarters":"object",[&](const auto &a){const auto *o=a.key.category==RenderObjectCategory::Object?Object::GetIfValid(ObjectID{a.key.authoritative_id}):nullptr;return o && (o->type==OBJECT_HQ)==hq;},[&](const auto &){return std::pair{hq?WindowClass::Company:WindowClass::LandInfo,hq?uint32_t(_local_company.base()):0u};}))return false;
	for(uint8_t type=0;type<4;++type)if(!add(fmt::format("vehicle-{}",type),[&](const auto &a){const auto *v=a.key.category==RenderObjectCategory::Vehicle?Vehicle::GetIfValid(VehicleID{a.key.authoritative_id}):nullptr;return v && v->type==VehicleType(type) && v->IsPrimaryVehicle();},[](const auto &a){return std::pair{WindowClass::VehicleView,a.key.authoritative_id};}))return false;
	return targets.size()==11;
}
std::optional<Backend::DrawablePoint> VisiblePoint(World3DLandscapeRuntime &runtime,const Target &target) {
	const auto &f=runtime.InspectionFrame();const auto canvas=Backend::GuiCanvasCoordinates(f.extent,_screen.width,_screen.height);if(!canvas)return {};
	/* Roof-centre and four interior roof points are authored visible geometry,
	 * not a fabricated ray or a see-through-object assertion. */
	constexpr std::array<std::array<float,2>,5> points{{{.5f,.5f},{.3f,.3f},{.7f,.3f},{.3f,.7f},{.7f,.7f}}};
	for(const auto uv:points) {const auto &b=target.bounds;const Vec3 p{b.min.x+(b.max.x-b.min.x)*uv[0],b.max.y-.005f,b.min.z+(b.max.z-b.min.z)*uv[1]};const auto point=SelectionScreenPoint(f.camera,{p,p},f.viewport);if(!point)continue;
		const auto drawable=Backend::ToDrawable(*point,*canvas);const auto hit=runtime.PickScene(drawable,f.extent,_screen.width,_screen.height,f.generation,Snapshot::LatestTickSnapshot());if(hit && hit->key==target.key)return drawable;
	}return {};
}
}
bool IsWorld3DInspectionSmokeEnabled() {const char *mode=std::getenv("OPENTTD_W10_017"),*output=std::getenv("OUTPUT");return World3DInspectionSmokeAdmission(mode?mode:"",output?output:"");}
void TickWorld3DInspectionSmoke(VideoDriver_Cocoa *driver) {
	auto &p=State();if(p.done)return;
	const int diagnostic=bool(driver->window.isKeyWindow)|(bool(NSApp.isActive)<<1)|(IsRendererAvailable()<<2)|(IsActive()<<3)|(Company::IsValidID(_local_company)<<4);
	if(diagnostic!=p.diagnostic) {p.diagnostic=diagnostic;Trace(fmt::format("W10-017 state={} step={} mode={} local={}\n",diagnostic,unsigned(p.step),unsigned(_game_mode),unsigned(_local_company.base())));}
	if(Now()-p.since>120) {Finish(false,"step-timeout-or-unfocused-desktop");return;}
	if(!driver->window.isKeyWindow || !NSApp.isActive)return;
	const auto present=Presented(driver);auto *runtime=driver->world3d_landscape_runtime.get();
	if(p.step==Step::Await) {
		if(_game_mode!=GameMode::Normal || !Company::IsValidID(_local_company))return;
		if(!IsActive()) {if(!p.entered && IsRendererAvailable()) {HandleKeypress(WKC_CTRL|WKC_F3,0);p.entered=true;}return;}
		if(!runtime || !present)return;const auto stats=runtime->Statistics();if(!stats.render_batches || stats.ready_batches!=stats.render_batches || stats.pending_jobs)return;
		if(!Check("authoritative-512-fixture-and-eleven-targets",BuildTargets(*runtime)))return;Advance(Step::Prepare,present);return;
	}
	if(!runtime || !IsActive() || !present) {Finish(false,"lost-native-3d-presentation");return;}
	if(p.step==Step::Prepare) {
		if(p.index==p.targets.size()) {CloseNonVitalWindows();Advance(Step::Keyboard,present);return;}
		if(p.index==7 && !p.vehicles) {
			/* Original preferences reveal diagnostic vehicle proxies inside depots;
			 * no native coordinates,status or simulation objects are fabricated. */
			if(!IsTransparencySet(TransparencyOption::Buildings))HandleKeypress(WKC_CTRL|'5',0);
			if(!IsInvisibilitySet(TransparencyOption::Buildings))HandleKeypress(WKC_CTRL|WKC_SHIFT|'5',0);
			p.vehicles=true;return;
		}
		if(p.vehicles) {const auto &source=runtime->InspectionFrame().source;if(!source || !source->presentation || !(source->presentation->transparency&(1u<<4)) || !(source->presentation->invisibility&(1u<<4)))return;}
		CloseNonVitalWindows();const auto &f=runtime->InspectionFrame();const auto rect=Backend::ToDrawableRect(f.viewport,f.extent);
		if(!Check("focus-authored-target-bounds",rect.height && CenterOnSelectionBounds(p.targets[p.index].bounds,float(rect.width)/rect.height)))return;
		Advance(Step::Hover,present);return;
	}
	if(p.step==Step::Hover) {
		if(present<p.present+2)return;const auto point=VisiblePoint(*runtime,p.targets[p.index]);if(!Check("visible-presented-full-key-at-roof",point.has_value()))return;
		p.pointer=*point;_cursor.UpdateCursorPosition(point->x,point->y);_cursor.in_window=true;Advance(Step::Click,present);return;
	}
	if(p.step==Step::Click) {
		if(present<p.present+2 || Now()-p.since<.35 || Now()-p.last_click<.6)return;
		const auto feedback=runtime->InspectionFeedback();const auto &target=p.targets[p.index];
		const bool ready=feedback.hover && feedback.hover->key==target.key && feedback.tooltip && !feedback.tooltip->text.empty() && feedback.highlighted;
		if(!ready && !p.wait_logged) {p.wait_logged=true;Trace(fmt::format("W10-017 await-hover target={} expected={} hover={} tooltip={} tint={} cursor={},{} expected-point={},{}\n",target.name,target.key.authoritative_id,feedback.hover?fmt::format("{}",feedback.hover->key.authoritative_id):"none",bool(feedback.tooltip),feedback.highlighted,_cursor.pos.x,_cursor.pos.y,p.pointer.x,p.pointer.y));}
		if(!ready && Now()-p.since<10)return;
		if(!Check("actual-hover-and-delayed-original-tooltip",ready))return;
		if(!Check("hover-png",Image(driver,target.name+"-hover",&p.tinted)))return;
		HandleKeypress(WKC_CTRL|WKC_SHIFT|'H',0);Advance(Step::TintOff,present);return;
	}
	if(p.step==Step::TintOff) {
		if(present<p.present+2)return;const auto feedback=runtime->InspectionFeedback();const auto &target=p.targets[p.index];
		if(!Check("native-H-disables-tint-not-hover",feedback.hover && feedback.hover->key==target.key && !feedback.highlighted))return;
		std::vector<Colour> off;if(!Check("tint-off-png",Image(driver,target.name+"-hover-off",&off)))return;
		const auto &f=runtime->InspectionFrame();const auto canvas=Backend::GuiCanvasCoordinates(f.extent,_screen.width,_screen.height);if(!Check("pixel-comparison-extent",canvas && off.size()==p.tinted.size() && off.size()==size_t(f.extent.drawable_width)*f.extent.drawable_height))return;
		const auto pixel=Backend::ToDrawable(Backend::ToLogical(p.pointer,*canvas),f.extent);size_t changed=0;
		/* Left of the cursor/tooltip: selected roof or ground,not GUI clock pixels. */
		for(int y=std::max(0,pixel.y-16);y<std::min(int(f.extent.drawable_height),pixel.y+8);++y)for(int x=std::max(0,pixel.x-24);x<std::min(int(f.extent.drawable_width),pixel.x-8);++x)changed+=off[size_t(y)*f.extent.drawable_width+x]!=p.tinted[size_t(y)*f.extent.drawable_width+x];
		if(!Check("actual-selected-pixels-change-with-H",changed>0))return;
		HandleKeypress(WKC_CTRL|WKC_SHIFT|'H',0);Advance(Step::TintOn,present);return;
	}
	if(p.step==Step::TintOn) {
		if(present<p.present+2)return;const auto &target=p.targets[p.index];if(!Check("native-H-restores-tint",runtime->InspectionFeedback().highlighted))return;
		CloseWindowById(target.window,target.id);Click(p.pointer);Advance(Step::Window,present);return;
	}
	if(p.step==Step::Window) {
		if(present<p.present+2)return;const auto &target=p.targets[p.index];const auto *window=FindWindowById(target.window,target.id);
		const auto actual=window?std::optional(std::pair{uint32_t(to_underlying(window->window_class)),uint32_t(window->window_number)}):std::nullopt;const auto count=Count(target.window,target.id);
		const bool png=Image(driver,target.name+"-window");const bool pass=World3DInspectionSmokeWindowCheck({to_underlying(target.window),target.id},actual,count,present>p.present,png);
		p.observations.push_back(fmt::format("{{\"target\":\"{}\",\"category\":{},\"source_id\":{},\"generation\":{},\"expected_window\":{},\"expected_id\":{},\"actual_window\":{},\"actual_id\":{},\"count\":{},\"present_sequence\":{},\"png\":{},\"pass\":{}}}",target.name,to_underlying(target.key.category),target.key.authoritative_id,target.key.generation,to_underlying(target.window),target.id,actual?actual->first:UINT32_MAX,actual?actual->second:UINT32_MAX,count,present,png,pass));
		if(!Check("original-window-exact-id-once",pass))return;++p.index;Advance(Step::Prepare,present);return;
	}
	if(p.step==Step::Keyboard) {
		HandleKeypress(WKC_CTRL|WKC_SHIFT|'N',0);const auto first=runtime->InspectionFeedback().selected;
		HandleKeypress(WKC_CTRL|WKC_SHIFT|'N',0);HandleKeypress(WKC_CTRL|WKC_SHIFT|'P',0);const auto back=runtime->InspectionFeedback().selected;
		if(!Check("native-next-previous-roundtrip",first && back && first->key==back->key))return;p.keyboard=back->key;
		p.keyboard_window=ExpectedKeyboardWindow(*p.keyboard);
		HandleKeypress('C',0);HandleKeypress(WKC_CTRL|WKC_SHIFT|'O',0);Advance(Step::KeyboardCheck,present);return;
	}
	if(p.step==Step::KeyboardCheck) {
		if(present<p.present+2)return;const auto selected=runtime->InspectionFeedback().selected;const auto camera=GetStrategyCameraState(1);
		if(!Check("native-C-focus-keeps-selected-full-key",selected && selected->key==p.keyboard && camera && std::abs(camera->target.x-(selected->bounds.min.x+selected->bounds.max.x)*.5f)<1e-4 && std::abs(camera->target.z-(selected->bounds.min.z+selected->bounds.max.z)*.5f)<1e-4))return;
		if(!Check("native-keyboard-open-window",FindWindowById(p.keyboard_window.first,p.keyboard_window.second)!=nullptr && Count(p.keyboard_window.first,p.keyboard_window.second)==1))return;
		CloseNonVitalWindows();p.index=1;const auto &f=runtime->InspectionFrame();const auto rect=Backend::ToDrawableRect(f.viewport,f.extent);CenterOnSelectionBounds(p.targets[p.index].bounds,float(rect.width)/rect.height);Advance(Step::Overlap,present);return;
	}
	if(p.step==Step::Overlap) {
		if(present<p.present+2 || Now()-p.last_click<.6)return;const auto point=VisiblePoint(*runtime,p.targets[p.index]);if(!Check("overlap-target-visible-before-GUI",point.has_value()))return;p.pointer=*point;
		ShowCompany(_local_company);auto *window=FindWindowById(WindowClass::Company,_local_company.base());if(!Check("original-GUI-overlay-created",window!=nullptr))return;
		window->left=point->x-window->width/2;window->top=point->y-ScaleGUITrad(10);window->SetDirty();p.keyboard=runtime->InspectionFeedback().selected?std::optional(runtime->InspectionFeedback().selected->key):std::nullopt;
		Click(*point);Advance(Step::OverlapCheck,present);return;
	}
	if(p.step==Step::OverlapCheck) {
		if(present<p.present+2)return;const auto selected=runtime->InspectionFeedback().selected;const auto &target=p.targets[p.index];
		if(!Check("GUI-overlap-opens-zero-world-windows",Count(target.window,target.id)==0 && (selected?std::optional(selected->key):std::nullopt)==p.keyboard && FindWindowById(WindowClass::Company,_local_company.base())))return;
		if(!Check("GUI-overlap-png",Image(driver,"GUI-overlap")))return;CloseNonVitalWindows();Advance(Step::Finish,present);return;
	}
	if(p.step==Step::Finish) {if(present<p.present+2)return;Finish(true,"native-inspection-complete");}
}
