/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/* Included by the native original-GUI test owner, not production. */
#include "../terraform_gui.h"
#include "../world3d/coordinate.h"
#include "../terraform_cmd.h"
#include "../tree_cmd.h"
#include "../water_map.h"
#include "../water_cmd.h"
#include "../gui.h"
#include "../tilehighlight_func.h"
#include "../landscape.h"
#include "../widgets/terraform_widget.h"
#include "../widgets/tree_widget.h"
#include "../widgets/dock_widget.h"
namespace {
void OriginalMouse(VideoDriver_Cocoa &driver,Point canvas,NSEventType type)
{
	const auto bounds=driver.cocoaview.bounds;
	const auto point=[driver.cocoaview convertPoint:NSMakePoint(canvas.x*bounds.size.width/_screen.width,bounds.size.height-canvas.y*bounds.size.height/_screen.height) toView:nil];
	auto *event=[NSEvent mouseEventWithType:type location:point modifierFlags:0 timestamp:NSProcessInfo.processInfo.systemUptime windowNumber:driver.window.windowNumber context:nil eventNumber:1 clickCount:1 pressure:1];
	_cursor.in_window=true;
	if(type==NSEventTypeLeftMouseDown)[driver.cocoaview mouseDown:event];
	else if(type==NSEventTypeLeftMouseUp)[driver.cocoaview mouseUp:event];
	else [driver.cocoaview mouseDragged:event];
}
struct OriginalToolProbe {
	unsigned phase=0,index=0;uint64_t present=0;
	unsigned logged_phase=~0u,logged_index=~0u;
	std::vector<uint64_t> before;
	Point pending{};
	Point commit_from{},commit_to{};
	std::array<TileIndex,8> sites{};
	static constexpr std::array<const char *,8> names{"raise","lower","level","clear","trees","canal","river","sea"};
	Point Pixel(VideoDriver_Cocoa &driver,TileIndex tile)
	{
		const auto &f=driver.world3d_landscape_runtime->InspectionFrame();
		const float x=TileX(tile)+.15f,z=TileY(tile)+.15f;
		const World3D::Vec3 p{x,GetSlopePixelZ(int(x*TILE_SIZE),int(z*TILE_SIZE))*(.25f/TILE_HEIGHT),z};
		const auto logical=World3D::Picking::SelectionScreenPoint(f.camera,{p,p},f.viewport);
		const auto canvas=World3D::Backend::GuiCanvasCoordinates(f.extent,_screen.width,_screen.height);
		OriginalNeed(logical && canvas,"native tool target projection missing");
		const auto at=World3D::Backend::ToDrawable(*logical,*canvas);
		const auto point=driver.World3DPlacementPoint(at.x,at.y);
		OriginalNeed(point.x>=0 && TileVirtXY(point.x,point.y)==tile,"native tool target is not visible or has wrong coordinate");return {at.x,at.y};
	}
	bool Tick(VideoDriver_Cocoa &driver)
	{
		using namespace World3D;
		if(this->logged_phase!=this->phase || this->logged_index!=this->index) {
			std::printf("original-tool-phase index=%u phase=%u mode=%u key=%d active=%d\n",this->index,this->phase,unsigned(_game_mode),driver.window.isKeyWindow,NSApp.isActive);std::fflush(stdout);
			this->logged_phase=this->phase;this->logged_index=this->index;
		}
		if(_game_mode!=GameMode::Editor || HasModalProgress() || _switch_mode!=SwitchMode::None || !driver.world3d_landscape_runtime)return false;
		/* An inactive window intentionally stops presenting. Restore focus before
		 * waiting for a newer frame, not behind that very frame's prerequisite. */
		if(this->index==names.size() && this->phase==6) {
			[NSApp activateIgnoringOtherApps:YES];[driver.window makeKeyAndOrderFront:nil];
			if(!driver.window.isKeyWindow)return false;
		}
		World3DRuntimeFrameWitness witness{};std::string why;
		OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,why),"native tool lost compositor");
		if(witness.present_sequence<=this->present+1)return false;
		const auto &frame=driver.world3d_landscape_runtime->InspectionFrame();
		if(this->index==names.size()) {
			if(this->phase==4) {
				ResetObjectToPlace();CloseNonVitalWindows();auto *toolbar=ShowEditorTerraformToolbar();OriginalClick(driver,*toolbar,WID_ETT_RAISE_LAND);
				this->before=OriginalMapWords();const auto point=this->Pixel(driver,TileXY(26,28));
				OriginalMouse(driver,point,NSEventTypeLeftMouseDown);
				OriginalMouse(driver,{toolbar->left+5,toolbar->top+5},NSEventTypeLeftMouseUp);this->phase=5;
			} else if(this->phase==5) {
				OriginalNeed(OriginalMapWords()==this->before,"original direct mouse-up over GUI committed construction");
				ResetObjectToPlace();CloseNonVitalWindows();auto *toolbar=ShowEditorTerraformToolbar();OriginalNeed(toolbar,"native cancellation toolbar missing");OriginalClick(driver,*toolbar,WID_ETT_RAISE_LAND);
				this->before=OriginalMapWords();this->pending=this->Pixel(driver,TileXY(26,28));OriginalMouse(driver,this->pending,NSEventTypeLeftMouseDown);
				/* Invoke the real focus-loss handler. Calling resignKeyWindow
				 * alone desynchronizes AppKit from WindowServer's key window. */
				[driver.window.delegate windowDidResignKey:[NSNotification notificationWithName:NSWindowDidResignKeyNotification object:driver.window]];this->phase=6;
			} else {
				[driver.window makeKeyAndOrderFront:nil];
				if(!driver.window.isKeyWindow)return false;
				OriginalMouse(driver,this->pending,NSEventTypeLeftMouseUp);
				OriginalNeed(OriginalMapWords()==this->before && (_thd.place_mode&HT_DRAG_MASK)==HT_NONE,"original focus loss retained pending construction");
				std::printf("original-native-tool direct-UI-release and focus-loss-handler cancellation PASS\n");return true;
			}
			this->present=witness.present_sequence;return false;
		}
		if(this->phase==0) {
			OriginalNeed(Map::SizeX()==64,"native tools must use generated64Editor");CloseNonVitalWindows();
			this->sites={TileXY(32,32),TileXY(32,32),TileXY(32,32),TileXY(28,31),TileXY(28,33),TileXY(30,28),TileXY(30,30),TileXY(28,28)};
			for(unsigned i=0;i<3;++i)OriginalNeed(ExtractCommandCost(Command<Commands::TerraformLand>::Do(DoCommandFlag::Execute,this->sites[0],SLOPE_N,true)).Succeeded(),"native tool setup corner failed");
			OriginalNeed(Command<Commands::PlantTree>::Do(DoCommandFlag::Execute,this->sites[3],this->sites[3],0,false).Succeeded(),"native clear fixture tree failed");
			OriginalNeed(ExtractCommandCost(Command<Commands::TerraformLand>::Do(DoCommandFlag::Execute,this->sites[7],SLOPE_ELEVATED,false)).Succeeded(),"native sea fixture lowering failed");
			Snapshot::PublishAfterGameTick();this->phase=1;
		} else if(this->phase==1) {
			CloseNonVitalWindows();ResetObjectToPlace();
			if(this->index>=5) {
				const auto water=this->index==5?WaterClass::Canal:this->index==6?WaterClass::River:WaterClass::Sea;
				bool found=false;
				for(int radius=0;radius<12 && !found;++radius)for(int delta=-radius;delta<=radius;++delta) {
					const auto tile=this->sites[this->index]+TileDiffXY(delta,-radius);
					if(!IsValidTile(tile) || !IsTileType(tile,TileType::Clear))continue;
					const auto query=Command<Commands::BuildCanal>::Do({},tile,tile,water,false);
					if(query.Succeeded()) {this->sites[this->index]=tile;found=true;break;}
				}
				OriginalNeed(found,std::string("original native water query has no valid fixture: ")+names[this->index]);
			}
			Window *toolbar=nullptr;
			if(this->index<4) {toolbar=ShowEditorTerraformToolbar();const std::array<WidgetID,4> widgets{WID_ETT_RAISE_LAND,WID_ETT_LOWER_LAND,WID_ETT_LEVEL_LAND,WID_ETT_DEMOLISH};OriginalClick(driver,*toolbar,widgets[this->index]);}
			else if(this->index==4) {ShowBuildTreesToolbar();toolbar=FindWindowById(WindowClass::BuildTrees,0);OriginalNeed(toolbar,"original tree picker missing");OriginalClick(driver,*toolbar,WID_BT_TYPE_BUTTON_FIRST);}
			else {toolbar=ShowBuildDocksScenToolbar();OriginalClick(driver,*toolbar,this->index==6?WID_DT_RIVER:WID_DT_CANAL);}
			const auto tile=this->sites[this->index];const float x=TileX(tile)+.5f,z=TileY(tile)+.5f,y=TileHeight(tile)*World3D::Coordinate::HEIGHT_SCALE;
			OriginalNeed(CenterOnSelectionBounds({{x-4,y,z-4},{x+4,y+2,z+4}},float(frame.extent.drawable_width)/frame.extent.drawable_height),"native tool camera rejected");this->phase=2;
		} else if(this->phase==2) {
			const auto wanted=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height),shown=GetStrategyPresentationCamera(float(frame.extent.drawable_width)/frame.extent.drawable_height);
			if(!wanted || !shown || std::hypot(wanted->target.x-shown->target.x,wanted->target.y-shown->target.y,wanted->target.z-shown->target.z)>.01f || std::abs(wanted->distance-shown->distance)>.01f)return false;
			const auto from=this->Pixel(driver,this->sites[this->index]);auto to=from;
			if(this->index==2) {
				bool found=false;
				for(int delta=1;delta<=4;++delta) {
					const auto end=this->sites[this->index]+TileDiffXY(delta,0);
					const auto query=ExtractCommandCost(Command<Commands::LevelLand>::Do({},end,this->sites[this->index],false,LevelMode::Level));
					if(!query.Succeeded() || query.GetCost()<=0)continue;
					to=this->Pixel(driver,end);found=true;
					std::printf("native-level sourceHeight=%u endHeight=%u queryCost=%lld\n",TileHeight(this->sites[this->index]),TileHeight(end),static_cast<long long>(query.GetCost()));std::fflush(stdout);break;
				}
				OriginalNeed(found,"native level fixture must have a command-valid unequal target");
			}
			this->before=OriginalMapWords();this->commit_from=from;this->commit_to=to;
			OriginalMouse(driver,from,NSEventTypeMouseMoved);this->phase=7;
		} else if(this->phase==7) {
			const auto &preview=driver.world3d_landscape_runtime->ConstructionPreview();
			OriginalNeed(preview && preview->geometry,"original tool lacks voxel world preview");
			OriginalNeed(OriginalMapWords()==this->before,"original preview changed map");
			AutoRestoreBackup control(_ctrl_pressed,this->index==7);
			OriginalMouse(driver,this->commit_from,NSEventTypeLeftMouseDown);OriginalMouse(driver,this->commit_to,NSEventTypeLeftMouseDragged);
			if(this->index==2) {std::printf("native-level selstart=%d,%d selend=%d,%d pointer=%d,%d\n",_thd.selstart.x,_thd.selstart.y,_thd.selend.x,_thd.selend.y,_cursor.pos.x,_cursor.pos.y);std::fflush(stdout);}
			OriginalMouse(driver,this->commit_to,NSEventTypeLeftMouseUp);
			this->phase=3;
		} else {
			OriginalNeed(OriginalMapWords()!=this->before,std::string("original tool did not mutate its intended map: ")+names[this->index]);
			OriginalNeed(!driver.world3d_runtime_failed && IsActive(),"native tool retired voxel renderer");
			const auto name=std::string("tool-")+names[this->index]+".png";OriginalCapture(driver,name.c_str());
			std::printf("original-native-tool %s PASS\n",names[this->index]);std::fflush(stdout);
			if(++this->index==names.size())this->phase=4;else this->phase=1;
		}
		this->present=witness.present_sequence;return false;
	}
};
}
