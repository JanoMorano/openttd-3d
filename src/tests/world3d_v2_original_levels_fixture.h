/* OpenTTD-3D, GNU GPL version 2. Native GPU diagnostic, not OS input acceptance. */
#ifndef WORLD3D_V2_ORIGINAL_LEVELS_FIXTURE_H
#define WORLD3D_V2_ORIGINAL_LEVELS_FIXTURE_H
#include "../road_cmd.h"
#include "../transparency.h"
#include "../signal_func.h"
#include "../world3d/frontend/original_placement.h"
#include "world3d_v2_multilevel_fixture.h"
#include "../3rdparty/nlohmann/json.hpp"
#include <fstream>
namespace {
struct OriginalLevelsProbe {
	unsigned phase=0,pose=0,mode=0;uint64_t present=0;TimerGameTick::TickCounter removal_tick=0;
	TileIndex stacked=INVALID_TILE;
	nlohmann::json cases;
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;auto &runtime=*driver.world3d_landscape_runtime;const auto &frame=runtime.InspectionFrame();
		World3DRuntimeFrameWitness witness{};std::string error;OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);if(witness.present_sequence<=this->present+(this->phase==4?0:1) || frame.source!=Snapshot::LatestTickSnapshot())return false;
		if(this->phase==0) {
			std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"tests/data/world3d/v2/rail-bridge-cases.json");OriginalNeed(bool(file),"multilevel cases missing");file>>this->cases;
			UpdateSignalsInBuffer();OriginalNeed(Command<Commands::BuildRoad>::Unsafe<CommandCallback>(StringID{0},nullptr,true,false,TileXY(26,46),{TileXY(26,46),ROAD_Y,ROADTYPE_ROAD,DisallowedRoadDirections{},TownID::Invalid()}).Succeeded(),"road beneath bridge failed");
			this->phase=1;
		} else if(this->phase==1) {
			CloseNonVitalWindows();ResetObjectToPlace();
			const auto h=GetBridgeHeight(TileXY(24,46))*.25f;OriginalNeed(CenterOnSelectionBounds({{23,h-1,44},{30,h+2,49}},float(frame.extent.drawable_width)/frame.extent.drawable_height),"multilevel camera rejected");
			const auto viewport=GetNativeStrategyViewport();const auto camera=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height);OriginalNeed(viewport && camera,"multilevel camera missing");
			const Backend::LogicalPoint anchor{viewport->logical.left+viewport->logical.width*.5,viewport->logical.top+viewport->logical.height*.5};
			OriginalNeed(HandleStrategyPointer(StrategyPointerAction::RotateBegin,anchor,*viewport,{Backend::PointerConsumer::World}),"multilevel rotation rejected");
			OriginalNeed(HandleStrategyPointer(StrategyPointerAction::Drag,{anchor.x-4*(this->cases["yaws"][this->pose].get<float>()-camera->yaw),anchor.y-4*(this->cases["pitch"].get<float>()-camera->pitch)},*viewport,{Backend::PointerConsumer::World}),"multilevel yaw rejected");HandleStrategyPointer(StrategyPointerAction::End,anchor,*viewport,{Backend::PointerConsumer::World});this->phase=2;
		} else if(this->phase==2) {
			const auto wanted=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height),shown=GetStrategyPresentationCamera(float(frame.extent.drawable_width)/frame.extent.drawable_height);
			if(!wanted || !shown || std::abs(wanted->yaw-shown->yaw)>.01f || std::abs(wanted->pitch-shown->pitch)>.01f || std::abs(wanted->distance-shown->distance)>.01f || std::hypot(wanted->target.x-shown->target.x,wanted->target.y-shown->target.y,wanted->target.z-shown->target.z)>.01f)return false;
			const auto &m=this->cases["modes"][this->mode];_transparency_opt.Reset(TransparencyOption::Bridges);_invisibility_opt.Reset(TransparencyOption::Bridges);
			if(m["transparent"].get<bool>())_transparency_opt.Set(TransparencyOption::Bridges);if(m["invisible"].get<bool>())_invisibility_opt.Set(TransparencyOption::Bridges);MarkWholeScreenDirty();this->phase=3;
		} else if(this->phase==3) {
			const auto &m=this->cases["modes"][this->mode];const auto &prefs=*frame.source->presentation;
			if(bool(prefs.transparency&(1u<<5))!=m["transparent"].get<bool>() || bool(prefs.invisibility&(1u<<5))!=m["invisible"].get<bool>())return false;
			const Vec3 p{26.5f,GetBridgeHeight(TileXY(24,46))*.25f+.18f,46.5f+2.5f/32};const auto logical=Picking::SelectionScreenPoint(frame.camera,{p,p},frame.viewport);OriginalNeed(bool(logical),"bridge projection missing");const auto canvas=Backend::GuiCanvasCoordinates(frame.extent,_screen.width,_screen.height);OriginalNeed(bool(canvas),"multilevel canvas missing");
			const auto at=Backend::ToDrawable(*logical,*canvas);OriginalNeed(FindWindowFromPt(at.x,at.y)==GetMainWindow(),"multilevel target covered by GUI");
			for(bool under:{false,true}) {
				const auto hit=runtime.PickScene(at,frame.extent,_screen.width,_screen.height,frame.generation,frame.source,under);OriginalNeed(bool(hit),"multilevel ray missed");
				const bool upper=m[under?"under":"normal"]=="bridge";OriginalNeed((hit->layer==Picking::PickLayer::Infrastructure)==upper,"multilevel selected wrong visible level");OriginalNeed(hit->tile==Picking::PickTile{26,46},"multilevel selected wrong tile");
				if(upper && !under){runtime.SelectScene(*hit,true);OriginalNeed(bool(runtime.InspectionFeedback().selected),"bridge selection missing");}
			}
			OriginalCapture(driver,("multilevel-"+std::to_string(this->pose*90)+"-"+m["name"].get<std::string>()+".png").c_str());
			if(++this->mode<3)this->phase=2;else if(++this->pose<4){this->mode=0;this->phase=1;}else {
				_transparency_opt.Reset(TransparencyOption::Bridges);_invisibility_opt.Reset(TransparencyOption::Bridges);MarkWholeScreenDirty();
				Frontend::ConstructionCommands commands;Frontend::BridgeIntent a;a.start=a.end={24,46};a.operation=Frontend::BridgeOperation::Remove;
				const Frontend::ConstructionIntent intent{runtime.Epoch(),_local_company.base(),a};const auto query=commands.QueryConstruction(intent);OriginalNeed(query.cost.Succeeded(),"multilevel remove query denied");
				this->removal_tick=TimerGameTick::counter;OriginalNeed(commands.CommitConstruction(intent).cost.Succeeded(),"multilevel bridge remove failed");this->phase=4;
			}
		} else if(this->phase==4) {
			if(frame.source->timing.tick<=this->removal_tick)return false; // The first picture made after the command must already be without the bridge.
			std::printf("W42-006 remove observed tick=%llu command_tick=%llu present=%llu command_present=%llu nativeBridge=%d lowerRoad=%d selected=%d\n",(unsigned long long)frame.source->timing.tick,(unsigned long long)this->removal_tick,(unsigned long long)witness.present_sequence,(unsigned long long)this->present,int(IsBridgeAbove(TileXY(26,46))),int(GetRoadBits(TileXY(26,46),RoadTramType::Road)==ROAD_Y),bool(runtime.InspectionFeedback().selected));std::fflush(stdout);
			OriginalNeed(!IsBridgeTile(TileXY(24,46)) && !IsBridgeAbove(TileXY(26,46)) && GetRoadBits(TileXY(26,46),RoadTramType::Road)==ROAD_Y,"bridge removal damaged lower route");
			OriginalNeed(!runtime.InspectionFeedback().selected,"bridge selection ghost after remove");
			for(const auto &mesh:OriginalModels::Meshes(frame))for(const auto &face:mesh->faces)if(face.y==46 && face.x>=24 && face.x<=28)OriginalNeed(face.role!=Landscape::SurfaceRole::Bridge,"bridge geometry ghost after remove");
			OriginalCapture(driver,"multilevel-removed.png");OriginalNeed(Frontend::ProcessRenderGuard().Trace().classic[0]==0,"multilevel Classic world raster");std::printf("W42-006 native poses=4 visibilityModes=3 exactLevels=24 lowerRoadPreserved=1 removedGhosts=0 worldRaster=0\n");std::fflush(stdout);
			this->stacked=PrepareStackedTunnelSite(OriginalNeed);this->phase=5;
		} else if(this->phase==5) {
			const auto &records=*frame.source->chunks->at({TileX(this->stacked)/16,TileY(this->stacked)/16}).infrastructure;const auto found=std::ranges::find(records,this->stacked.base(),[](const auto &r){return r.key.authoritative_id;});if(found==records.end() || found->portal.start==UINT32_MAX)return false;
			const float h=GetBridgeHeight(this->stacked)*.25f;OriginalNeed(CenterOnSelectionBounds({{24,h-1,43},{31,h+2,59}},float(frame.extent.drawable_width)/frame.extent.drawable_height),"stacked camera rejected");
			const auto viewport=GetNativeStrategyViewport();const auto camera=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height);OriginalNeed(viewport && camera,"stacked camera missing");const Backend::LogicalPoint anchor{viewport->logical.left+viewport->logical.width*.5,viewport->logical.top+viewport->logical.height*.5};
			OriginalNeed(HandleStrategyPointer(StrategyPointerAction::RotateBegin,anchor,*viewport,{Backend::PointerConsumer::World}),"stacked rotation rejected");OriginalNeed(HandleStrategyPointer(StrategyPointerAction::Drag,{anchor.x+4*camera->yaw,anchor.y-4*(85-camera->pitch)},*viewport,{Backend::PointerConsumer::World}),"stacked yaw rejected");HandleStrategyPointer(StrategyPointerAction::End,anchor,*viewport,{Backend::PointerConsumer::World});this->phase=6;
		} else if(this->phase==6 || this->phase==7) {
			const auto wanted=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height),shown=GetStrategyPresentationCamera(float(frame.extent.drawable_width)/frame.extent.drawable_height);if(!wanted || !shown || std::abs(wanted->yaw-shown->yaw)>.01f || std::abs(wanted->pitch-shown->pitch)>.01f || std::abs(wanted->distance-shown->distance)>.01f || std::hypot(wanted->target.x-shown->target.x,wanted->target.y-shown->target.y,wanted->target.z-shown->target.z)>.01f)return false;
			if(this->phase==6){_transparency_opt.Set(TransparencyOption::Bridges);MarkWholeScreenDirty();this->phase=7;}else {
				if(!(frame.source->presentation->transparency&(1u<<5)))return false;const Vec3 p{27.5f+2.5f/32,GetBridgeHeight(this->stacked)*.25f+.18f,50.5f};const auto logical=Picking::SelectionScreenPoint(frame.camera,{p,p},frame.viewport);const auto canvas=Backend::GuiCanvasCoordinates(frame.extent,_screen.width,_screen.height);OriginalNeed(logical && canvas,"stacked projection missing");const auto at=Backend::ToDrawable(*logical,*canvas);
				const auto upper=runtime.PickScene(at,frame.extent,_screen.width,_screen.height,frame.generation,frame.source),lower=runtime.PickScene(at,frame.extent,_screen.width,_screen.height,frame.generation,frame.source,true);std::printf("stacked bridge=%u upper=%d,%u route=%d lower=%d,%u route=%d\n",this->stacked.base(),bool(upper),upper?upper->key.authoritative_id:0,upper?int(upper->route_surface):0,bool(lower),lower?lower->key.authoritative_id:0,lower?int(lower->route_surface):0);std::fflush(stdout);OriginalNeed(upper && lower && upper->route_surface && upper->key.authoritative_id==this->stacked.base() && lower->key.authoritative_id==TileXY(27,50).base(),"stacked route identities collapsed");
				runtime.SelectScene(*upper,true);OriginalNeed(runtime.InspectionFeedback().selected && runtime.InspectionFeedback().selected->key==upper->key,"stacked selection missing");OriginalCapture(driver,"stacked-routes.png");
				const auto point=WorldTransform::ToOpenTTD(Frontend::OriginalPlacementPosition(*upper,frame.source->width));const Picking::PickTile target{uint32_t(point.x)/TILE_SIZE,uint32_t(point.y)/TILE_SIZE};OriginalNeed(target==Picking::PickTile{TileX(this->stacked),TileY(this->stacked)},"stacked placement targeted lower tile");
				Frontend::BridgeIntent a;a.start=a.end=target;a.operation=Frontend::BridgeOperation::Remove;Frontend::ConstructionCommands commands;OriginalNeed(commands.CommitConstruction({runtime.Epoch(),_local_company.base(),a}).cost.Succeeded(),"stacked upper remove failed");this->phase=8;
			}
		} else {
			const auto &records=*frame.source->chunks->at({TileX(this->stacked)/16,TileY(this->stacked)/16}).infrastructure;const auto found=std::ranges::find(records,this->stacked.base(),[](const auto &r){return r.key.authoritative_id;});if(found!=records.end() && found->portal.start!=UINT32_MAX)return false;
			OriginalNeed(IsTunnelTile(TileXY(27,50)) && !IsBridgeAbove(TileXY(27,50)) && !runtime.InspectionFeedback().selected,"removed upper route retained selection on lower tunnel");bool lower=false;
			for(const auto &mesh:OriginalModels::Meshes(frame))for(const auto &face:mesh->faces){OriginalNeed(face.owner.authoritative_id!=this->stacked.base() || face.role==Landscape::SurfaceRole::Ground,"stacked bridge geometry ghost");lower|=face.owner.authoritative_id==TileXY(27,50).base() && face.role==Landscape::SurfaceRole::Tunnel;}
			OriginalNeed(lower,"stacked lower tunnel disappeared");OriginalCapture(driver,"stacked-removed.png");std::printf("W42-006 native stackedBridgeTunnel=1 separateRoots=1 lowerRetained=1 upperSelectionCleared=1\n");std::fflush(stdout);return true;
		}
		this->present=witness.present_sequence;return false;
	}
};
}
#endif
