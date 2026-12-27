/* OpenTTD-3D, GNU GPL version 2. Native Metal fixture without physical focus. */
#include "world3d_v2_water_air_sites.h"
namespace {
struct OriginalWaterAirFacilityProbe {
	unsigned phase=0,index=0;uint64_t present=0;std::vector<World3D::TestFixture::NativeWaterSite> sites;
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;
		if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		if(const auto viewport=GetNativeStrategyViewport()){auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;OriginalNeed(AdvanceStrategyNavigation(.05,false,focus,*viewport)>0,"water/air pose clock rejected");MarkWholeScreenDirty();}
		World3DRuntimeFrameWitness witness{};std::string error;OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);if(witness.present_sequence<=this->present+1)return false;auto &runtime=*driver.world3d_landscape_runtime;
		if(this->phase==0) {
			CloseNonVitalWindows();ResetObjectToPlace();OriginalNeed(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"water/air fixture pause failed");OriginalNeed(Company::IsValidID(_local_company),"water/air fixture local company missing");AutoRestoreBackup company(_current_company,_local_company);
			for(const auto &site:TestFixture::CreateNativeAirportSites())this->sites.push_back({site.tile,site.key,"airport-"+std::to_string(site.type)});const auto water=TestFixture::CreateNativeWaterSites();this->sites.insert(this->sites.end(),water.begin(),water.end());OriginalNeed(this->sites.size()==14,"water/air fixture authoring incomplete");OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"water/air source publication failed");this->phase=1;
		} else {
			const auto &frame=runtime.InspectionFrame();const auto root=Snapshot::LatestTickSnapshot();if(frame.source!=root)return false;const auto stats=runtime.Statistics();if(stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
			const auto &site=this->sites.at(this->index);if(this->phase!=1){const auto shown_in=GetNativeStrategyViewport();const auto settled=shown_in?GetStrategyFrameCamera(*shown_in):std::nullopt;if(!settled || settled->matrices.view_projection.values!=frame.camera.view_projection.values)return false;}std::string why;const auto bounds=this->phase==1?std::optional(OriginalModels::Place(frame,site.key)):OriginalModels::CheckStructure(frame,site.key,why);OriginalNeed(bool(bounds),site.name+": "+why);
			if(this->phase==1) {OriginalNeed(CenterOnSelectionBounds(*bounds,float(frame.extent.drawable_width)/frame.extent.drawable_height),"water/air camera rejected");this->phase=2;}
			else {
				const auto wanted=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height),shown=GetStrategyPresentationCamera(float(frame.extent.drawable_width)/frame.extent.drawable_height);if(!wanted || !shown || std::abs(wanted->distance-shown->distance)>.01f || std::hypot(wanted->target.x-shown->target.x,wanted->target.y-shown->target.y,wanted->target.z-shown->target.z)>.01f)return false;
				const auto viewport=GetNativeStrategyViewport();const auto current=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;if(!current || frame.camera.view_projection.values!=current->matrices.view_projection.values)return false;
				const auto facets=OriginalModels::Object(frame,site.key).size();
				World3DVisualCapture oracle;OriginalNeed(driver.world3d_runtime_owner->CaptureVisual(oracle,error),error);size_t pixels=0;for(uint32_t y=0;y<oracle.ids.height;++y)for(uint32_t x=0;x<oracle.ids.width;++x){const auto *rgb=oracle.ids.rgba.data()+4*(size_t(y)*oracle.ids.width+x);const auto id=oracle.ids.table.Decode({rgb[0],rgb[1],rgb[2]});if(id && id->object==site.key)++pixels;}OriginalCapture(driver,("water-air-"+site.name+".png").c_str());
				std::printf("W43-003 diagnostic %s tableKeys=%zu targetKeys=%zu targetPixels=%zu bounds=[%f,%f,%f;%f,%f,%f] camera=[%f,%f,%f;%f]\n",site.name.c_str(),oracle.ids.table.Keys().size(),size_t(std::ranges::count_if(oracle.ids.table.Keys(),[&](const auto &key){return key.object==site.key;})),pixels,bounds->min.x,bounds->min.y,bounds->min.z,bounds->max.x,bounds->max.y,bounds->max.z,shown->target.x,shown->target.y,shown->target.z,shown->distance);std::fflush(stdout);OriginalNeed(pixels>0 || !facets,"water/air GPU ID not visible: "+site.name);
				const auto trace=Frontend::ProcessRenderGuard().Trace();OriginalNeed(trace.classic[0]==0 && trace.classic[1]>0 && trace.classic[2]>0,"water/air native raster contract violated");std::printf("W43-003 native %s gpuPixels=%zu exactFacets=%zu worldRaster=0 physicalFocusTest=0\n",site.name.c_str(),pixels,size_t(facets));std::fflush(stdout);if(++this->index==this->sites.size())return true;this->phase=1;
			}
		}
		this->present=witness.present_sequence;return false;
	}
};
}
