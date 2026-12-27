/* OpenTTD-3D, GNU GPL version 2. Test-only native road rendering fixture. */
#include "../road.h"
#include "../world3d/coordinate.h"
#include "../road_map.h"
#include "../road_gui.h"
#include "../widgets/road_widget.h"
#include "../world3d/frontend/original_placement.h"
#include "../timer/timer_game_tick.h"
#include "../world3d/picking/ray_geometry.h"
#include "world3d_v2_original_models_fixture.h"
#include <fstream>
#include <sstream>
namespace {
struct OriginalRoadProbe {
	unsigned phase=0,pose=0;uint64_t present=0;
	unsigned logged_phase=~0u,logged_pose=~0u;
	std::vector<TileIndex> sites;
	bool journey=false;std::vector<std::string> pose_trace;
	static constexpr std::array<const char *,7> names{"straight","corner","junction","tram","mixed","slope","one-way"};
	bool toolbar=false;unsigned tool=0;Point pointer{};std::vector<uint64_t> before;
	bool updates=false;unsigned edit=0;uint64_t old_revision=0,old_hash=0,edit_tick=0;
	World3D::Landscape::LandscapeSceneStats baseline{};
	void WriteTrace(VideoDriver_Cocoa &driver)
	{
		const auto &frame=driver.world3d_landscape_runtime->InspectionFrame();const auto trace=World3D::Frontend::ProcessRenderGuard().Trace();
		std::ofstream out(std::filesystem::path(std::getenv("TMPDIR")).parent_path()/"trace.json");
		out<<"{\"schema\":1,\"mode\":\"original-ui-roads\",\"result\":\"complete\",\"classic\":["<<trace.classic[0]<<','<<trace.classic[1]<<','<<trace.classic[2]<<','<<trace.classic[3]<<"],\"world_epoch\":"<<frame.source->world_epoch<<",\"source_revision\":"<<frame.source->revision<<",\"commands\":{\"road\":"<<(this->tool>=1?"true":"false")<<",\"tram\":"<<(this->tool>=2?"true":"false")<<",\"invalidConversion\":true},\"cases\":[";
		for(unsigned i=0;i<this->sites.size();++i) {const auto tile=this->sites[i];if(i)out<<',';out<<"{\"name\":\""<<names[i]<<"\",\"x\":"<<TileX(tile)<<",\"y\":"<<TileY(tile)<<",\"road\":"<<unsigned(GetRoadTypeRoad(tile)==INVALID_ROADTYPE?0:GetRoadBits(tile,RoadTramType::Road).base())<<",\"tram\":"<<unsigned(GetRoadTypeTram(tile)==INVALID_ROADTYPE?0:GetRoadBits(tile,RoadTramType::Tram).base())<<",\"slope\":"<<unsigned(GetTileSlope(tile))<<",\"disallowed\":"<<unsigned(GetDisallowedRoadDirections(tile).base())<<'}';}
		out<<"],\"poses\":[";for(size_t i=0;i<this->pose_trace.size();++i){if(i)out<<',';out<<this->pose_trace[i];}out<<"]}\n";out.close();OriginalNeed(bool(out),"road journey trace write failed");
	}
	uint64_t RoadHash(VideoDriver_Cocoa &driver,TileIndex tile)
	{
		uint64_t hash=1469598103934665603ULL;
		for(const auto &t:OriginalModels::Tile(driver.world3d_landscape_runtime->InspectionFrame(),tile))for(unsigned c=0;c<3;++c)
			for(const float value:{t.at[c].x,t.at[c].y,t.at[c].z,t.uv[c][0],t.uv[c][1]}) {hash^=std::bit_cast<uint32_t>(value);hash*=1099511628211ULL;}
		return hash;
	}
	bool UpdateTick(VideoDriver_Cocoa &driver)
	{
		using namespace World3D;
		auto &runtime=*driver.world3d_landscape_runtime;const auto &frame=runtime.InspectionFrame();
		const auto tile=this->edit<2?this->sites[0]:this->edit==2?this->sites[4]:TileXY(32,34);
		if(this->phase==20) {
			this->baseline=runtime.Statistics();this->old_revision=frame.source->revision;this->old_hash=this->RoadHash(driver,tile);this->edit_tick=TimerGameTick::counter;
			if(this->edit==0)SetDisallowedRoadDirections(tile,DisallowedRoadDirection::Northbound);
			if(this->edit==1)StartRoadWorks(tile);
			if(this->edit==2) {SetRoadBits(tile,ROAD_X,RoadTramType::Road);SetRoadBits(tile,ROAD_Y,RoadTramType::Tram);}
			if(this->edit==3)BarCrossing(tile);
			MarkTileDirtyByTile(tile);this->phase=21;
		} else {
			const auto root=Snapshot::LatestTickSnapshot();if(!root || root->revision<=this->old_revision || frame.source!=root)return false;
			const auto stats=runtime.Statistics();if(stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
			OriginalNeed(root->timing.tick<=this->edit_tick+1,"road mutation missed first native tick");
			OriginalNeed(stats.component_builds[2]==this->baseline.component_builds[2]+1 && stats.component_uploads[2]==this->baseline.component_uploads[2]+1,"native road update build/upload count mismatch");
			for(unsigned part:{0u,1u,3u})OriginalNeed(stats.component_builds[part]==this->baseline.component_builds[part] && stats.component_uploads[part]==this->baseline.component_uploads[part],"native road edit rebuilt unrelated component");
			OriginalNeed(this->RoadHash(driver,tile)!=this->old_hash,"native displayed road state unchanged");
			OriginalCapture(driver,("road-update-"+std::to_string(this->edit)+".png").c_str());
			std::printf("W41-005 native mutation=%u currentTick=%llu sourceTick=%llu readyBeforePresent=1 unrelatedUploads=0 PASS\n",this->edit,(unsigned long long)TimerGameTick::counter,(unsigned long long)root->timing.tick);std::fflush(stdout);
			if(++this->edit==4)return true;this->phase=20;
		}
		return false;
	}
	bool ToolbarTick(VideoDriver_Cocoa &driver)
	{
		using namespace World3D;
		const auto &frame=driver.world3d_landscape_runtime->InspectionFrame();
		const auto tile=this->tool==2?this->sites[0]:TileXY(28+this->tool*3,33);
		if(this->phase==10) {
			ResetObjectToPlace();CloseNonVitalWindows();auto *window=ShowBuildRoadScenToolbar(this->tool==1?ROADTYPE_TRAM:ROADTYPE_ROAD);
			OriginalNeed(window,"original road toolbar absent");OriginalClick(driver,*window,this->tool==2?WID_ROT_CONVERT_ROAD:WID_ROT_ROAD_X);
			const float x=TileX(tile),z=TileY(tile),h=TileHeight(tile)*World3D::Coordinate::HEIGHT_SCALE;
			OriginalNeed(CenterOnSelectionBounds({{x-3,h,z-3},{x+3,h+1,z+3}},float(frame.extent.drawable_width)/frame.extent.drawable_height),"road tool camera missing");this->phase=11;
		} else if(this->phase==11) {
			const auto wanted=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height),shown=GetStrategyPresentationCamera(float(frame.extent.drawable_width)/frame.extent.drawable_height);
			if(!wanted || !shown || std::abs(wanted->distance-shown->distance)>.01f || std::hypot(wanted->target.x-shown->target.x,wanted->target.y-shown->target.y,wanted->target.z-shown->target.z)>.01f)return false;
			OriginalToolProbe projection;this->pointer=projection.Pixel(driver,tile);this->before=OriginalMapWords();
			OriginalMouse(driver,this->pointer,NSEventTypeMouseMoved);this->phase=12;
		} else if(this->phase==12) {
			const auto &preview=driver.world3d_landscape_runtime->ConstructionPreview();
			OriginalNeed(preview && preview->geometry && !preview->geometry->indices.empty(),"original road tool has no visible3Dpreview");
			const auto *road=std::get_if<Frontend::RoadIntent>(&preview->intent.action);OriginalNeed(road && road->start==Picking::PickTile{TileX(tile),TileY(tile)},"original road preview wrong native tile or action");
			OriginalNeed(preview->query.cost.Succeeded()==(this->tool!=2),"original road valid/invalid query mismatch");
			OriginalNeed(OriginalMapWords()==this->before,"road preview mutated map");
			OriginalCapture(driver,("road-toolbar-preview-"+std::to_string(this->tool)+".png").c_str());
			if(this->tool<2) {OriginalMouse(driver,this->pointer,NSEventTypeLeftMouseDown);OriginalMouse(driver,this->pointer,NSEventTypeLeftMouseDragged);OriginalMouse(driver,this->pointer,NSEventTypeLeftMouseUp);this->phase=13;}
			else {ResetObjectToPlace();std::printf("W41-004 native original road/tram toolbar valid/invalid3Dpreview and commits PASS\n");std::fflush(stdout);return true;}
		} else if(this->phase==13) {
			OriginalNeed(IsTileType(tile,TileType::Road) && GetRoadType(tile,this->tool==1?RoadTramType::Tram:RoadTramType::Road)==(this->tool==1?ROADTYPE_TRAM:ROADTYPE_ROAD),"original road/tram callback did not build native target");
			OriginalNeed(OriginalMapWords()!=this->before,"original road commit missing map edit");++this->tool;this->phase=10;
		}
		return false;
	}
	bool Tick(VideoDriver_Cocoa &driver)
	{
		using namespace World3D;
		if(this->logged_phase!=this->phase || this->logged_pose!=this->pose) {
			std::printf("W41-road phase=%u pose=%u mode=%u key=%d active=%d\n",this->phase,this->pose,unsigned(_game_mode),driver.window.isKeyWindow,NSApp.isActive);std::fflush(stdout);this->logged_phase=this->phase;this->logged_pose=this->pose;
		}
		if(_game_mode!=GameMode::Editor || HasModalProgress() || _switch_mode!=SwitchMode::None || !driver.world3d_landscape_runtime)return false;
		World3DRuntimeFrameWitness witness{};std::string why;
		OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,why),"road fixture lost compositor");
		if(witness.present_sequence<=this->present+1)return false;
		if(this->pose==4 && this->updates) {const bool done=this->UpdateTick(driver);this->present=witness.present_sequence;return done;}
		if(this->pose==4 && this->toolbar) {const bool done=this->ToolbarTick(driver);if(done && this->journey)this->WriteTrace(driver);this->present=witness.present_sequence;return done;}
		auto &runtime=*driver.world3d_landscape_runtime;const auto &frame=runtime.InspectionFrame();
		if(this->phase==0) {
			OriginalNeed(Map::SizeX()==64,"road fixture requires actual generated64Editor");
			CloseNonVitalWindows();ResetObjectToPlace();
			this->sites={TileXY(28,31),TileXY(30,31),TileXY(32,31),TileXY(34,31),TileXY(30,34)};
			if(this->journey) {this->sites.push_back(TileXY(34,34));this->sites.push_back(TileXY(32,34));}
			for(unsigned i=0;i<this->sites.size();++i) {
				const auto tile=this->sites[i];const uint8_t bits=std::array<uint8_t,7>{10,3,15,10,5,10,10}[i];
				if(i>=5) {
					if(i==5)OriginalNeed(ExtractCommandCost(Command<Commands::TerraformLand>::Do(DoCommandFlag::Execute,tile,SLOPE_SW,true)).Succeeded(),"native road incline terraform failed");
					OriginalNeed(Command<Commands::BuildRoad>::Do(DoCommandFlag::Execute,tile,ROAD_X,ROADTYPE_ROAD,i==6?DisallowedRoadDirections{DisallowedRoadDirection::Northbound}:DisallowedRoadDirections{},TownID::Invalid()).Succeeded(),"native slope/one-way road fixture command failed");
				} else MakeRoadNormal(tile,static_cast<RoadBits>(bits),i==3?INVALID_ROADTYPE:ROADTYPE_ROAD,(i==3 || i==4)?ROADTYPE_TRAM:INVALID_ROADTYPE,TownID::Invalid(),OWNER_NONE,OWNER_NONE);
				if(i==4)SetRoadBits(tile,ROAD_X,RoadTramType::Tram);
				MarkTileDirtyByTile(tile);
			}
			if(this->updates) {const auto tile=TileXY(32,34);MakeRoadCrossing(tile,OWNER_NONE,OWNER_NONE,OWNER_NONE,Axis::X,RAILTYPE_RAIL,ROADTYPE_ROAD,INVALID_ROADTYPE,TownID::Invalid());MarkTileDirtyByTile(tile);}
			this->phase=1;
		} else if(this->phase==1) {
			const auto root=Snapshot::LatestTickSnapshot();if(!root || frame.source!=root)return false;
			for(const auto tile:this->sites) {
				const auto &records=*root->chunks->at({TileX(tile)/16,TileY(tile)/16}).infrastructure;
				const auto source=std::ranges::find_if(records,[&](const auto &v){return v.key.authoritative_id==tile.base();});
				if(source==records.end() || source->road_connections!=(GetRoadTypeRoad(tile)==INVALID_ROADTYPE?0:GetRoadBits(tile,RoadTramType::Road).base()) || source->tram_connections!=(GetRoadTypeTram(tile)==INVALID_ROADTYPE?0:GetRoadBits(tile,RoadTramType::Tram).base()))return false;
			}
			const float h=TileHeight(this->sites[0])*World3D::Coordinate::HEIGHT_SCALE;
			OriginalNeed(CenterOnSelectionBounds({{27,h,30},{36,h+1,36}},float(frame.extent.drawable_width)/frame.extent.drawable_height),"road fixture camera rejected");
			const auto viewport=GetNativeStrategyViewport();const auto camera=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height);
			OriginalNeed(viewport && camera,"road fixture camera missing");
			const Backend::LogicalPoint anchor{viewport->logical.left+viewport->logical.width*.5,viewport->logical.top+viewport->logical.height*.5};
			OriginalNeed(HandleStrategyPointer(StrategyPointerAction::RotateBegin,anchor,*viewport,{Backend::PointerConsumer::World}),"road yaw begin rejected");
			OriginalNeed(HandleStrategyPointer(StrategyPointerAction::Drag,{anchor.x-4*(this->pose*90-camera->yaw),anchor.y-4*(55-camera->pitch)},*viewport,{Backend::PointerConsumer::World}),"road yaw drag rejected");
			HandleStrategyPointer(StrategyPointerAction::End,anchor,*viewport,{Backend::PointerConsumer::World});this->phase=2;
		} else {
			const auto desired=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height),shown=GetStrategyPresentationCamera(float(frame.extent.drawable_width)/frame.extent.drawable_height);
			if(!desired || !shown || std::abs(desired->yaw-shown->yaw)>.01f || std::abs(desired->distance-shown->distance)>.01f || std::hypot(desired->target.x-shown->target.x,desired->target.y-shown->target.y,desired->target.z-shown->target.z)>.01f)return false;
			const auto stats=runtime.Statistics();if(stats.pending_jobs || stats.ready_batches!=stats.render_batches || frame.source!=Snapshot::LatestTickSnapshot())return false;
			std::ostringstream checks;checks<<'[';
			for(unsigned i=0;i<this->sites.size();++i) {
				const auto tile=this->sites[i];const auto wrong=OriginalModels::CheckWays(frame,tile);const bool picked=OriginalModels::WayPicked(runtime,tile);
				const auto body=OriginalModels::Tile(frame,tile);const auto model=OriginalModels::WayStates(tile).front();
				float low=INFINITY,high=-INFINITY;for(const auto &t:body)if(t.pictured && !t.picture)for(const auto &p:t.at)if(p.y-OriginalModels::Ground(tile,p.x-TileX(tile),p.z-TileY(tile))<.05f){low=std::min(low,p.y);high=std::max(high,p.y);}
				const bool volume=wrong.empty() && high-low>.005f,inclined=high-low>World3D::Coordinate::HEIGHT_SCALE*.9f;
				if(!volume || !picked || inclined!=(i==5)) {OriginalCapture(driver,"road-case-failure.png");OriginalNeed(false,"road case "+std::to_string(i)+" yaw "+std::to_string(this->pose*90)+" "+model+": "+(!wrong.empty()?wrong:!volume?"has no volume":!picked?"cannot be clicked":"has the wrong slope"));}
				if(i)checks<<',';checks<<"{\"name\":\""<<names[i]<<"\",\"volume\":"<<(volume?"true":"false")<<",\"picked\":"<<(picked?"true":"false")<<",\"inclined\":"<<(inclined?"true":"false")<<'}';
			}
			checks<<']';
			OriginalCapture(driver,("roads-yaw-"+std::to_string(this->pose*90)+".png").c_str());
			if(this->journey) {std::ostringstream json;json<<"{\"yaw\":"<<this->pose*90<<",\"file\":\"roads-yaw-"<<this->pose*90<<".png\",\"presents\":"<<witness.present_sequence<<",\"focused\":"<<(driver.window.isKeyWindow && NSApp.isActive?"true":"false")<<",\"checks\":"<<checks.str()<<'}';this->pose_trace.push_back(json.str());}
			const auto trace=Frontend::ProcessRenderGuard().Trace();OriginalNeed(trace.classic[0]==0 && trace.classic[1]>0 && trace.classic[2]>0,"road native GUI/world raster policy violated");
			std::printf("W41 native road/tram GPU yaw=%u cases=%zu volume/pick PASS worldRaster=%llu guiRaster=%llu guiUpload=%llu presents=%llu\n",this->pose*90,this->sites.size(),(unsigned long long)trace.classic[0],(unsigned long long)trace.classic[1],(unsigned long long)trace.classic[2],(unsigned long long)trace.native_presents);std::fflush(stdout);
			if(++this->pose==4) {if(this->updates)this->phase=20;else if(this->toolbar)this->phase=10;else return true;}else this->phase=1;
		}
		this->present=witness.present_sequence;return false;
	}
};
}
