/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#ifdef WORLD3D_V2_ORIGINAL_UI_NATIVE
#include "../openttd.h"
#include "../vehicle_base.h"
#include "../timer/timer_game_tick.h"
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/cocoa_wnd.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/world3d.h"
#include "../world3d/picking/selection_focus.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../widgets/intro_widget.h"
#include "../widgets/genworld_widget.h"
#include "../settings_type.h"
#include "../tile_map.h"
#include "../gfx_func.h"
#include "../zoom_func.h"
#include "../progress.h"
#include "../window_func.h"
#include "../viewport_func.h"
#include "../world3d/coordinate.h"
#include "../screenshot_type.h"
#include <atomic>
#include <filesystem>
#include <thread>
#import <Cocoa/Cocoa.h>
namespace {
void OriginalNeed(bool value, const std::string &message) { if (!value) throw std::runtime_error(message); }
void OriginalClick(VideoDriver_Cocoa &driver, Point canvas)
{
	const auto bounds=driver.cocoaview.bounds;
	const auto point=[driver.cocoaview convertPoint:NSMakePoint(canvas.x*bounds.size.width/_screen.width,bounds.size.height-canvas.y*bounds.size.height/_screen.height) toView:nil];
	_cursor.in_window=true;
	for(const auto type:{NSEventTypeLeftMouseDown,NSEventTypeLeftMouseUp}) {
		auto *event=[NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
		if(type==NSEventTypeLeftMouseDown) [driver.cocoaview mouseDown:event];else [driver.cocoaview mouseUp:event];
	}
}
void OriginalClick(VideoDriver_Cocoa &driver,Window &window,WidgetID id)
{
	const auto *widget=window.GetWidget<NWidgetBase>(id);
	OriginalNeed(widget && widget->current_x && widget->current_y,"original widget missing or hidden");
	OriginalClick(driver,{window.left+widget->pos_x+int(widget->current_x/2),window.top+widget->pos_y+int(widget->current_y/2)});
}
void OriginalCapture(VideoDriver_Cocoa &driver, const char *name, std::vector<Colour> *copy=nullptr)
{
	std::vector<Colour> pixels; Dimension size{};
	/* Read the acknowledged frame. CaptureComposedViewport intentionally
	 * rebuilds a new scene, which invalidates a prepared inspection reference. */
	std::vector<uint8_t> rgba;World3DRuntimeExtent extent{};std::string error;
	OriginalNeed(driver.world3d_runtime_owner && driver.world3d_runtime_owner->ReadbackRGBA8(rgba,extent,error) && extent.width && extent.height,"original GUI composed capture unavailable: "+error);
	size={extent.width,extent.height};pixels.resize(size_t(size.width)*size.height);
	for(size_t i=0;i<pixels.size();++i)pixels[i]=Colour(rgba[4*i],rgba[4*i+1],rgba[4*i+2]);
	const auto &providers=ProviderManager<ScreenshotProvider>::GetProviders();
	const auto png=std::ranges::find(providers,"png",&ScreenshotProvider::GetName);
	OriginalNeed(png!=providers.end(),"PNG provider missing");
	const auto path=std::filesystem::path(std::getenv("TMPDIR")).parent_path()/name;
	OriginalNeed((*png)->MakeImage(path.string(),[&](void *data,uint y,uint pitch,uint count) {
		for(uint row=0;row<count;++row) std::copy_n(pixels.data()+size_t(y+row)*size.width,size.width,static_cast<Colour *>(data)+size_t(row)*pitch);
	},size.width,size.height,32,nullptr),"original GUI PNG write failed");
	if(copy) *copy=std::move(pixels);
}
}
#include "world3d_v2_original_info_fixture.h"
#include "world3d_v2_original_tools_fixture.h"
#include "world3d_v2_original_roads_fixture.h"
#include "../rail_gui.h"
#include "../widgets/rail_widget.h"
#include "../landscape_cmd.h"
#include "../town.h"
#include "world3d_v2_bridge_fixture.h"
#include "../widgets/bridge_widget.h"
#include "../gui.h"
#include "world3d_v2_original_levels_fixture.h"
#include "world3d_v2_original_facilities_fixture.h"
#include "world3d_v2_original_water_air_fixture.h"
#include "world3d_v2_original_facility_tools_fixture.h"
#include "world3d_v2_original_facility_lifecycle_fixture.h"
#include "world3d_v2_original_grass_fixture.h"
#include "world3d_v2_original_lighthouse_fixture.h"
#include "world3d_v2_original_catalog_fixture.h"
#include "world3d_v2_original_gallery_fixture.h"
#include "world3d_v2_original_session_fixture.h"
#include "world3d_v2_original_world_fixture.h"
#include "world3d_v2_original_flight_fixture.h"
namespace {
struct OriginalBridgeProbe {
	unsigned phase=0;uint64_t present=0;std::vector<TileIndex> sites;
	bool tools=false,levels=false;unsigned logged_phase=~0u;Point pointer{};std::optional<World3D::Frontend::BridgeIntent> choice;
	OriginalLevelsProbe levels_probe;
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;
		if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		if(const auto viewport=GetNativeStrategyViewport()){auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;OriginalNeed(AdvanceStrategyNavigation(.05,false,focus,*viewport)>0,"bridge GPU camera clock rejected");}
		World3DRuntimeFrameWitness witness{};std::string error;OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);if(witness.present_sequence<=this->present+1)return false;
		auto &runtime=*driver.world3d_landscape_runtime;const auto &frame=runtime.InspectionFrame();
		if(this->phase==6)return this->levels_probe.Tick(driver);
		if(this->tools && this->logged_phase!=this->phase){std::printf("W42-005 native bridge-tools phase=%u\n",this->phase);std::fflush(stdout);this->logged_phase=this->phase;}
		if(this->phase==0) {
			CloseNonVitalWindows();ResetObjectToPlace();this->sites=PrepareBridgeSites(OriginalNeed);OriginalNeed(this->sites.size()==14,"bridge fixture incomplete");
			OriginalNeed(ShowBuildRailToolbar(RAILTYPE_RAIL),"original rail toolbar missing");this->phase=1;
		} else if(this->phase==1) {
			if(frame.source!=Snapshot::LatestTickSnapshot())return false;
			const float h=TileHeight(this->sites.front())*.25f;
			OriginalNeed(CenterOnSelectionBounds({{23,h,24},{50,h+2,54}},float(frame.extent.drawable_width)/frame.extent.drawable_height),"bridge camera rejected");this->phase=2;
		} else if(this->phase==2) {
			const auto wanted=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height),shown=GetStrategyPresentationCamera(float(frame.extent.drawable_width)/frame.extent.drawable_height);
			if(!wanted || !shown || std::abs(wanted->distance-shown->distance)>.01f || std::hypot(wanted->target.x-shown->target.x,wanted->target.y-shown->target.y,wanted->target.z-shown->target.z)>.01f || frame.source!=Snapshot::LatestTickSnapshot())return false;
			const auto stats=runtime.Statistics();if(stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
			for(unsigned i=0;i<this->sites.size();++i) {
				const auto tile=this->sites[i];const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,tile.base());bool raised=false,wall=false;
				for(const auto &mesh:frame.meshes)for(size_t f=0;f<mesh->faces.size();++f)if(mesh->faces[f].owner==key)for(unsigned c=0;c<3;++c){const auto &p=mesh->vertices[mesh->indices[3*f+c]].position;raised|=p.y>TileHeight(tile)*World3D::Coordinate::HEIGHT_SCALE+.2f;wall|=mesh->faces[f].wall;}
				OriginalNeed(raised && wall,"native bridge/tunnel solid geometry missing case"+std::to_string(i));
				if(i==13)for(const auto &actor:runtime.InspectionProxies())OriginalNeed(actor.actor.key!=key,"diagnostic actor still covers authored tunnel");
			}
			OriginalCapture(driver,"bridges-and-tunnel.png");const auto trace=Frontend::ProcessRenderGuard().Trace();OriginalNeed(trace.classic[0]==0 && trace.classic[1]>0 && trace.classic[2]>0,"bridge GUI/world raster contract violated");
			std::printf("W42-004 native bridge GPU styles=13 tunnels=1 original2DrailToolbar=1 worldRaster=0 presents=%llu\n",(unsigned long long)witness.present_sequence);std::fflush(stdout);if(!this->tools)return true;this->phase=3;
		} else if(this->phase==3) {
			CloseNonVitalWindows();ResetObjectToPlace();_cursor.pos={int(_screen.width)-350,150};
			{AutoRestoreBackup control(_ctrl_pressed,false);ShowBuildBridgeWindow(TileXY(24,46),TileXY(28,46),TransportType::Rail,RAILTYPE_RAIL,INVALID_ROADTYPE);}
			auto *dialog=FindWindowById(WindowClass::BuildBridge,to_underlying(TransportType::Rail));OriginalNeed(dialog,"original2Dbridge selector missing");const auto *list=dialog->GetWidget<NWidgetBase>(WID_BBS_BRIDGE_LIST);OriginalNeed(list,"bridge list missing");
			this->pointer={dialog->left+list->pos_x+int(list->current_x/2),dialog->top+list->pos_y+int(dialog->resize.step_height/2)};OriginalMouse(driver,this->pointer,NSEventTypeMouseMoved);this->phase=4;
		} else if(this->phase==4) {
			OriginalMouse(driver,this->pointer,NSEventTypeMouseMoved);const auto selected=Frontend::ReadOriginalBridgeSelection();OriginalNeed(bool(selected),"original bridge row query missing");
			const auto &preview=runtime.ConstructionPreview();if(!preview || !std::holds_alternative<Frontend::BridgeIntent>(preview->intent.action) || std::get<Frontend::BridgeIntent>(preview->intent.action)!=*selected || frame.source!=Snapshot::LatestTickSnapshot())return false;
			OriginalNeed(preview->geometry && preview->affected.size()==5 && preview->query.cost.Succeeded(),"bridge query-derived solid footprint missing");OriginalCapture(driver,"bridge-selector.png");
			const auto before=OriginalMapWords();Frontend::ConstructionCommands commands;const auto query=commands.QueryConstruction(preview->intent);OriginalNeed(query.cost.Succeeded() && OriginalMapWords()==before,"bridge native query mutates map");
			auto *company=Company::Get(_local_company);const auto money=company->money;auto *dialog=FindWindowById(WindowClass::BuildBridge,to_underlying(TransportType::Rail));OriginalNeed(dialog,"bridge selector closed before key");this->choice=selected;
			OriginalNeed(dialog->OnKeyPress(0,'1')==EventState::Handled,"original bridge key1 not handled");const auto head=TileXY(selected->start.x,selected->start.y);OriginalNeed(IsBridgeTile(head) && GetBridgeType(head)==selected->type,"original bridge key committed wrong route/style");OriginalNeed(company->money==money-query.cost.GetCost(),"original bridge key cost differs from query");this->phase=5;
		} else {
			const auto &a=*this->choice;const auto head=TileXY(a.start.x,a.start.y),end=TileXY(a.end.x,a.end.y);if(frame.source!=Snapshot::LatestTickSnapshot())return false;
			const auto &records=*frame.source->chunks->at({a.start.x/16,a.start.y/16}).infrastructure;const auto found=std::ranges::find(records,head.base(),[](const auto &f){return f.key.authoritative_id;});
			if(found==records.end() || found->portal.end!=end.base() || found->portal.type!=a.type)return false;
			OriginalNeed(!FindWindowById(WindowClass::BuildBridge,to_underlying(TransportType::Rail)) && !runtime.ConstructionPreview(),"bridge selector or preview ghost after commit");OriginalCapture(driver,"bridge-built.png");
			const auto trace=Frontend::ProcessRenderGuard().Trace();OriginalNeed(trace.classic[0]==0 && trace.classic[1]>0 && trace.classic[2]>0,"bridge tools GUI/world raster contract violated");std::printf("W42-005 native original2Dselector=1 solidFootprintTiles=5 nativeKeyCommits=1 exactCost=1 worldRaster=0\n");std::fflush(stdout);if(!this->levels)return true;this->phase=6;
		}
		this->present=witness.present_sequence;return false;
	}
};
struct OriginalSignalProbe {
	unsigned phase=0,pose=0;uint64_t present=0;std::vector<TileIndex> sites;
	bool preview=false;Point empty_pointer{};World3D::Picking::PickTile empty_tile;
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;
		if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		if(this->phase==2)if(const auto viewport=GetNativeStrategyViewport()) {
			// GPU pose time only. Keep input explicitly inactive; never fake Cocoa focus.
			auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;
			OriginalNeed(AdvanceStrategyNavigation(.05,false,focus,*viewport)>0,"signal GPU camera clock rejected");
		}
		World3DRuntimeFrameWitness witness{};std::string error;OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);if(witness.present_sequence<=this->present+1)return false;
		auto &runtime=*driver.world3d_landscape_runtime;const auto &frame=runtime.InspectionFrame();
		if(this->phase==3) {
			if(!driver.window.isKeyWindow || !NSApp.isActive)return false;
			const auto canvas=Backend::GuiCanvasCoordinates(frame.extent,_screen.width,_screen.height);OriginalNeed(bool(canvas),"empty signal canvas missing");bool found=false;
			for(const auto &mesh:frame.meshes)for(size_t face=0;!found && face<mesh->faces.size();++face) {
				const auto &f=mesh->faces[face];if(f.wall || f.role!=Landscape::SurfaceRole::Ground || f.owner.category!=RenderObjectCategory::Tile || !IsTileType(TileIndex{f.owner.authoritative_id},TileType::Clear))continue;Vec3 p{};for(unsigned c=0;c<3;++c){const auto v=mesh->vertices[mesh->indices[3*face+c]].position;p.x+=v.x/3;p.y+=v.y/3;p.z+=v.z/3;}
				const auto logical=Picking::SelectionScreenPoint(frame.camera,{p,p},frame.viewport);if(!logical)continue;const auto at=Backend::ToDrawable(*logical,*canvas);if(FindWindowFromPt(at.x,at.y)!=GetMainWindow())continue;const auto hit=runtime.PickScene(at,frame.extent,_screen.width,_screen.height,frame.generation,frame.source);if(!hit || hit->layer!=Picking::PickLayer::Terrain || hit->key!=f.owner)continue;
				// A tile seen so small that one pixel decides about it says nothing about the tool.
				bool steady=true;for(const auto &step:std::array<std::array<int,2>,4>{{{4,0},{-4,0},{0,4},{0,-4}}}){const auto beside=runtime.PickScene({at.x+step[0],at.y+step[1]},frame.extent,_screen.width,_screen.height,frame.generation,frame.source);steady&=beside && beside->tile==hit->tile;}if(!steady)continue;
				this->empty_pointer={int(at.x),int(at.y)};this->empty_tile=hit->tile;found=true;
			}
			OriginalNeed(found,"no visible empty signal target");OriginalMouse(driver,this->empty_pointer,NSEventTypeMouseMoved);this->phase=4;
		} else if(this->phase==4 || this->phase==5) {
			OriginalMouse(driver,this->empty_pointer,NSEventTypeMouseMoved);const auto &shown=runtime.ConstructionPreview();if(!shown)return false;const auto *action=std::get_if<Frontend::RailIntent>(&shown->intent.action);if(!action || action->operation!=(this->phase==4?Frontend::RailOperation::Signal:Frontend::RailOperation::RemoveSignal) || action->start!=this->empty_tile)return false;
			OriginalNeed(action->track==255 && action->start==this->empty_tile && shown->query.disposition==Frontend::ConstructionDisposition::Failed && shown->query.cost.GetErrorMessage()==STR_ERROR_THERE_IS_NO_RAILROAD_TRACK,"empty signal: error "+std::to_string(shown->query.cost.GetErrorMessage().base())+" disposition "+std::to_string(unsigned(shown->query.disposition))+" track "+std::to_string(action->track)+" tile "+std::to_string(action->start.x)+","+std::to_string(action->start.y)+" wanted "+std::to_string(this->empty_tile.x)+","+std::to_string(this->empty_tile.y)+" phase "+std::to_string(this->phase));OriginalNeed(shown->geometry && !shown->geometry->positions.empty(),"empty signal red prism missing");for(const auto &colour:shown->geometry->colours)OriginalNeed(colour==std::array<float,4>{1,.1f,.1f,1},"empty signal preview not red");OriginalNeed(World3D::IsActive() && World3D::GetLastRendererFailure().empty() && IsTileType(TileXY(this->empty_tile.x,this->empty_tile.y),TileType::Clear),"empty signal hover tore down runtime or mutated tile");OriginalCapture(driver,this->phase==4?"empty-signal-build.png":"empty-signal-remove.png");
			if(this->phase==5){std::printf("W42-008 native realFocus=1 buildRemoveHover=2 nativeNoTrack=1 redPrisms=2 runtimeAlive=1 worldRaster=0\n");std::fflush(stdout);return true;}
			auto *toolbar=FindWindowById(WindowClass::BuildToolbar,to_underlying(TransportType::Rail));OriginalNeed(toolbar,"signal toolbar missing before remove");toolbar->OnClick({},WID_RAT_REMOVE,1);this->phase=5;
		} else if(this->phase==0) {
			CloseNonVitalWindows();ResetObjectToPlace();OriginalNeed(Company::IsValidID(_local_company),"signal fixture local company missing");
			{
				AutoRestoreBackup editor(_game_mode,GameMode::Editor);
				AutoRestoreBackup editor_company(_current_company,CompanyID{OWNER_NONE});
				OriginalNeed(ExtractCommandCost(Command<Commands::ClearArea>::Do(DoCommandFlag::Execute,TileXY(40,38),TileXY(23,25),false)).Succeeded(),"native signal fixture clear failed");
				OriginalNeed(ExtractCommandCost(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute,TileXY(40,38),TileXY(23,25),false,LevelMode::Level)).Succeeded(),"native signal fixture levelling failed");
			}
			for(unsigned variant=0;variant<2;++variant)for(unsigned type=0;type<6;++type) {
				const auto tile=TileXY(25+2*type,28+4*variant);this->sites.push_back(tile);const auto track=static_cast<Track>(type);
				MakeRailNormal(tile,_local_company,TrackBits{track},RAILTYPE_RAIL);SetHasSignals(tile,true);SetPresentSignals(tile,type==3 || type==5?3:12);SetSignalStates(tile,0);SetSignalType(tile,track,static_cast<SignalType>(type));SetSignalVariant(tile,track,static_cast<SignalVariant>(variant));MarkTileDirtyByTile(tile);
			}
			_settings_client.gui.show_track_reservation=true;
			for(unsigned i=0;i<2;++i){const auto tile=TileXY(28+5*i,35);this->sites.push_back(tile);const auto *town=CalcClosestTownFromTile(tile);MakeRoadCrossing(tile,_local_company,_local_company,_local_company,static_cast<Axis>(i),RAILTYPE_RAIL,ROADTYPE_ROAD,INVALID_ROADTYPE,town?town->index:TownID::Invalid());SetCrossingBarred(tile,i!=0);MarkTileDirtyByTile(tile);}
			auto *toolbar=ShowBuildRailToolbar(RAILTYPE_RAIL);OriginalNeed(toolbar,"native rail toolbar missing");toolbar->OnClick({},WID_RAT_BUILD_SIGNALS,1);OriginalNeed(FindWindowById(WindowClass::BuildSignal,0),"original2Dsignal picker missing");
			this->phase=1;
		} else if(this->phase==1) {
			if(frame.source!=Snapshot::LatestTickSnapshot())return false;
			const float h=TileHeight(this->sites.front())*.25f;
			OriginalNeed(CenterOnSelectionBounds({{24,h,26},{39,h+1,37}},float(frame.extent.drawable_width)/frame.extent.drawable_height),"signal native camera rejected");
			const auto viewport=GetNativeStrategyViewport();const auto camera=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height);OriginalNeed(viewport && camera,"signal camera missing");
			const Backend::LogicalPoint anchor{viewport->logical.left+viewport->logical.width*.5,viewport->logical.top+viewport->logical.height*.5};
			OriginalNeed(HandleStrategyPointer(StrategyPointerAction::RotateBegin,anchor,*viewport,{Backend::PointerConsumer::World}),"signal rotation rejected");
			OriginalNeed(HandleStrategyPointer(StrategyPointerAction::Drag,{anchor.x-(this->pose*90-camera->yaw)/.25,anchor.y},*viewport,{Backend::PointerConsumer::World}),"signal yaw rejected");HandleStrategyPointer(StrategyPointerAction::End,anchor,*viewport,{Backend::PointerConsumer::World});this->phase=2;
		} else {
			const auto wanted=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height),shown=GetStrategyPresentationCamera(float(frame.extent.drawable_width)/frame.extent.drawable_height);
			if(!wanted || !shown || std::abs(wanted->yaw-shown->yaw)>.01f || std::abs(wanted->distance-shown->distance)>.01f || std::hypot(wanted->target.x-shown->target.x,wanted->target.y-shown->target.y,wanted->target.z-shown->target.z)>.01f || frame.source!=Snapshot::LatestTickSnapshot())return false;
			for(unsigned i=0;i<this->sites.size();++i) {
				const auto wrong=OriginalModels::CheckWays(frame,this->sites[i]);OriginalNeed(wrong.empty(),"signal case "+std::to_string(i)+": "+wrong);
			}
			OriginalNeed(FindWindowById(WindowClass::BuildSignal,0),"original signal window was replaced");OriginalCapture(driver,("signals-pose-step-"+std::to_string(this->pose)+".png").c_str());
			const auto trace=Frontend::ProcessRenderGuard().Trace();OriginalNeed(trace.classic[0]==0 && trace.classic[1]>0 && trace.classic[2]>0,"signal GUI/world raster contract violated");
			std::printf("W42-003 native signals desired_yaw=%u solidDevices=%zu worldRaster=0 original2DsignalPicker=1 presents=%llu\n",this->pose*90,this->sites.size(),(unsigned long long)witness.present_sequence);std::fflush(stdout);
			if(++this->pose==4){if(!this->preview)return true;this->phase=3;this->present=witness.present_sequence;return false;}
			for(unsigned i=0;i<12;++i){const auto tile=this->sites[i];SetSignalStates(tile,this->pose%2?15:0);SetTrackReservation(tile,this->pose%2?GetTrackBits(tile):TrackBits{});MarkTileDirtyByTile(tile);}this->phase=1;
		}
		this->present=witness.present_sequence;return false;
	}
};
struct OriginalRailProbe {
	unsigned phase=0,pose=0;uint64_t present=0;std::vector<TileIndex> sites;
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;
		if(_game_mode!=GameMode::Editor || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		World3DRuntimeFrameWitness witness{};std::string why;OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,why),why);
		if(witness.present_sequence<=this->present+1)return false;
		auto &runtime=*driver.world3d_landscape_runtime;const auto &frame=runtime.InspectionFrame();
		if(this->phase==0) {
			CloseNonVitalWindows();ResetObjectToPlace();
			for(uint8_t type=0;type<4;++type)for(unsigned bit=0;bit<6;++bit) {
				const auto tile=TileXY(26+2*bit,28+3*type);this->sites.push_back(tile);MakeRailNormal(tile,OWNER_NONE,static_cast<TrackBits>(1<<bit),static_cast<RailType>(type));MarkTileDirtyByTile(tile);
			}
			for(unsigned i=0;i<3;++i) {
				const auto tile=TileXY(28+3*i,40);this->sites.push_back(tile);
				if(i)OriginalNeed(ExtractCommandCost(Command<Commands::TerraformLand>::Do(DoCommandFlag::Execute,tile,i==1?SLOPE_SW:SLOPE_N,true)).Succeeded(),"rail native foundation terraform failed");
				MakeRailNormal(tile,OWNER_NONE,i==0?TRACK_BIT_ALL:i==1?TrackBits{Track::X}:TrackBits{Track::Upper},RAILTYPE_RAIL);MarkTileDirtyByTile(tile);
			}
			this->phase=1;
		} else if(this->phase==1) {
			const auto root=Snapshot::LatestTickSnapshot();if(!root || frame.source!=root)return false;
			for(const auto tile:this->sites) {
				const auto &records=*root->chunks->at({TileX(tile)/16,TileY(tile)/16}).infrastructure;
				const auto source=std::ranges::find(records,tile.base(),[](const auto &v){return v.key.authoritative_id;});
				if(source==records.end() || source->rail_bits!=GetTrackBits(tile).base() || source->rail_type!=GetRailType(tile))return false;
			}
			OriginalNeed(CenterOnSelectionBounds({{25,.25f,27},{38,2,42}},float(frame.extent.drawable_width)/frame.extent.drawable_height),"rail native camera rejected");
			const auto viewport=GetNativeStrategyViewport();const auto camera=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height);OriginalNeed(viewport && camera,"rail camera missing");
			const Backend::LogicalPoint anchor{viewport->logical.left+viewport->logical.width*.5,viewport->logical.top+viewport->logical.height*.5};
			OriginalNeed(HandleStrategyPointer(StrategyPointerAction::RotateBegin,anchor,*viewport,{Backend::PointerConsumer::World}),"rail rotation begin rejected");
			OriginalNeed(HandleStrategyPointer(StrategyPointerAction::Drag,{anchor.x-4*(this->pose*90-camera->yaw),anchor.y-4*(55-camera->pitch)},*viewport,{Backend::PointerConsumer::World}),"rail rotation rejected");
			HandleStrategyPointer(StrategyPointerAction::End,anchor,*viewport,{Backend::PointerConsumer::World});this->phase=2;
		} else {
			const auto desired=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height),shown=GetStrategyPresentationCamera(float(frame.extent.drawable_width)/frame.extent.drawable_height);
			if(!desired || !shown || std::abs(desired->yaw-shown->yaw)>.01f || std::abs(desired->distance-shown->distance)>.01f || std::hypot(desired->target.x-shown->target.x,desired->target.y-shown->target.y,desired->target.z-shown->target.z)>.01f)return false;
			const auto stats=runtime.Statistics();if(stats.pending_jobs || stats.ready_batches!=stats.render_batches || frame.source!=Snapshot::LatestTickSnapshot())return false;
			OriginalNeed(driver.window.isKeyWindow && NSApp.isActive,"rail native window not focused");
			for(unsigned i=0;i<this->sites.size();++i) {
				const auto tile=this->sites[i];const auto wrong=OriginalModels::CheckWays(frame,tile);const auto shape=OriginalModels::Tile(frame,tile);
				float top=0;for(const auto &t:shape)for(const auto &p:t.at)top=std::max(top,p.y-OriginalModels::Ground(tile,p.x-TileX(tile),p.z-TileY(tile)));
				const bool wires=top>World3D::Frontend::WIRE_HEIGHT-.01f;
				OriginalNeed(wrong.empty() && wires==(GetRailType(tile)==RAILTYPE_ELECTRIC) && OriginalModels::WayPicked(runtime,tile),"rail case "+std::to_string(i)+" yaw "+std::to_string(this->pose*90)+": "+(!wrong.empty()?wrong:wires!=(GetRailType(tile)==RAILTYPE_ELECTRIC)?"overhead wires are wrong":"cannot be clicked"));
			}
			OriginalCapture(driver,("rails-yaw-"+std::to_string(this->pose*90)+".png").c_str());
			const auto trace=Frontend::ProcessRenderGuard().Trace();OriginalNeed(trace.classic[0]==0 && trace.classic[1]>0 && trace.classic[2]>0,"rail native GUI/world raster contract violated");
			std::printf("W42-001 native rail GPU yaw=%u cases=%zu volume/pick/foundations PASS worldRaster=%llu guiRaster=%llu guiUpload=%llu presents=%llu\n",this->pose*90,this->sites.size(),(unsigned long long)trace.classic[0],(unsigned long long)trace.classic[1],(unsigned long long)trace.classic[2],(unsigned long long)witness.present_sequence);std::fflush(stdout);
			if(++this->pose==4)return true;this->phase=1;
		}
		this->present=witness.present_sequence;return false;
	}
};
}
static void OriginalUiJourney(bool landscape,bool tools=false,bool fault=false,bool roads=false,bool rails=false,bool signals=false,bool bridges=false,bool bridge_tools=false,bool levels=false,bool signal_preview=false,bool facilities=false,bool road_facilities=false)
{
	const char *scratch=std::getenv("TMPDIR"); REQUIRE(scratch);
	const char *climate=std::getenv("WORLD3D_ORIGINAL_UI_CLIMATE");
	const unsigned climate_index=climate?unsigned(std::atoi(climate)):0;REQUIRE(climate_index<4);
	const bool startup_fault=std::getenv("WORLD3D_EXPECT_BOOT_FAILURE")!=nullptr;
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/original-ui.cfg","-r","800x600",
		"-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic"};
	std::vector<std::string_view> args; for(const auto &value:values) args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false}; std::string error;
	unsigned stage=0;uint64_t stage_present=0;
	unsigned last_signal_stage=~0u;uint64_t signal_diagnostic_second=0;
	unsigned road_logged_stage=~0u;
	bool progress_presented=false;
	const bool hover_test=std::getenv("WORLD3D_ORIGINAL_UI_HOVER")!=nullptr;bool hover_done=false;
	Point hover_point{};World3D::RenderObjectKey hover_key{};std::chrono::steady_clock::time_point hover_since;
	OriginalToolProbe tool_probe;
	OriginalRoadProbe road_probe;
	OriginalRailProbe rail_probe;
	OriginalSignalProbe signal_probe;
	OriginalRailFacilityProbe facility_probe;
	facility_probe.roads=road_facilities;
	signal_probe.preview=signal_preview;
	OriginalBridgeProbe bridge_probe;
	bridge_probe.tools=bridge_tools;
	bridge_probe.levels=levels;
	road_probe.toolbar=std::getenv("WORLD3D_ORIGINAL_ROAD_TOOLBAR")!=nullptr;
	road_probe.updates=std::getenv("WORLD3D_ORIGINAL_ROAD_UPDATES")!=nullptr;
	road_probe.journey=std::getenv("WORLD3D_ORIGINAL_ROAD_JOURNEY")!=nullptr;
	std::vector<uint64_t> fault_map;
	std::thread observer([&] {
		const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(startup_fault?10:(roads || rails || signals || bridges || facilities)?120:60);
		while(!done) {
			auto *video=VideoDriver::GetInstance();
			if(video && !queued.exchange(true)) video->QueueOnMainThread([&] {
				try {
					auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());
					if(roads && road_logged_stage!=stage) {
						std::printf("W41-native stage=%u mode=%u key=%d active=%d\n",stage,unsigned(_game_mode),driver.window.isKeyWindow,NSApp.isActive);std::fflush(stdout);road_logged_stage=stage;
					}
					OriginalNeed(World3D::Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"original GUI policy not selected");
					OriginalNeed(!driver.world3d_frontend,"voxel-menu replacement still active");
					if(facilities)OriginalNeed(World3D::GetLastRendererFailure().empty(),"native facility renderer: "+World3D::GetLastRendererFailure());
					if(signals) {
						const uint64_t second=uint64_t(std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
						if(last_signal_stage!=stage || signal_diagnostic_second!=second) {
							last_signal_stage=stage;signal_diagnostic_second=second;const auto root=World3D::Snapshot::LatestTickSnapshot();
							const auto stats=driver.world3d_landscape_runtime?driver.world3d_landscape_runtime->Statistics():World3D::Landscape::LandscapeSceneStats{};
							std::printf("W42-003 diagnostic stage=%u key=%d active=%d mode=%d progress=%d runtime=%d ready=%zu/%zu pending=%zu sourceCurrent=%d error=%s\n",stage,int(driver.window.isKeyWindow),int(NSApp.isActive),int(_game_mode),int(HasModalProgress()),bool(driver.world3d_landscape_runtime),stats.ready_batches,stats.render_batches,stats.pending_jobs,int(driver.world3d_landscape_runtime && driver.world3d_landscape_runtime->InspectionFrame().source==root),World3D::GetLastRendererFailure().c_str());std::fflush(stdout);
						}
					}
					if(stage==6) {
						if(_game_mode!=GameMode::Menu || _switch_mode!=SwitchMode::None || HasModalProgress()) {queued=false;return;}
						OriginalNeed(FindWindowById(WindowClass::SelectGame,0),"original menu return missing");
						OriginalCapture(driver,"original-return-menu.png");complete=true;_exit_game=true;return;
					}
					if(fault && stage==5) {
						if(!FindWindowById(WindowClass::ErrorMessage,0)) {queued=false;return;}
						OriginalNeed(!_exit_game && OriginalMapWords()==fault_map,"renderer failure discarded the valid original game");
						OriginalNeed(!World3D::IsActive(),"failed renderer remained active");complete=true;_exit_game=true;return;
					}
					World3DRuntimeFrameWitness frame{}; std::string why;
					if(!driver.world3d_runtime_owner || !driver.world3d_runtime_owner->GetLastPresentWitness(frame,why) || !frame.present_sequence) {queued=false;return;}
					if(stage && !(tools && stage==5) && frame.present_sequence<=stage_present+1) {queued=false;return;}
					if(stage==7) {
						if(std::chrono::steady_clock::now()-hover_since<std::chrono::milliseconds(300)) {queued=false;return;}
						auto &runtime=*driver.world3d_landscape_runtime;const auto feedback=runtime.InspectionFeedback();
						/* The 249/250ms boundary is unit-tested in the owner clock. A
						 * native frame may first sample the pointer after our move. */
						if((!feedback.hover || feedback.hover->key!=hover_key || !feedback.tooltip || feedback.tooltip->key!=hover_key) && std::chrono::steady_clock::now()-hover_since<std::chrono::seconds(2)) {queued=false;return;}
						OriginalNeed(feedback.hover && feedback.hover->key==hover_key && feedback.tooltip && feedback.tooltip->key==hover_key,"original native hover/tooltip identity missing");
						const auto *tip=FindWindowById(WindowClass::ToolTips,0);OriginalNeed(tip && tip->parent==GetMainWindow(),"original2Dtooltip window absent");
						runtime.ToggleHover();const auto off=runtime.InspectionFeedback();OriginalNeed(!off.highlighted && off.hover && off.hover->key==hover_key,"hover tint toggle lost identity");runtime.ToggleHover();
						OriginalCapture(driver,"original-hover-tooltip.png");hover_done=true;OriginalClick(driver,hover_point);stage=4;stage_present=frame.present_sequence;queued=false;return;
					}
					if(stage==3 && HasModalProgress()) {
						if(FindWindowById(WindowClass::ModalProgress,0) && !progress_presented) {OriginalCapture(driver,"original-progress.png");progress_presented=true;}
						queued=false;return;
					}
					if(stage==0) {
						if(HasModalProgress() || _switch_mode!=SwitchMode::None || _game_mode!=GameMode::Menu) {queued=false;return;}
						OriginalNeed(FindWindowById(WindowClass::SelectGame,0)!=nullptr,"original main menu absent");
						CloseWindowByClass(WindowClass::NetworkAskSurvey);
						_settings_client.network.participate_survey=ParticipateSurvey::No; // Test-only, -x forbids config writes.
						if(!landscape) {
							OriginalNeed(World3D::IsActive(),"original menu voxel world inactive before Escape");
							for(const uint16_t key:{uint16_t(WKC_ESC),uint16_t(WKC_ESC|WKC_SHIFT)}) {
								World3D::HandleKeypress(key);OriginalNeed(World3D::IsActive(),"original menu Escape deactivates voxel world");
							}
							OriginalCapture(driver,"original-menu.png");complete=true;_exit_game=true;return;
						}
						[NSApp activateIgnoringOtherApps:YES];[driver.window makeKeyAndOrderFront:nil];
						OriginalClick(driver,*FindWindowById(WindowClass::SelectGame,0),WID_SGI_OPTIONS);
					} else if(stage==1) {
						auto *options=FindWindowById(WindowClass::GameOptions,GameOptionsWindowNumber::GameOptions);
						OriginalNeed(options,"original options did not open from menu");OriginalCapture(driver,"original-settings.png");
						OriginalClick(driver,{options->left+ScaleGUITrad(8),options->top+ScaleGUITrad(8)});
						OriginalNeed(!FindWindowById(WindowClass::GameOptions,GameOptionsWindowNumber::GameOptions),"original Close did not close options");
						_settings_newgame.game_creation.map_x=6;_settings_newgame.game_creation.map_y=6;
						_settings_newgame.game_creation.generation_seed=202512;
						OriginalClick(driver,*FindWindowById(WindowClass::SelectGame,0),WID_SGI_GENERATE_GAME);
					} else if(stage==2) {
						auto *generate=FindWindowById(WindowClass::GenerateLandscape,0);OriginalNeed(generate,"original generator form did not open");
						for(const auto id:{WID_GL_TEMPERATE,WID_GL_ARCTIC,WID_GL_TROPICAL,WID_GL_TOYLAND}) OriginalNeed(generate->GetWidget<NWidgetBase>(id)->current_x>0,"original climate option removed");
						const auto *extra=generate->GetWidget<NWidgetBase>(WID_GL_VOXEL);
						OriginalNeed(!extra->current_x || !extra->current_y,"invented fifth climate button still visible");
						OriginalClick(driver,*generate,std::array<WidgetID,4>{WID_GL_TEMPERATE,WID_GL_ARCTIC,WID_GL_TROPICAL,WID_GL_TOYLAND}[climate_index]);
						OriginalCapture(driver,"original-generator.png");OriginalClick(driver,*generate,WID_GL_GENERATE_BUTTON);
					} else if(stage==3) {
						if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime) {queued=false;return;}
						if((roads || rails) && (!driver.window.isKeyWindow || !NSApp.isActive)) {
							[NSApp activateIgnoringOtherApps:YES];[driver.window makeKeyAndOrderFront:nil];queued=false;return;
						}
						const auto stats=driver.world3d_landscape_runtime->Statistics();
						if(!stats.render_batches || stats.ready_batches!=stats.render_batches || stats.pending_jobs) {queued=false;return;}
						const auto current=World3D::Snapshot::LatestTickSnapshot();const auto &shown=driver.world3d_landscape_runtime->InspectionFrame();
						if(!current || shown.source!=current || driver.world3d_landscape_runtime->Epoch()!=current->world_epoch || shown.meshes.empty()) {queued=false;return;}
						OriginalNeed(Map::SizeX()==64 && Map::SizeY()==64,"wrong original generated map");
						OriginalNeed(to_underlying(_settings_game.game_creation.landscape)==climate_index,"original climate selection was not preserved");
						OriginalNeed(progress_presented,"original generation progress was not presented or serviced");
						std::vector<Colour> pixels;OriginalCapture(driver,"original-world.png",&pixels);
						const auto &view=driver.world3d_landscape_runtime->InspectionFrame();
						const auto state=World3D::GetStrategyPresentationCamera(float(view.extent.drawable_width)/view.extent.drawable_height);
						OriginalNeed(bool(state),"presented native camera missing");
						std::set<uint32_t> colours;
						for(uint32_t y=80;y+60<view.extent.drawable_height;y+=4)for(uint32_t x=20;x+20<view.extent.drawable_width;x+=4)colours.insert(pixels[size_t(y)*view.extent.drawable_width+x].data&0x00f0f0f0u);
						std::printf("original3D camera target=%f,%f,%f distance=%f eye=%f,%f,%f meshes=%zu trees=%zu water=%zu colours=%zu\n",state->target.x,state->target.y,state->target.z,state->distance,view.camera.position.x,view.camera.position.y,view.camera.position.z,view.meshes.size(),stats.tree_instances,stats.water_faces,colours.size());
						OriginalNeed(colours.size()>8,"native landscape image is a flat patch, not the generated landscape");
						bool canopy=false;
						for(const auto &mesh:view.meshes) for(size_t face=0;face<mesh->faces.size();++face) {
							const auto key=mesh->faces[face].owner;
							if(key.category!=World3D::RenderObjectCategory::Tile || key.authoritative_id>=Map::Size())continue;
							const TileIndex tile{key.authoritative_id};if(!IsTileType(tile,TileType::Trees))continue;
							for(unsigned corner=0;corner<3;++corner) canopy|=mesh->vertices[mesh->indices[face*3+corner]].position.y>GetTileMaxZ(tile)*.25f+.2f;
						}
						// Trees sharing one model are picked through it, without triangles of their own.
						for(uint32_t id=0;id<Map::Size() && !canopy;++id)if(const TileIndex tile{id};IsTileType(tile,TileType::Trees)) {
							const float top=GetTileMaxZ(tile)*World3D::Coordinate::HEIGHT_SCALE;const World3D::Vec3 middle{TileX(tile)+.5f,top,TileY(tile)+.5f};World3D::Bounds3 box{middle,middle};
							for(const auto &trees:view.instanced)trees->Extend(World3D::Snapshot::CurrentSourceKey(World3D::RenderObjectCategory::Tile,id),box);
							canopy=box.max.y>top+.2f;
						}
						OriginalNeed(canopy,"displayed voxel tree facets missing from native inspection");
						/* Device GPU coverage does not claim Cocoa pointer/focus acceptance.
						 * Its original toolbar callbacks are independently tested in NI. */
						if(signals || bridges || facilities) {stage=5;stage_present=frame.present_sequence;queued=false;return;}
						const auto canvas=World3D::Backend::GuiCanvasCoordinates(view.extent,_screen.width,_screen.height);OriginalNeed(bool(canvas),"native GUI scale missing");
						bool found=false;
						for(const auto &mesh:view.meshes) {for(size_t face=0;face<mesh->faces.size();++face) {
							const auto &owner=mesh->faces[face];if(owner.wall || !IsTileType(TileXY(owner.x,owner.y),TileType::Clear))continue;
							World3D::Vec3 centre{};for(unsigned corner=0;corner<3;++corner) {const auto p=mesh->vertices[mesh->indices[face*3+corner]].position;centre.x+=p.x/3;centre.y+=p.y/3;centre.z+=p.z/3;}
							const auto logical=World3D::Picking::SelectionScreenPoint(view.camera,{centre,centre},view.viewport);if(!logical)continue;
							const auto at=World3D::Backend::ToDrawable(*logical,*canvas);
							if(FindWindowFromPt(at.x,at.y)!=GetMainWindow())continue;
							const auto hit=driver.world3d_landscape_runtime->PickScene(at,view.extent,_screen.width,_screen.height,view.generation,World3D::Snapshot::LatestTickSnapshot());
							if(!hit || hit->key!=owner.owner)continue;
							const auto native=World3D::WorldTransform::ToOpenTTD(hit->point);
							const auto placed=TranslateXYToTileCoord(*GetMainWindow()->viewport,at.x,at.y);
							OriginalNeed(placed.x==int(native.x) && placed.y==int(native.y),"original placement mismatch actual="+std::to_string(placed.x)+","+std::to_string(placed.y)+" expected="+std::to_string(int(native.x))+","+std::to_string(int(native.y))+" key="+std::to_string(driver.window.isKeyWindow)+" active="+std::to_string(NSApp.isActive)+" capture="+std::to_string(World3D::IsMouseCaptured())+" modal="+std::to_string(World3D::GetStrategyKeyboardFocus().modal_open));
							OriginalMouse(driver,{at.x,at.y},NSEventTypeMouseMoved);
							::HandleKeypress(WKC_SHIFT|'W','W');World3D::HandleStrategyKeyUp('W');
							OriginalNeed((_thd.place_mode&HT_DRAG_MASK)==HT_NONE,"Shift+W camera key selects an original construction tool");
							OriginalClick(driver,{at.x,at.y});hover_point={at.x,at.y};hover_key=hit->key;found=true;break;
						}if(found)break;}
						OriginalNeed(found,"no visible native3Dland selection target");
					} else if(stage==4) {
						OriginalNeed(FindWindowById(WindowClass::LandInfo,0),"3DLMB did not open original land information");
						OriginalCapture(driver,"original-land-info.png");
						if(hover_test && !hover_done) {
							CloseNonVitalWindows();OriginalMouse(driver,hover_point,NSEventTypeMouseMoved);hover_since=std::chrono::steady_clock::now();stage=7;stage_present=frame.present_sequence;queued=false;return;
						}
						World3D::HandleKeypress(WKC_ESC|WKC_SHIFT);
						OriginalNeed(World3D::IsActive(),"original game Shift+Escape deactivates voxel world");
						ShowExtraViewportWindow(TileXY(32,32));
						bool secondary=false;
						for(auto *window:Window::Iterate())if(window->viewport && window!=GetMainWindow()) {
							const auto &vp=*window->viewport;const auto p=TranslateXYToTileCoord(vp,vp.left+vp.width/2,vp.top+vp.height/2);
							OriginalNeed(p.x<0 && p.y<0,"suppressed secondary viewport exposes Classic world coordinates");secondary=true;
						}
						OriginalNeed(secondary,"original secondary viewport fixture absent");CloseNonVitalWindows();
						if(fault) {
							OriginalNeed(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"failure fixture pause failed");fault_map=OriginalMapWords();
							World3D::ReportRendererFailure("original GUI native test fault");OriginalNeed(!_exit_game,"renderer failure forces unsaved Normal game exit");
						} else if(signals) { /* Device fixture stays in the generated authoritative Normal game. */ }
						else if(tools || roads || rails) {_settings_newgame.game_creation.se_flat_world_height=1;_switch_mode=SwitchMode::Editor;}
						else {_switch_mode=SwitchMode::Menu;stage=5;}
					} else {
						if(facilities?!facility_probe.Tick(driver):bridges?!bridge_probe.Tick(driver):signals?!signal_probe.Tick(driver):rails?!rail_probe.Tick(driver):roads?!road_probe.Tick(driver):!tool_probe.Tick(driver)) {queued=false;return;}
						complete=true;_exit_game=true;return;
					}
					stage_present=frame.present_sequence;++stage;queued=false;
				} catch(const std::exception &e) {error=e.what();_exit_game=true;}
			});
			if(std::chrono::steady_clock::now()>deadline) { if(video) video->QueueOnMainThread([&] {error="original UI native boot timeout stage="+std::to_string(stage);_exit_game=true;});return; }
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	});
	const auto result=openttd_main(args); done=true; observer.join(); INFO(error);
	if(startup_fault) {
		CHECK(result==1);CHECK(error.empty());CHECK(!World3D::GetLastRendererFailure().empty());
		CHECK(World3D::Frontend::ProcessRenderGuard().Trace().classic[0]==0);return;
	}
	CHECK(result==(fault?1:0)); REQUIRE(error.empty()); REQUIRE(complete);
	const auto trace=World3D::Frontend::ProcessRenderGuard().Trace();
	CHECK(trace.classic[0]==0); CHECK(trace.classic[1]>0); CHECK(trace.classic[2]>0);
	CHECK(World3D::Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native W39 original UI boot preserves original menu and voxel compositor", "[.world3d-native]") {OriginalUiJourney(false);}
TEST_CASE("native W39 original UI menu settings generation world and land information", "[.world3d-native]") {OriginalUiJourney(true);}
TEST_CASE("native W40 original GUI eight landscape tools", "[.world3d-native]") {OriginalUiJourney(true,true);}
TEST_CASE("native W41 original GUI road tram geometry", "[.world3d-native]") {OriginalUiJourney(true,false,false,true);}
TEST_CASE("native W42 original GUI rail geometry", "[.world3d-native]") {OriginalUiJourney(true,false,false,false,true);}
TEST_CASE("native W42 original GUI signal devices", "[.world3d-native]") {OriginalUiJourney(true,false,false,false,false,true);}
TEST_CASE("native W42 original GUI empty signal preview", "[.world3d-native]") {OriginalUiJourney(true,false,false,false,false,true,false,false,false,true);}
TEST_CASE("native W43 original GUI rail facilities without physical focus", "[.world3d-native]") {OriginalUiJourney(true,false,false,false,false,false,false,false,false,false,true);}
TEST_CASE("native W43 original GUI road facilities without physical focus", "[.world3d-native]") {OriginalUiJourney(true,false,false,false,false,false,false,false,false,false,true,true);}
TEST_CASE("native W43 original GUI water airport facilities without physical focus", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*save=std::getenv("WORLD3D_INSPECTION_SAVE");REQUIRE(scratch);REQUIRE(save);
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/water-air.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g",save};std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalWaterAirFacilityProbe probe;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(240);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"water/air original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"water/air renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="water/air native timeout phase="+std::to_string(probe.phase)+" index="+std::to_string(probe.index);_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native W42 original GUI bridge structures", "[.world3d-native]") {OriginalUiJourney(true,false,false,false,false,false,true);}
TEST_CASE("native W43 original GUI facility tools without physical focus", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*save=std::getenv("WORLD3D_INSPECTION_SAVE"),*visual=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");REQUIRE(scratch);REQUIRE(save);REQUIRE((visual && std::string_view(visual)=="1"));
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/facility-tools.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g",save};std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalFacilityToolsProbe probe;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(240);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"facility tools original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"facility tools renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();auto *driver=static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());try{if(driver && driver->world3d_runtime_owner)probe.Clear(*driver->world3d_runtime_owner);}catch(const std::exception &cleanup){error+="; cleanup: "+std::string(cleanup.what());}_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="facility tools timeout phase="+std::to_string(probe.phase)+" index="+std::to_string(probe.index);auto *driver=static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());try{if(driver && driver->world3d_runtime_owner)probe.Clear(*driver->world3d_runtime_owner);}catch(const std::exception &cleanup){error+="; cleanup: "+std::string(cleanup.what());}_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native W42 original GUI bridge tools", "[.world3d-native]") {OriginalUiJourney(true,false,false,false,false,false,true,true);}
TEST_CASE("native W43 original GUI road waypoints without physical focus", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*save=std::getenv("WORLD3D_INSPECTION_SAVE"),*visual=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");REQUIRE(scratch);REQUIRE(save);REQUIRE((visual && std::string_view(visual)=="1"));
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/road-waypoint.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g",save};std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalRoadWaypointProbe probe;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(240);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"road waypoint original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"road waypoint renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="road waypoint timeout phase="+std::to_string(probe.phase)+" index="+std::to_string(probe.index);_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
/** W44-011: the title world must be drawn and running under the original menu. */
struct OriginalTitleWorldProbe {
	/** Neither the mouse nor the keyboard moves the camera behind the menu. */
	static void CheckLock() {
		using namespace World3D;
		CloseWindowByClass(WindowClass::NetworkAskSurvey);OriginalNeed(!GetStrategyKeyboardFocus().modal_open && !EditBoxInGlobalFocus(),"a question over the menu hides the camera from the test");
		const auto viewport=GetNativeStrategyViewport();OriginalNeed(bool(viewport),"menu has no world viewport");
		std::optional<Point> free;for(int y=4;!free && y<_screen.height;y+=16)for(int x=4;!free && x<_screen.width;x+=16)if(const auto *w=FindWindowFromPt(x,y);w && w->window_class==WindowClass::MainWindow)free=Point{x,y};
		OriginalNeed(bool(free),"the menu covers the whole world");const float aspect=float(viewport->logical.width/viewport->logical.height);
		const auto same=[&](const CameraState &a,const char *what){const auto b=GetStrategyCameraState(aspect);OriginalNeed(b && a.target.x==b->target.x && a.target.y==b->target.y && a.target.z==b->target.z && a.yaw==b->yaw && a.pitch==b->pitch && a.distance==b->distance,std::string("the menu camera follows ")+what);};
		const auto camera=GetStrategyCameraState(aspect);OriginalNeed(bool(camera),"menu has no camera");
		for(const auto begin:{StrategyPointerAction::RotateBegin,StrategyPointerAction::PanBegin}) {
			HandleNativeStrategyPointer(begin,{free->x,free->y});HandleNativeStrategyPointer(StrategyPointerAction::Drag,{free->x+90,free->y+40});HandleNativeStrategyPointer(StrategyPointerAction::End,{free->x+90,free->y+40});same(*camera,"a drag");
		}
		HandleNativeStrategyPointer(StrategyPointerAction::Wheel,{free->x,free->y},3);same(*camera,"the wheel");
		const auto focus=GetStrategyKeyboardFocus();for(const char32_t key:{U'W',U'A',U'S',U'D',U'Q',U'E'}){HandleStrategyKeyDown({key,false,false,true},false,false,focus,*viewport);OriginalNeed(!GetStrategyHeldKeys(),"the menu camera takes a key");HandleStrategyKeyUp(key);same(*camera,"a key");}
		OriginalNeed(!HandleBookmarkKeypress(WKC_CTRL|WKC_ALT|WKC_SHIFT|'9',aspect,false),"the menu stores a camera bookmark");
	}
	unsigned phase=0;
	uint64_t first_tick=0;
	size_t vehicles=0,batches=0;
	std::vector<std::pair<int32_t,int32_t>> start;
	bool Tick(VideoDriver_Cocoa &driver) {
		if(_game_mode!=GameMode::Menu || HasModalProgress() || _switch_mode!=SwitchMode::None || !driver.world3d_landscape_runtime)return false;
		const auto stats=driver.world3d_landscape_runtime->Statistics();
		if(phase==0) {
			// Wait until the menu world is actually drawn, not merely requested.
			if(!stats.render_batches || stats.ready_batches!=stats.render_batches || stats.pending_jobs)return false;
			this->batches=stats.render_batches;this->first_tick=TimerGameTick::counter;
			for(const Vehicle *v:Vehicle::Iterate())this->start.emplace_back(v->x_pos,v->y_pos);
			this->vehicles=this->start.size();this->phase=1;return false;
		}
		// Give the title game room to move before judging it.
		if(TimerGameTick::counter-this->first_tick<60)return false;
		size_t moved=0,index=0;
		for(const Vehicle *v:Vehicle::Iterate()) {
			if(index<this->start.size() && (v->x_pos!=this->start[index].first || v->y_pos!=this->start[index].second))++moved;
			++index;
		}
		OriginalNeed(this->vehicles>0,"title world carries no vehicles");
		OriginalNeed(moved>0,"title world vehicles did not move under the menu");
		OriginalNeed(stats.render_batches>0,"title world was not drawn under the menu");
		Debug(Facility::Misc, Severity::Critical,"W44-011 native title_world batches={} vehicles={} moved={} ticks={}",stats.render_batches,this->vehicles,moved,uint64_t(TimerGameTick::counter-this->first_tick));
		this->CheckLock();
		OriginalModels::CheckFlickers(driver.world3d_landscape_runtime->InspectionFrame(),"title");
		OriginalCapture(driver,"title-world.png");
		return true;
	}
};
TEST_CASE("native W44-011 original menu shows the running title world", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*visual=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");REQUIRE(scratch);
	// No -g: the app must boot into its own title game, which is what the menu shows.
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/title-world.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic"};std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalTitleWorldProbe probe;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(180);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"title world original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"title world renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="title world timeout phase="+std::to_string(probe.phase);_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);
	const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native W44 lighthouse runtime binding without physical focus", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*save=std::getenv("WORLD3D_INSPECTION_SAVE"),*visual=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");REQUIRE(scratch);REQUIRE(save);REQUIRE((visual && std::string_view(visual)=="1"));
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/lighthouse-runtime.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g",save};std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalLighthouseRuntimeProbe probe;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(60);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"lighthouse original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"lighthouse renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="lighthouse runtime timeout phase="+std::to_string(probe.phase);_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native approved catalog models without physical focus", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*save=std::getenv("WORLD3D_INSPECTION_SAVE"),*visual=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");REQUIRE(scratch);REQUIRE(save);REQUIRE((visual && std::string_view(visual)=="1"));
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/catalog-models.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g",save};std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalCatalogProbe probe;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(180);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"catalog original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"catalog renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();std::printf("Catalog failure: %s\n",e.what());std::fflush(stdout);_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="catalog runtime timeout phase="+std::to_string(probe.phase);_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native catalog gallery without physical focus", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*save=std::getenv("WORLD3D_INSPECTION_SAVE"),*visual=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");REQUIRE(scratch);REQUIRE(save);REQUIRE((visual && std::string_view(visual)=="1"));
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/gallery.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g"};const char *climate=std::getenv("WORLD3D_ORIGINAL_UI_CLIMATE");if(climate){std::ofstream(std::string(scratch)+"/gallery.cfg")<<"[game_creation]\nlandscape = "<<std::array{"temperate","arctic","tropic","toyland"}.at(size_t(std::atoi(climate)))<<"\nmap_x = 8\nmap_y = 8\nstarting_year = "<<(std::atoi(climate)<2?1990:2060)<<"\n[difficulty]\nterrain_type = 0\nquantity_sea_lakes = 1\nnumber_towns = 0\nindustry_density = 1\n";values.insert(values.end(),{"-G","42"});}else values.push_back(save);std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalGalleryProbe probe;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(170);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"catalog original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"catalog renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();std::printf("Catalog failure: %s\n",e.what());std::fflush(stdout);_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="catalog runtime timeout phase="+std::to_string(probe.phase);_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native smoke and fire volumes without physical focus", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*visual=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");REQUIRE(scratch);REQUIRE((visual && std::string_view(visual)=="1"));
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/effects.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g"};std::ofstream(std::string(scratch)+"/effects.cfg")<<"[game_creation]\nlandscape = temperate\nmap_x = 7\nmap_y = 7\nstarting_year = 1950\ntree_placer = 0\namount_of_rivers = 0\n[difficulty]\nterrain_type = 0\nquantity_sea_lakes = 0\nnumber_towns = 0\nindustry_density = 1\n";values.insert(values.end(),{"-G","42"});std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalGalleryProbe probe;probe.effects=true;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(170);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"catalog original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"catalog renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();std::printf("Catalog failure: %s\n",e.what());std::fflush(stdout);_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="catalog runtime timeout phase="+std::to_string(probe.phase);_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native bought aircraft fly without physical focus", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*save=std::getenv("WORLD3D_INSPECTION_SAVE"),*visual=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");REQUIRE(scratch);REQUIRE(save);REQUIRE((visual && std::string_view(visual)=="1"));
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/flight.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g",save};std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalFlightProbe probe;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(110);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"flight original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"flight renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();std::printf("Flight failure: %s\n",e.what());std::fflush(stdout);_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="flight runtime timeout phase="+std::to_string(probe.phase);_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native 3D world shows exactly the temperate map", "[.world3d-native]") {OriginalWorldTest(0);}
TEST_CASE("native 3D world shows exactly the arctic map", "[.world3d-native]") {OriginalWorldTest(1);}
TEST_CASE("native 3D world shows exactly the tropic map", "[.world3d-native]") {OriginalWorldTest(2);}
TEST_CASE("native 3D world shows exactly the toyland map", "[.world3d-native]") {OriginalWorldTest(3);}
TEST_CASE("native building session without physical focus", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR");REQUIRE(scratch);
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/session.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g"};std::ofstream(std::string(scratch)+"/session.cfg")<<"[game_creation]\nlandscape = temperate\nmap_x = 7\nmap_y = 7\nstarting_year = 1990\n";values.insert(values.end(),{"-G","42"});std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalSessionProbe probe;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(170);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"session original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"session renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();std::printf("Session failure: %s\n",e.what());std::fflush(stdout);_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="session timeout step="+std::to_string(probe.step);_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native W44 grass runtime binding without physical focus", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*save=std::getenv("WORLD3D_INSPECTION_SAVE"),*visual=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");REQUIRE(scratch);REQUIRE(save);REQUIRE((visual && std::string_view(visual)=="1"));
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/grass-runtime.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g",save};std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalGrassRuntimeProbe probe;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(180);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"grass original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"grass renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="grass runtime timeout phase="+std::to_string(probe.phase);_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native W43 original GUI facility minimum bridges without physical focus", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*save=std::getenv("WORLD3D_INSPECTION_SAVE"),*visual=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");REQUIRE(scratch);REQUIRE(save);REQUIRE((visual && std::string_view(visual)=="1"));
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/facility-bridge.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g",save};std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	AutoRestoreBackup transparency(_transparency_opt),invisibility(_invisibility_opt);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalFacilityBridgeProbe probe;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(360);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"facility clearance original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"facility clearance renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="facility clearance timeout phase="+std::to_string(probe.phase)+" index="+std::to_string(probe.index);_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native W43 original GUI depot low bridges without physical focus", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*save=std::getenv("WORLD3D_INSPECTION_SAVE"),*visual=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");REQUIRE(scratch);REQUIRE(save);REQUIRE((visual && std::string_view(visual)=="1"));
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/depot-bridge.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g",save};std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalDepotBridgeProbe probe;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(240);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"depot bridge original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"depot bridge renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="depot bridge timeout phase="+std::to_string(probe.phase)+" index="+std::to_string(probe.index);_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native W43 original GUI facility lifecycle without physical focus", "[.world3d-native]") {
	using namespace World3D;const char *scratch=std::getenv("TMPDIR"),*save=std::getenv("WORLD3D_INSPECTION_SAVE"),*visual=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");REQUIRE(scratch);REQUIRE(save);REQUIRE((visual && std::string_view(visual)=="1"));
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/facility-lifecycle.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g",save};std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;OriginalFacilityLifecycleProbe probe;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(240);while(!done){auto *video=VideoDriver::GetInstance();if(video && !queued.exchange(true))video->QueueOnMainThread([&]{try{auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());OriginalNeed(Frontend::ProcessRenderGuard().OriginalGuiEnabled(),"facility lifecycle original GUI policy missing");OriginalNeed(GetLastRendererFailure().empty(),"facility lifecycle renderer: "+GetLastRendererFailure());if(probe.Tick(driver)){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="facility lifecycle timeout phase="+std::to_string(probe.phase)+" index="+std::to_string(probe.index);_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native W42 original GUI multilevel route journey", "[.world3d-native]") {OriginalUiJourney(true,false,false,false,false,false,true,true,true);}
TEST_CASE("native W39 original GUI renderer failure retains unsaved Normal state", "[.world3d-native]") {OriginalUiJourney(true,false,true);}

TEST_CASE("native W39 original GUI twelve original information classes", "[.world3d-native]")
{
	using namespace World3D;
	const char *scratch=std::getenv("TMPDIR"),*save=std::getenv("WORLD3D_INSPECTION_SAVE");REQUIRE(scratch);REQUIRE(save);
	std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/info.cfg","-r","800x600",
		"-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic","-g",save};
	std::vector<std::string_view> args;for(const auto &value:values)args.push_back(value);
	std::atomic<unsigned> steps{0};std::atomic<bool> done{false},queued{false},complete{false};std::string error;
	const char *copy=std::getenv("OPENTTD_V2_VISUAL_CAPTURE");const bool visual=copy && std::string_view(copy)=="1";
	std::vector<OriginalInfoCase> cases;std::vector<uint64_t> map;decltype(_random) random{};
	unsigned phase=0,index=0,scale=0,pose=0,hidden=0,retries=0;uint64_t present=0;Backend::DrawablePoint pointer{};std::string waits;
	std::thread observer([&] {
		auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(60);unsigned before=0; // One step may not take longer.
		while(!done) {
			if(const unsigned now=steps;now!=before){before=now;deadline=std::chrono::steady_clock::now()+std::chrono::seconds(30);}
			auto *video=VideoDriver::GetInstance();
			if(video && !queued.exchange(true))video->QueueOnMainThread([&] {
				try {
					auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());
					OriginalNeed(GetLastRendererFailure().empty(),"the 3D view stopped: "+GetLastRendererFailure());
					if(_game_mode!=GameMode::Normal || HasModalProgress() || _switch_mode!=SwitchMode::None || !driver.world3d_landscape_runtime) {waits=" waiting for the 3D view";MarkWholeScreenDirty();queued=false;return;}
					if(const auto viewport=GetNativeStrategyViewport()){AutoRestoreBackup smoothing(_settings_client.gui.world3d_camera_smoothing,false);auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;AdvanceStrategyNavigation(.05,false,focus,*viewport);}
					MarkWholeScreenDirty();
					World3DRuntimeFrameWitness witness{};std::string why;
					OriginalNeed(driver.world3d_runtime_owner && driver.world3d_runtime_owner->GetLastPresentWitness(witness,why),"native information lost compositor");
					if(witness.present_sequence<=present+1) {waits=" waiting for another picture after "+std::to_string(present)+", now "+std::to_string(witness.present_sequence)+(GetNativeStrategyViewport()?"":", no view of the world")+" ready "+std::to_string(driver.world3d_landscape_runtime->ReadyForPresent())+" jobs "+std::to_string(driver.world3d_landscape_runtime->Statistics().pending_jobs);queued=false;return;}
					auto &runtime=*driver.world3d_landscape_runtime;const auto &frame=runtime.InspectionFrame();
					if(phase==0) {
						OriginalNeed(Map::SizeX()==512 && Map::SizeY()==512,"wrong native information map");
						[NSApp activateIgnoringOtherApps:YES];[driver.window makeKeyAndOrderFront:nil];CloseNonVitalWindows();
						OriginalNeed(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"native information pause failed");
						cases=OriginalInfoCases();map=OriginalMapWords();random=_random;phase=1;
					} else if(phase==1) {
						CloseNonVitalWindows();_gui_scale_cfg=scale?200:100;AdjustGUIZoom(false);
						const auto &item=cases.at(index);Bounds3 bounds{};bool found=false;
						if(item.name!="land"){bounds=OriginalModels::Place(frame,item.key);found=true;}
						if(item.name=="land") {const auto x=TileX(item.tile),y=TileY(item.tile);const float height=TileHeight(item.tile)*World3D::Coordinate::HEIGHT_SCALE;bounds={{x+.25f,height,y+.25f},{x+.75f,height,y+.75f}};found=true;}
						OriginalNeed(found,"native rendered fixture missing: "+item.name);
						const auto device=Backend::ToDrawableRect(frame.viewport,frame.extent);
						OriginalNeed(CenterOnSelectionBounds(bounds,float(device.width)/device.height),"native fixture camera rejected");phase=2;
						const auto viewport=GetNativeStrategyViewport();const auto camera=GetStrategyCameraState(float(device.width)/device.height);
						OriginalNeed(viewport && camera,"native camera matrix setup missing");
						const Backend::LogicalPoint anchor{viewport->logical.left+viewport->logical.width*.5,viewport->logical.top+viewport->logical.height*.5};
						const float yaw=std::array{0.f,90.f,180.f,270.f}[pose/3],pitch=std::array{20.f,55.f,85.f}[pose%3];
						OriginalNeed(HandleStrategyPointer(StrategyPointerAction::RotateBegin,anchor,*viewport,{Backend::PointerConsumer::World}),"native pose rotation rejected");
						OriginalNeed(HandleStrategyPointer(StrategyPointerAction::Drag,{anchor.x-4*(yaw-camera->yaw),anchor.y-4*(pitch-camera->pitch)},*viewport,{Backend::PointerConsumer::World}),"native pose drag rejected");
						HandleStrategyPointer(StrategyPointerAction::End,anchor,*viewport,{Backend::PointerConsumer::World});
					} else if(phase==2) {
						const auto desired=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height);
						const auto shown=GetStrategyPresentationCamera(float(frame.extent.drawable_width)/frame.extent.drawable_height);
						if(!desired || !shown || std::hypot(desired->target.x-shown->target.x,desired->target.y-shown->target.y,desired->target.z-shown->target.z)>.01f || std::abs(desired->distance-shown->distance)>.01f || std::abs(desired->yaw-shown->yaw)>.01f || std::abs(desired->pitch-shown->pitch)>.01f) {waits=" waiting for the camera";queued=false;return;}
						const auto viewport=GetNativeStrategyViewport();const auto camera=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;if(!camera || camera->matrices.view_projection.values!=frame.camera.view_projection.values || frame.source!=Snapshot::LatestTickSnapshot()){waits=std::string(" waiting for the picture, source ")+(frame.source==Snapshot::LatestTickSnapshot()?"current":"old");queued=false;return;}
						const auto &item=cases.at(index);const auto canvas=Backend::GuiCanvasCoordinates(frame.extent,_screen.width,_screen.height);OriginalNeed(bool(canvas),"native fixture canvas missing");
						bool found=false;
						const auto target=[&](const auto &hit) {return hit && hit->key==item.key && (item.name!="airport" || !IsHangarTile(TileXY(uint32_t(std::floor(hit->point.x)),uint32_t(std::floor(hit->point.z))))) && (item.name!="hangar" || (int(std::floor(hit->point.x))==int(TileX(item.tile)) && int(std::floor(hit->point.z))==int(TileY(item.tile))));};
						if(const auto drawn=item.name=="land"?std::optional<Bounds3>{}:std::optional(OriginalModels::Place(frame,item.key))) {
							const auto b=*drawn;
							for(float u:{.5f,.25f,.75f})for(float v:{.5f,.25f,.75f}) {
								const Vec3 p=item.name=="hangar"?Vec3{TileX(item.tile)+u,b.max.y,TileY(item.tile)+v}:Vec3{b.min.x+(b.max.x-b.min.x)*u,b.max.y,b.min.z+(b.max.z-b.min.z)*v};
								const auto logical=Picking::SelectionScreenPoint(frame.camera,{p,p},frame.viewport);if(!logical)continue;
								const auto at=Backend::ToDrawable(*logical,*canvas);if(FindWindowFromPt(at.x,at.y)!=GetMainWindow())continue;
								const auto hit=runtime.PickScene(at,frame.extent,_screen.width,_screen.height,frame.generation,Snapshot::LatestTickSnapshot());
								if(target(hit)) {pointer=at;found=true;break;}
							}
						}
						if(item.name=="land")for(const auto &mesh:frame.meshes)for(size_t face=0;face<mesh->faces.size();++face)if(mesh->faces[face].owner==item.key && !mesh->faces[face].wall) {
							Vec3 p{};for(unsigned corner=0;corner<3;++corner) {const auto q=mesh->vertices[mesh->indices[face*3+corner]].position;p.x+=q.x/3;p.y+=q.y/3;p.z+=q.z/3;}
							const auto logical=Picking::SelectionScreenPoint(frame.camera,{p,p},frame.viewport);if(!logical)continue;const auto at=Backend::ToDrawable(*logical,*canvas);
							const auto hit=runtime.PickScene(at,frame.extent,_screen.width,_screen.height,frame.generation,Snapshot::LatestTickSnapshot());if(hit && hit->key==item.key) {pointer=at;found=true;break;}
						}
						// A map of this size does not fit the picture copy, so without it a search of the whole view decides.
						if(!found && !visual) {
							std::string seen="nothing";
							const auto centre=item.name=="land"?std::optional<Bounds3>{}:std::optional(OriginalModels::Place(frame,item.key));const Vec3 middle=centre && item.name!="hangar"?Vec3{(centre->min.x+centre->max.x)/2,(centre->min.y+centre->max.y)/2,(centre->min.z+centre->max.z)/2}:Vec3{TileX(item.tile)+.5f,OriginalModels::Ground(item.tile,.5f,.5f)+(item.name=="hangar"?.3f:0),TileY(item.tile)+.5f};
							if(const auto logical=Picking::SelectionScreenPoint(frame.camera,{middle,middle},frame.viewport)){const auto at=Backend::ToDrawable(*logical,*canvas);
								if(const auto hit=runtime.PickScene({int(at.x),int(at.y)},frame.extent,_screen.width,_screen.height,frame.generation,Snapshot::LatestTickSnapshot()))seen="kind "+std::to_string(unsigned(hit->key.category))+" number "+std::to_string(hit->key.authoritative_id)+" at "+std::to_string(hit->tile.x)+","+std::to_string(hit->tile.y);
								const int reach=item.name=="object"?24:56,step=item.name=="object"?2:8; // A mast is only a few pixels wide.
								for(int y=at.y-reach;y<=at.y+reach && !found;y+=step)for(int x=at.x-reach;x<=at.x+reach && !found;x+=step)if(FindWindowFromPt(x,y)==GetMainWindow() && target(runtime.PickScene({x,y},frame.extent,_screen.width,_screen.height,frame.generation,Snapshot::LatestTickSnapshot()))) {pointer={x,y};found=true;}}
							// The far end of such a map is still being loaded, so the target gets a moment to appear.
							if(!found && ++retries<8){waits=" waiting for "+item.name;present=witness.present_sequence;queued=false;return;}
							if(!found) {
								OriginalNeed(item.name!="land" && pose!=1 && ++hidden<=4,"cannot be picked from too many sides: "+item.name+(IsTileType(item.tile,TileType::Object)?" type "+std::to_string(GetObjectType(item.tile)):"")+" at "+std::to_string(TileX(item.tile))+","+std::to_string(TileY(item.tile))+" pose "+std::to_string(pose)+(centre?" drawn":" not drawn")+", a click hits "+seen);
								std::printf("original-native-occlusion class=%s scale=%u pose=%u, a click hits %s\n",item.name.c_str(),scale+1,pose,seen.c_str());retries=0;std::fflush(stdout);
								if(++pose==12) {pose=hidden=0;if(++index==cases.size()) {index=0;if(++scale==2) {complete=true;_exit_game=true;return;}}}
								phase=1;present=witness.present_sequence;++steps;queued=false;return;
							}
						}
						if(!found) {
							World3DVisualCapture oracle;OriginalNeed(driver.world3d_runtime_owner->CaptureVisual(oracle,why),why);
							std::optional<Bounds3> hangar_bounds;
							if(const auto drawn=OriginalModels::Bounds(OriginalModels::Object(frame,item.key));drawn && item.name=="hangar")hangar_bounds=Bounds3{{float(TileX(item.tile)),drawn->min.y,float(TileY(item.tile))},{float(TileX(item.tile)+1),drawn->max.y,float(TileY(item.tile)+1)}};
							const auto device=Backend::ToDrawableRect(frame.viewport,frame.extent);
							size_t visible=0;
							for(uint32_t y=0;y<oracle.ids.height && !found;++y)for(uint32_t x=0;x<oracle.ids.width && !found;++x) {
								const auto *rgb=oracle.ids.rgba.data()+4*(size_t(y)*oracle.ids.width+x);const auto id=oracle.ids.table.Decode({rgb[0],rgb[1],rgb[2]});
								if(!id || id->object!=item.key || FindWindowFromPt(x,y)!=GetMainWindow())continue;
								if(hangar_bounds) {
									const auto ray=ScreenPointToRay(frame.camera,uint32_t(device.width),uint32_t(device.height),int(x)-device.left,int(y)-device.top);
									if(!ray || !Picking::RayBoundsIntersection(*ray,*hangar_bounds))continue;
								}
								const auto hit=runtime.PickScene({int(x),int(y)},frame.extent,_screen.width,_screen.height,frame.generation,Snapshot::LatestTickSnapshot());
								if(item.name=="hangar" && !target(hit))continue;
								++visible;
								if(!found && target(hit)) {pointer={int(x),int(y)};found=true;}
							}
							if(!found) {
								OriginalNeed(item.name!="land" && pose!=1 && visible==0,"GPU-visible native fixture cannot be picked: "+item.name);
								std::printf("original-native-occlusion class=%s scale=%u pose=%u unoccluded-target-pixels=0, target-not-picked PASS\n",item.name.c_str(),scale+1,pose);std::fflush(stdout);
								if(++pose==12) {pose=0;if(++index==cases.size()) {index=0;if(++scale==2) {complete=true;_exit_game=true;return;}}}
								phase=1;present=witness.present_sequence;queued=false;return;
							}
						}
						retries=0;OriginalNeed(!runtime.PickScene(pointer,frame.extent,_screen.width,_screen.height,frame.generation+1,Snapshot::LatestTickSnapshot()),"stale native generation picked");
						if(visual && pose==1) {
							World3DVisualCapture capture;OriginalNeed(driver.world3d_runtime_owner->CaptureVisual(capture,why),why);
							const auto offset=size_t(pointer.y)*capture.ids.width+pointer.x;OriginalNeed(offset<capture.depth.size(),"native GPU sample outside capture");
							OriginalNeed(capture.reverse_depth?capture.depth[offset]>0:capture.depth[offset]<1,"native selected geometry has background D32");
							if(item.name!="land") {
								const auto *rgb=capture.ids.rgba.data()+4*offset;const auto semantic=capture.ids.table.Decode({rgb[0],rgb[1],rgb[2]});
								OriginalNeed(semantic && semantic->object==item.key,"native GPU semantic ID differs from picked original root: "+item.name);
							}
						}
						OriginalClick(driver,{pointer.x,pointer.y});phase=3;
					} else {
						const auto &item=cases.at(index);auto *window=FindWindowById(item.window,item.id);
						OriginalNeed(window,"wrong original information window: "+item.name);
						if(window->viewport) {
							const auto &vp=*window->viewport;
							const auto point=TranslateXYToTileCoord(vp,vp.left+vp.width/2,vp.top+vp.height/2);
							OriginalNeed(point.x<0 && point.y<0,"suppressed secondary viewport still exposes Classic world coordinates");
						}
						unsigned count=0;for(const auto *candidate:Window::Iterate())count+=candidate->window_class==item.window && candidate->window_number==item.id;
						OriginalNeed(count==1,"duplicate original information root: "+item.name);
						OriginalNeed(OriginalMapWords()==map && _random.state[0]==random.state[0] && _random.state[1]==random.state[1],"native information changed map/RNG");
						if(visual && pose==1) {const auto name="info-"+item.name+"-scale"+std::to_string(scale+1)+".png";OriginalCapture(driver,name.c_str());}
						std::printf("original-native-information class=%s scale=%u pose=%u window=%u id=%u PASS\n",item.name.c_str(),scale+1,pose,unsigned(item.window),item.id);std::fflush(stdout);
						if(++pose==12) {pose=hidden=0;if(++index==cases.size()) {index=0;if(++scale==2) {complete=true;_exit_game=true;return;}}}
						phase=1;
					}
					present=witness.present_sequence;++steps;queued=false;
				} catch(const std::exception &e) {error=e.what();_exit_game=true;}
			});
			if(std::chrono::steady_clock::now()>deadline) {if(video)video->QueueOnMainThread([&] {error="native information timeout phase="+std::to_string(phase)+" case="+std::to_string(index)+waits;_exit_game=true;});return;}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);
	const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
#endif
