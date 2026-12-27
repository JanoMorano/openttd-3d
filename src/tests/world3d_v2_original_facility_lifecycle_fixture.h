/* OpenTTD-3D, GNU GPL version 2. Actual native Metal lifecycle, no physical focus. */
#include "world3d_v2_facility_lifecycle_sites.h"
namespace {
struct OriginalFacilityLifecycleProbe {
	unsigned phase=0,index=0;uint64_t present=0;
	std::vector<World3D::TestFixture::LifecycleSite> sites;
	std::set<World3D::RenderObjectKey> removed;
	World3DResourceCounts before{};
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;
		if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		OriginalNeed(Company::IsValidID(_local_company),"facility lifecycle company missing");AutoRestoreBackup company(_current_company,_local_company);_cursor.pos={0,0};_cursor.in_window=false;
		if(const auto viewport=GetNativeStrategyViewport()){auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;OriginalNeed(AdvanceStrategyNavigation(.05,false,focus,*viewport)>0,"facility lifecycle pose clock rejected");MarkWholeScreenDirty();}
		World3DRuntimeFrameWitness witness{};std::string error;auto &owner=*driver.world3d_runtime_owner;OriginalNeed(owner.GetLastPresentWitness(witness,error),error);if(witness.present_sequence<=this->present+1)return false;
		auto &runtime=*driver.world3d_landscape_runtime;
		if(this->phase==0) {
			CloseNonVitalWindows();ResetObjectToPlace();OriginalNeed(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"facility lifecycle pause failed");this->sites=TestFixture::CreateNativeLifecycleSites();OriginalNeed(this->sites.size()==9,"facility lifecycle authoring incomplete");OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"facility lifecycle publication missing");this->phase=1;
		} else {
			const auto &frame=runtime.InspectionFrame();if(frame.source!=Snapshot::LatestTickSnapshot())return false;const auto stats=runtime.Statistics();if(stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
			const auto &site=this->sites.at(this->index);const auto views=runtime.InspectionProxies();if(this->phase!=1){const auto shown_in=GetNativeStrategyViewport();const auto settled=shown_in?GetStrategyFrameCamera(*shown_in):std::nullopt;if(!settled || settled->matrices.view_projection.values!=frame.camera.view_projection.values)return false;}std::string why;const auto bounds=this->phase==3?std::nullopt:this->phase==1?std::optional(OriginalModels::Place(frame,site.key)):OriginalModels::CheckStructure(frame,site.key,why);OriginalNeed(this->phase==3 || bounds,std::string("facility lifecycle ")+site.name+": "+why);
			if(this->phase==1) {
				OriginalNeed(CenterOnSelectionBounds(*bounds,float(frame.extent.drawable_width)/frame.extent.drawable_height),"facility lifecycle camera rejected");this->phase=2;
			} else {
				const auto viewport=GetNativeStrategyViewport();const auto current=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;if(!current || current->matrices.view_projection.values!=frame.camera.view_projection.values)return false;
				World3DVisualCapture oracle;OriginalNeed(owner.CaptureVisual(oracle,error),error);size_t pixels=0;for(size_t i=0;i<oracle.depth.size();++i){const auto *rgb=oracle.ids.rgba.data()+4*i;const auto id=oracle.ids.table.Decode({rgb[0],rgb[1],rgb[2]});if(id && id->object==site.key)++pixels;}
				if(this->phase==2) {
					const auto facets=std::ranges::count_if(frame.ObjectFacets(),[&](const auto &f){return f.key==site.key;});OriginalNeed(pixels>0,std::string("facility lifecycle GPU ID invisible: ")+site.name);OriginalCapture(driver,(std::string("facility-lifecycle-")+site.name+"-built.png").c_str());OriginalNeed(owner.GetResourceCounts(this->before,error),error);
					std::printf("W43-006 native built %s gpuPixels=%zu facets=%zu sourceRevision=%llu physicalFocusTest=0\n",site.name,pixels,size_t(facets),static_cast<unsigned long long>(frame.source->revision));std::fflush(stdout);
					OriginalNeed(Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute,site.tile).Succeeded(),std::string("facility lifecycle native removal failed: ")+site.name);this->removed.insert(site.key);OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"facility lifecycle removal publication missing");this->phase=3;
				} else {
					OriginalNeed(pixels==0,std::string("facility lifecycle stale GPU pixels: ")+site.name);
					for(const auto &key:this->removed){OriginalNeed(std::ranges::none_of(views,[&](const auto &v){return v.actor.key==key;}),"facility lifecycle stale scene root");OriginalNeed(std::ranges::none_of(frame.ObjectFacets(),[&](const auto &f){return f.key==key;}),"facility lifecycle stale pick facet");OriginalNeed(std::ranges::none_of(oracle.ids.table.Keys(),[&](const auto &id){return id.object==key;}),"facility lifecycle stale GPU ID key");}
					World3DResourceCounts after{};OriginalNeed(owner.GetResourceCounts(after,error),error);OriginalCapture(driver,(std::string("facility-lifecycle-")+site.name+"-removed.png").c_str());
					std::printf("W43-006 native removed %s ghostRoots=0 ghostFacets=0 ghostIds=0 resources=[%llu,%llu,%llu]->[%llu,%llu,%llu] sourceRevision=%llu worldRaster=0 physicalFocusTest=0\n",site.name,static_cast<unsigned long long>(this->before.meshes),static_cast<unsigned long long>(this->before.materials),static_cast<unsigned long long>(this->before.objects),static_cast<unsigned long long>(after.meshes),static_cast<unsigned long long>(after.materials),static_cast<unsigned long long>(after.objects),static_cast<unsigned long long>(frame.source->revision));std::fflush(stdout);
					OriginalNeed(after.generation==this->before.generation && after.objects<this->before.objects && after.meshes<=this->before.meshes && after.materials<=this->before.materials,"facility lifecycle native resources did not retire");
					if(++this->index==this->sites.size()){const auto trace=Frontend::ProcessRenderGuard().Trace();OriginalNeed(trace.classic[0]==0 && trace.classic[1]>0 && trace.classic[2]>0,"facility lifecycle raster contract violated");return true;}this->phase=1;
				}
			}
		}
		this->present=witness.present_sequence;return false;
	}
};
}
