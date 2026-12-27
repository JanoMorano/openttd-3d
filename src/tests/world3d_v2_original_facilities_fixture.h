/* OpenTTD-3D, GNU GPL version 2. Native automated fixture, no physical focus required. */
#include "../station_cmd.h"
#include "../station_map.h"
#include "../newgrf_station.h"
#include "../waypoint_cmd.h"
#include "../rail_cmd.h"
#include "../road_cmd.h"
#include "../newgrf_roadstop.h"
#include "world3d_v2_depot_bridge_sites.h"
#include "world3d_v2_road_waypoint_sites.h"
#include "world3d_v2_facility_bridge_sites.h"
namespace {
struct OriginalFacilityBridgeProbe {
	unsigned phase=0,index=0;uint64_t present=0;std::vector<World3D::TestFixture::FacilityBridgeSite> sites;std::string crossed; ///< Buildings the bridge passes through.
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		OriginalNeed(Company::IsValidID(_local_company),"facility clearance company missing");AutoRestoreBackup company(_current_company,_local_company);_cursor.pos={0,0};_cursor.in_window=false;
		if(const auto viewport=GetNativeStrategyViewport()){auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;OriginalNeed(AdvanceStrategyNavigation(.05,false,focus,*viewport)>0,"facility clearance pose clock rejected");MarkWholeScreenDirty();}
		World3DRuntimeFrameWitness witness{};std::string error;OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);if(witness.present_sequence<=this->present+1)return false;auto &runtime=*driver.world3d_landscape_runtime;
		if(this->phase==0){
			CloseNonVitalWindows();ResetObjectToPlace();OriginalNeed(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"facility clearance pause failed");_transparency_opt.Reset(TransparencyOption::Bridges);_invisibility_opt.Reset(TransparencyOption::Bridges);
			this->sites=TestFixture::CreateFacilityBridgeSites(OriginalNeed);OriginalNeed(this->sites.size()==86,"facility clearance native inventory differs");OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"facility clearance publication failed");this->phase=1;
		} else {
			const auto &frame=runtime.InspectionFrame();if(frame.source!=Snapshot::LatestTickSnapshot())return false;const auto stats=runtime.Statistics();if(stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
			const auto &site=this->sites.at(this->index);if(this->phase!=1){const auto shown_in=GetNativeStrategyViewport();const auto settled=shown_in?GetStrategyFrameCamera(*shown_in):std::nullopt;if(!settled || settled->matrices.view_projection.values!=frame.camera.view_projection.values)return false;}std::string why;const auto whole=this->phase==1?std::optional(OriginalModels::Place(frame,site.key)):OriginalModels::CheckStructure(frame,site.key,why);OriginalNeed(bool(whole),"facility under a bridge "+std::to_string(this->index)+": "+why);
			if(this->phase==1){auto bounds=*whole;bounds.min.x-=1;bounds.min.z-=1;bounds.max.x+=1;bounds.max.z+=1;bounds.max.y=std::max(bounds.max.y,GetBridgeHeight(site.head)*.25f+.5f);OriginalNeed(CenterOnSelectionBounds(bounds,float(frame.extent.drawable_width)/frame.extent.drawable_height),"facility clearance camera rejected");this->phase=2;}
			else {
				const auto viewport=GetNativeStrategyViewport();const auto camera=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;if(!camera || camera->matrices.view_projection.values!=frame.camera.view_projection.values)return false;
				const bool hidden=this->phase==3;const auto &prefs=*frame.source->presentation;if(bool(prefs.transparency&(1u<<5))!=hidden || bool(prefs.invisibility&(1u<<5))!=hidden)return false;
				const auto map=OriginalMapWords();const auto money=Company::Get(_local_company)->money;const auto random=_random;const auto bridge=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,site.head.base());
				const auto facets=std::ranges::count_if(frame.ObjectFacets(),[&](const auto &f){return f.key==site.key;});
				World3DVisualCapture oracle;OriginalNeed(driver.world3d_runtime_owner->CaptureVisual(oracle,error),error);size_t pixels=0,bridge_samples=0;
				for(size_t i=0;i<oracle.depth.size();++i){const auto *rgb=oracle.ids.rgba.data()+4*i;const auto id=oracle.ids.table.Decode({rgb[0],rgb[1],rgb[2]});if(id && id->object==site.key && id->layer==Scene::RenderLayer::OpaqueObjects)++pixels;}
				if(!hidden){
					const auto body=OriginalModels::Object(frame,site.key);const auto [deck,supports]=OriginalModels::DeckAndSupports(frame,site.tile);OriginalNeed(!deck.empty(),"no bridge over the building");const auto wrong=OriginalModels::CheckBridge(frame,site.tile);OriginalNeed(wrong.empty(),wrong);const auto crossings=OriginalModels::Crossings(body,deck),standing=OriginalModels::Crossings(body,supports);if(crossings)this->crossed+=" deck/"+std::to_string(this->index);if(standing)this->crossed+=" supports/"+std::to_string(this->index);std::printf("bridge over facility %u kind=%u direction=%u axis=%u deck=%zu supports=%zu\n",this->index,unsigned(site.kind),unsigned(site.orientation),unsigned(site.axis),crossings,standing);std::fflush(stdout);
					const auto canvas=Backend::GuiCanvasCoordinates(frame.extent,_screen.width,_screen.height);OriginalNeed(bool(canvas),"facility clearance GUI canvas missing");
					for(const auto &geometry:OriginalModels::Meshes(frame)){for(size_t face=0;bridge_samples<4 && face<geometry->faces.size();++face){const auto &f=geometry->faces[face];if(f.role!=Landscape::SurfaceRole::Bridge || f.owner!=bridge || f.wall)continue;Vec3 centre{};for(unsigned c=0;c<3;++c){const auto p=geometry->vertices[geometry->indices[face*3+c]].position;centre.x+=p.x/3;centre.y+=p.y/3;centre.z+=p.z/3;}
						const auto logical=Picking::SelectionScreenPoint(frame.camera,{centre,centre},frame.viewport);if(!logical)continue;const auto gui=Backend::ToDrawable(*logical,*canvas);if(FindWindowFromPt(gui.x,gui.y)!=GetMainWindow())continue;const auto pixel=Backend::ToDrawable(*logical,frame.extent);if(!Backend::IsOnDrawable(pixel,frame.extent))continue;
						const auto hit=runtime.PickScene(pixel,frame.extent,frame.extent.drawable_width,frame.extent.drawable_height,frame.generation,frame.source);if(!hit || !hit->route_surface || hit->key!=bridge)continue;const auto offset=size_t(pixel.y)*oracle.ids.width+pixel.x;const auto *rgb=oracle.ids.rgba.data()+4*offset;const auto id=oracle.ids.table.Decode({rgb[0],rgb[1],rgb[2]});if(!id || id->layer!=Scene::RenderLayer::Infrastructure)continue;OriginalNeed(id->object.category==RenderObjectCategory::Tile && id->object.generation==frame.source->world_epoch,"facility clearance bridge has a foreign GPU ID");
						const double point[]{hit->point.x,hit->point.y,hit->point.z,1};std::array<double,4> clip{};for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c)clip[r]+=frame.camera.view_projection.values[c*4+r]*point[c];OriginalNeed(clip[3]>0,"facility clearance bridge invalid clip depth");const double expected=oracle.reverse_depth?1-clip[2]/clip[3]:clip[2]/clip[3];OriginalNeed(std::abs(oracle.depth[offset]-expected)<=2e-5,"facility clearance bridge actual D32 differs from native nearest facet");++bridge_samples;
					}}
					OriginalNeed(bridge_samples>0,"facility clearance bridge has no correlated GPU/D32 sample");
				}else OriginalNeed(pixels>0,"facility clearance model has no OpaqueObjects GPU pixels with original bridges hidden");
				OriginalNeed(OriginalMapWords()==map && Company::Get(_local_company)->money==money && _random.state[0]==random.state[0] && _random.state[1]==random.state[1],"facility clearance readonly checks mutated simulation");
				OriginalCapture(driver,("facility-bridge-"+std::to_string(this->index)+(hidden?"-hidden.png":"-visible.png")).c_str());std::printf("W43-011 native case=%u kind=%u direction=%u mode=%u bridgeAxis=%u levels=%u hidden=%u facilityPixels=%zu bridgeDepthSamples=%zu exactFacets=%zu worldRaster=0 physicalFocusTest=0\n",this->index,unsigned(site.kind),unsigned(site.orientation),unsigned(site.mode),unsigned(site.axis),unsigned(site.levels),unsigned(hidden),pixels,bridge_samples,size_t(facets));std::fflush(stdout);
				if(!hidden){_transparency_opt.Set(TransparencyOption::Bridges);_invisibility_opt.Set(TransparencyOption::Bridges);this->phase=3;}
				else{_transparency_opt.Reset(TransparencyOption::Bridges);_invisibility_opt.Reset(TransparencyOption::Bridges);if(++this->index==this->sites.size()){OriginalNeed(this->crossed.empty(),"the bridge passes through buildings:"+this->crossed);return true;}this->phase=1;}MarkWholeScreenDirty();
			}
		}
		this->present=witness.present_sequence;return false;
	}
};
struct OriginalRailFacilityProbe {
	unsigned phase=0;uint64_t present=0;bool roads=false;
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;
		if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		if(const auto viewport=GetNativeStrategyViewport()){auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;OriginalNeed(AdvanceStrategyNavigation(.05,false,focus,*viewport)>0,"facility GPU pose clock rejected");}
		World3DRuntimeFrameWitness witness{};std::string error;OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);if(witness.present_sequence<=this->present+1)return false;
		auto &runtime=*driver.world3d_landscape_runtime;
		if(this->phase==0) {
			CloseNonVitalWindows();ResetObjectToPlace();
			OriginalNeed(Company::IsValidID(_local_company),"facility fixture company missing");AutoRestoreBackup company(_current_company,_local_company);
			const unsigned end_y=42;
			{AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup actor(_current_company,CompanyID{OWNER_NONE});
				OriginalNeed(ExtractCommandCost(Command<Commands::ClearArea>::Do(DoCommandFlag::Execute,TileXY(42,end_y),TileXY(23,25),false)).Succeeded(),"facility fixture clear failed");
				const auto level=ExtractCommandCost(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute,TileXY(42,end_y),TileXY(23,25),false,LevelMode::Level));OriginalNeed(level.Succeeded() || level.GetErrorMessage()==STR_ERROR_ALREADY_LEVELLED,"facility fixture level failed");
			}
			OriginalNeed(Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute,TileXY(24,26),RAILTYPE_RAIL,Axis::X,7,7,STAT_CLASS_DFLT,0,NEW_STATION,true).Succeeded(),"native7x7station failed");
			OriginalNeed(Command<Commands::BuildRailStation>::Do(DoCommandFlag::Execute,TileXY(35,26),RAILTYPE_RAIL,Axis::Y,4,4,STAT_CLASS_DFLT,0,NEW_STATION,true).Succeeded(),"native rotated station failed");
			for(unsigned i=0;i<4;++i)OriginalNeed(Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute,TileXY(25+3*i,37),RAILTYPE_RAIL,static_cast<DiagDirection>(i)).Succeeded(),"native depot direction failed");
			for(unsigned i=0;i<2;++i){const auto tile=TileXY(25+6*i,40);OriginalNeed(Command<Commands::BuildRail>::Do(DoCommandFlag::Execute,tile,RAILTYPE_RAIL,AxisToTrack(static_cast<Axis>(i)),false).Succeeded(),"native waypoint support failed");OriginalNeed(Command<Commands::BuildRailWaypoint>::Do(DoCommandFlag::Execute,tile,static_cast<Axis>(i),1,1,STAT_CLASS_WAYP,0,NEW_STATION,true).Succeeded(),"native waypoint failed");}
			if(this->roads) {
				AutoRestoreBackup available(Company::Get(_local_company)->avail_roadtypes,RoadTypes{ROADTYPE_ROAD,ROADTYPE_TRAM});
				std::vector<TileIndex> road_sites;
				for(unsigned i=0;i<24;++i) {
					const auto build=[&](DoCommandFlags flags,TileIndex tile)->CommandCost {
						if(i>=16)return Command<Commands::BuildRoadDepot>::Do(flags,tile,i>=20?ROADTYPE_TRAM:ROADTYPE_ROAD,static_cast<DiagDirection>(i%4));
						const bool tram=i>=12;const unsigned gfx=tram?4+i%2:i%6;const auto type=(tram?i<14:i<6)?RoadStopType::Bus:RoadStopType::Truck;
						return Command<Commands::BuildRoadStop>::Do(flags,tile,1,1,type,gfx>=4,static_cast<DiagDirection>(gfx>=4?gfx-4:gfx),tram?ROADTYPE_TRAM:ROADTYPE_ROAD,RoadStopClassID{0},0,i?NEW_STATION:StationID::Invalid(),i!=0);
					};
					TileIndex tile=i?INVALID_TILE:TileXY(24,33);
					if(i)for(unsigned y=33;y<=41 && tile==INVALID_TILE;++y)for(unsigned x=24;x<=40;++x){const auto candidate=TileXY(x,y);if(IsTileType(candidate,TileType::Clear) && std::ranges::none_of(road_sites,[&](auto used){return std::abs(int(x)-int(TileX(used)))<2 && std::abs(int(y)-int(TileY(used)))<2;}) && build({},candidate).Succeeded()){tile=candidate;break;}}
					OriginalNeed(tile!=INVALID_TILE && build({},tile).Succeeded(),"native road facility has no command-valid site"+std::to_string(i));
					const auto result=build(DoCommandFlag::Execute,tile);OriginalNeed(result.Succeeded(),"native road facility query/execute mismatch"+std::to_string(i)+" error="+std::to_string(result.GetErrorMessage().base()));road_sites.push_back(tile);
					if(!i)OriginalNeed(GetStationIndex(tile)==GetStationIndex(TileXY(24,26)),"native adjacent bus did not join rail station");
				}
			}
			const float h=TileHeight(TileXY(24,26))*.25f;const auto &frame=runtime.InspectionFrame();OriginalNeed(CenterOnSelectionBounds({{23,h,25},{42,h+2,float(end_y)}},float(frame.extent.drawable_width)/frame.extent.drawable_height),"facility camera rejected");
			this->phase=1;
		} else {
			const auto &frame=runtime.InspectionFrame();const auto root=Snapshot::LatestTickSnapshot();if(frame.source!=root)return false;
			const auto wanted=GetStrategyCameraState(float(frame.extent.drawable_width)/frame.extent.drawable_height),shown=GetStrategyPresentationCamera(float(frame.extent.drawable_width)/frame.extent.drawable_height);if(!wanted || !shown || std::abs(wanted->distance-shown->distance)>.01f || std::hypot(wanted->target.x-shown->target.x,wanted->target.y-shown->target.y,wanted->target.z-shown->target.z)>.01f)return false;
			const auto stats=runtime.Statistics();if(stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
			std::set<RenderObjectKey> expected;
			for(const auto &[address,chunk]:*root->chunks)for(const auto &s:*chunk.structures)if(Frontend::IsVoxelRailFacility(s) || (this->roads && Frontend::IsVoxelRoadFacility(s)))expected.insert(s.key);
			OriginalNeed(expected.size()>=(this->roads?31u:8u),"native fixture lacks station waypoint or depot roots");
			std::set<RenderObjectKey> visible;
			for(const auto &view:runtime.InspectionProxies())if(expected.contains(view.actor.key)) {
				OriginalNeed(bool(view.actor.geometry),"native rail facility still uses diagnostic proxy");OriginalNeed(Scene::ValidateMeshDescriptor(*view.actor.geometry),"native rail facility mesh invalid");OriginalNeed(visible.insert(view.actor.key).second,"native rail facility root duplicated");
				const auto facets=std::ranges::count_if(frame.ObjectFacets(),[&](const auto &face){return face.key==view.actor.key;});OriginalNeed(size_t(facets)==view.actor.geometry->indices.size()/3,"native exact facility facets differ from displayed owned mesh");
			}
			OriginalNeed(visible==expected,"native rail facility roots missing");OriginalNeed(World3D::IsActive() && World3D::GetLastRendererFailure().empty(),"native facility renderer failed");
			OriginalCapture(driver,this->roads?"road-facilities.png":"rail-facilities.png");const auto trace=Frontend::ProcessRenderGuard().Trace();OriginalNeed(trace.classic[0]==0 && trace.classic[1]>0 && trace.classic[2]>0,"native facility world-raster contract violated");
			std::printf("W43-%s native facilityRoots=%zu authoredMeshes=1 exactFacets=1 worldRaster=0 physicalFocusTest=0\n",this->roads?"002":"001",visible.size());std::fflush(stdout);return true;
		}
		this->present=witness.present_sequence;return false;
	}
};
struct OriginalDepotBridgeProbe {
	unsigned phase=0,index=0;uint64_t present=0;std::vector<World3D::TestFixture::DepotBridgeSite> sites;std::string crossed; ///< Buildings the bridge passes through.
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		OriginalNeed(Company::IsValidID(_local_company),"depot bridge company missing");AutoRestoreBackup company(_current_company,_local_company);_cursor.pos={0,0};_cursor.in_window=false;
		if(const auto viewport=GetNativeStrategyViewport()){auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;OriginalNeed(AdvanceStrategyNavigation(.05,false,focus,*viewport)>0,"depot bridge pose clock rejected");MarkWholeScreenDirty();}
		World3DRuntimeFrameWitness witness{};std::string error;OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);if(witness.present_sequence<=this->present+1)return false;auto &runtime=*driver.world3d_landscape_runtime;
		if(this->phase==0) {
			CloseNonVitalWindows();ResetObjectToPlace();OriginalNeed(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"depot bridge pause failed");this->sites=TestFixture::CreateDepotBridgeSites(OriginalNeed);OriginalNeed(this->sites.size()==16,"depot bridge family/direction inventory differs");OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"depot bridge publication failed");this->phase=1;
		} else {
			const auto &frame=runtime.InspectionFrame();if(frame.source!=Snapshot::LatestTickSnapshot())return false;const auto stats=runtime.Statistics();if(stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
			const auto &site=this->sites.at(this->index);const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,site.depot.base()),bridge=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,site.head.base());if(this->phase!=1){const auto shown_in=GetNativeStrategyViewport();const auto settled=shown_in?GetStrategyFrameCamera(*shown_in):std::nullopt;if(!settled || settled->matrices.view_projection.values!=frame.camera.view_projection.values)return false;}std::string why;const auto whole=this->phase==1?std::optional(OriginalModels::Place(frame,key)):OriginalModels::CheckStructure(frame,key,why);OriginalNeed(bool(whole),"depot under a bridge "+std::to_string(this->index)+": "+why);
			if(this->phase==1) {
				auto bounds=*whole;bounds.min.x-=1;bounds.min.z-=1;bounds.max.x+=1;bounds.max.z+=1;bounds.max.y=GetBridgeHeight(site.head)*.25f+.5f;OriginalNeed(CenterOnSelectionBounds(bounds,float(frame.extent.drawable_width)/frame.extent.drawable_height),"depot bridge camera rejected");this->phase=2;
			} else {
				const auto viewport=GetNativeStrategyViewport();const auto camera=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;if(!camera || camera->matrices.view_projection.values!=frame.camera.view_projection.values)return false;
				const auto ground=GetTileMaxZ(site.depot)*.25f;OriginalNeed(whole->max.y<=ground+3*World3D::Coordinate::HEIGHT_SCALE && GetBridgeHeight(site.head)-GetTileMaxZ(site.depot)==3,"depot bridge height envelope differs");
				const auto body=OriginalModels::Object(frame,key);const auto [deck,supports]=OriginalModels::DeckAndSupports(frame,site.depot);OriginalNeed(!deck.empty(),"no bridge over the building");const auto checked=deck.size();const auto wrong=OriginalModels::CheckBridge(frame,site.depot);OriginalNeed(wrong.empty(),wrong);const auto crossings=OriginalModels::Crossings(body,deck),standing=OriginalModels::Crossings(body,supports);if(crossings)this->crossed+=" deck/"+std::to_string(this->index);if(standing)this->crossed+=" supports/"+std::to_string(this->index);std::printf("bridge over depot %u deck=%zu supports=%zu\n",this->index,crossings,standing);std::fflush(stdout);
				const auto facets=std::ranges::count_if(frame.ObjectFacets(),[&](const auto &f){return f.key==key;});
				World3DVisualCapture oracle;OriginalNeed(driver.world3d_runtime_owner->CaptureVisual(oracle,error),error);size_t depot_pixels=0,bridge_samples=0;for(size_t i=0;i<oracle.depth.size();++i){const auto *rgb=oracle.ids.rgba.data()+4*i;const auto id=oracle.ids.table.Decode({rgb[0],rgb[1],rgb[2]});if(id)depot_pixels+=id->object==key && id->layer==Scene::RenderLayer::OpaqueObjects;}
				// GPU IDs identify chunk batches; CPU bridge facets identify the native head.
				// Correlate the same physical pixel with its native head ray and actual D32.
				const auto canvas=Backend::GuiCanvasCoordinates(frame.extent,_screen.width,_screen.height);OriginalNeed(bool(canvas),"depot bridge GUI canvas missing");
				for(const auto &mesh:OriginalModels::Meshes(frame))for(size_t face=0;bridge_samples<16 && face<mesh->faces.size();++face) {
					const auto &f=mesh->faces[face];if(f.role!=Landscape::SurfaceRole::Bridge || f.owner!=bridge || f.wall || f.x!=TileX(site.depot) || f.y!=TileY(site.depot))continue;Vec3 centre{};for(unsigned c=0;c<3;++c){const auto p=mesh->vertices[mesh->indices[3*face+c]].position;centre.x+=p.x/3;centre.y+=p.y/3;centre.z+=p.z/3;}
					const auto logical=Picking::SelectionScreenPoint(frame.camera,{centre,centre},frame.viewport);if(!logical)continue;const auto gui=Backend::ToDrawable(*logical,*canvas);if(FindWindowFromPt(gui.x,gui.y)!=GetMainWindow())continue;const auto pixel=Backend::ToDrawable(*logical,frame.extent);if(!Backend::IsOnDrawable(pixel,frame.extent))continue;
					const auto hit=runtime.PickScene(pixel,frame.extent,frame.extent.drawable_width,frame.extent.drawable_height,frame.generation,frame.source);if(!hit || !hit->route_surface || hit->key!=bridge || hit->tile!=Picking::PickTile{TileX(site.depot),TileY(site.depot)})continue;
					const auto offset=size_t(pixel.y)*oracle.ids.width+pixel.x;const auto *rgb=oracle.ids.rgba.data()+4*offset;const auto id=oracle.ids.table.Decode({rgb[0],rgb[1],rgb[2]});OriginalNeed(id && id->object.category==RenderObjectCategory::Tile && id->object.generation==frame.source->world_epoch && id->layer==Scene::RenderLayer::Infrastructure,"bridge physical sample lacks current native infrastructure batch GPU ID");
					const double point[]{hit->point.x,hit->point.y,hit->point.z,1};std::array<double,4> clip{};for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c)clip[r]+=frame.camera.view_projection.values[c*4+r]*point[c];OriginalNeed(clip[3]>0,"bridge sample has invalid clip depth");const double expected=oracle.reverse_depth?1-clip[2]/clip[3]:clip[2]/clip[3];const double delta=std::abs(oracle.depth[offset]-expected);
					if(!bridge_samples || delta>2e-5)std::printf("W43-007 depth family=%u direction=%u batchId=%u nativeHead=%u gpu=%g expected=%g error=%g\n",unsigned(site.family),unsigned(site.direction),id->object.authoritative_id,bridge.authoritative_id,double(oracle.depth[offset]),expected,delta);OriginalNeed(delta<=2e-5,"bridge actual D32 differs from nearest native bridge facet");++bridge_samples;
				}
				OriginalCapture(driver,("depot-bridge-family"+std::to_string(site.family)+"-dir"+std::to_string(site.direction)+".png").c_str());std::printf("W43-007 native family=%u direction=%u depotPixels=%zu bridgeDepthSamples=%zu bridgeFaces=%zu exactFacets=%zu roof21=1 groundSupportJoint=native worldRaster=0 physicalFocusTest=0\n",unsigned(site.family),unsigned(site.direction),depot_pixels,bridge_samples,checked,size_t(facets));std::fflush(stdout);OriginalNeed(depot_pixels>0 && bridge_samples>=4,"depot GPU ID or correlated low bridge D32 samples invisible");
				if(++this->index==this->sites.size()){OriginalNeed(this->crossed.empty(),"the bridge passes through buildings:"+this->crossed);return true;}this->phase=1;
			}
		}
		this->present=witness.present_sequence;return false;
	}
};
struct OriginalRoadWaypointProbe {
	unsigned phase=0,index=0;uint64_t present=0;std::vector<World3D::TestFixture::RoadWaypointSite> sites;
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		OriginalNeed(Company::IsValidID(_local_company),"road waypoint company missing");AutoRestoreBackup company(_current_company,_local_company);_cursor.pos={0,0};_cursor.in_window=false;
		if(const auto viewport=GetNativeStrategyViewport()){auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;OriginalNeed(AdvanceStrategyNavigation(.05,false,focus,*viewport)>0,"road waypoint pose clock rejected");MarkWholeScreenDirty();}
		World3DRuntimeFrameWitness witness{};std::string error;OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);if(witness.present_sequence<=this->present+1)return false;auto &runtime=*driver.world3d_landscape_runtime;
		if(this->phase==0) {
			CloseNonVitalWindows();ResetObjectToPlace();OriginalNeed(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"road waypoint pause failed");this->sites=TestFixture::CreateRoadWaypointSites(OriginalNeed);OriginalNeed(this->sites.size()==6,"road waypoint native inventory differs");OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"road waypoint publication failed");this->phase=1;
		} else {
			const auto &frame=runtime.InspectionFrame();if(frame.source!=Snapshot::LatestTickSnapshot())return false;const auto stats=runtime.Statistics();if(stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
			const auto &site=this->sites.at(this->index);const auto views=runtime.InspectionProxies();if(this->phase!=1){const auto shown_in=GetNativeStrategyViewport();const auto settled=shown_in?GetStrategyFrameCamera(*shown_in):std::nullopt;if(!settled || settled->matrices.view_projection.values!=frame.camera.view_projection.values)return false;}std::string why;const auto whole=this->phase==4?std::nullopt:this->phase==1?std::optional(OriginalModels::Place(frame,site.key)):OriginalModels::CheckStructure(frame,site.key,why);OriginalNeed(this->phase==4 || whole,"road waypoint "+std::to_string(this->index)+": "+why);
			if(this->phase==1) {auto bounds=*whole;bounds.min.x-=.5f;bounds.min.z-=.5f;bounds.max.x+=.5f;bounds.max.z+=.5f;OriginalNeed(CenterOnSelectionBounds(bounds,float(frame.extent.drawable_width)/frame.extent.drawable_height),"road waypoint camera rejected");this->phase=2;}
			else {
				const auto viewport=GetNativeStrategyViewport();const auto camera=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;if(!camera || camera->matrices.view_projection.values!=frame.camera.view_projection.values)return false;
				World3DVisualCapture oracle;OriginalNeed(driver.world3d_runtime_owner->CaptureVisual(oracle,error),error);size_t pixels=0;for(size_t i=0;i<oracle.depth.size();++i){const auto *rgb=oracle.ids.rgba.data()+4*i;const auto id=oracle.ids.table.Decode({rgb[0],rgb[1],rgb[2]});if(id && id->object==site.key && id->layer==Scene::RenderLayer::OpaqueObjects)++pixels;}
				const auto facets=std::ranges::count_if(frame.ObjectFacets(),[&](const auto &f){return f.key==site.key;});const auto prefix="road-waypoint-mode"+std::to_string(site.mode)+"-axis"+std::to_string(site.axis);
				if(this->phase==2 || this->phase==3) {
					OriginalNeed(pixels>0,"road waypoint is not visible");const auto map=OriginalMapWords();const auto money=Company::Get(_local_company)->money;const auto random=_random;
					if(this->phase==3) {
						const Ray3 ray{{TileX(site.middle)+.5f,GetTileMaxZ(site.middle)*.25f+2,TileY(site.middle)+.5f},{0,-1,0}};for(const auto &t:OriginalModels::Object(frame,site.key))OriginalNeed(!Picking::RayTriangle(ray,t.at[0],t.at[1],t.at[2]),"road waypoint sparse middle still occupied");
						const Vec3 point{TileX(site.middle)+.5f,GetTileMaxZ(site.middle)*.25f+3.f/32,TileY(site.middle)+.5f};const auto logical=Picking::SelectionScreenPoint(frame.camera,{point,point},frame.viewport);OriginalNeed(bool(logical),"road waypoint sparse middle projection missing");const auto pixel=Backend::ToDrawable(*logical,frame.extent);OriginalNeed(Backend::IsOnDrawable(pixel,frame.extent),"road waypoint sparse middle offscreen");const auto hit=runtime.PickScene(pixel,frame.extent,frame.extent.drawable_width,frame.extent.drawable_height,frame.generation,frame.source);OriginalNeed(hit && hit->key==Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,site.middle.base()),"road waypoint sparse middle did not pick remaining native road");
						const auto offset=size_t(pixel.y)*oracle.ids.width+pixel.x;const auto *rgb=oracle.ids.rgba.data()+4*offset;const auto id=oracle.ids.table.Decode({rgb[0],rgb[1],rgb[2]});OriginalNeed(id && id->object.category==RenderObjectCategory::Tile && id->object.generation==frame.source->world_epoch,"road waypoint sparse middle GPU ID is not native terrain/road");OriginalNeed(oracle.reverse_depth?oracle.depth[offset]>0:oracle.depth[offset]<1,"road waypoint sparse middle has background depth");
					}
					OriginalCapture(driver,(prefix+(this->phase==2?"-built.png":"-sparse.png")).c_str());OriginalNeed(OriginalMapWords()==map && Company::Get(_local_company)->money==money && _random.state[0]==random.state[0] && _random.state[1]==random.state[1],"road waypoint readonly checks mutated simulation");std::printf("W43-008 native mode=%u axis=%u stage=%s gpuPixels=%zu exactFacets=%zu worldRaster=0 physicalFocusTest=0\n",unsigned(site.mode),unsigned(site.axis),this->phase==2?"built":"sparse",pixels,size_t(facets));std::fflush(stdout);
					if(this->phase==2){OriginalNeed(Command<Commands::RemoveFromRoadWaypoint>::Do(DoCommandFlag::Execute,site.middle,site.middle).Succeeded(),"road waypoint middle removal failed");this->phase=3;}
					else{for(const auto tile:{site.head,site.last})OriginalNeed(Command<Commands::RemoveFromRoadWaypoint>::Do(DoCommandFlag::Execute,tile,tile).Succeeded(),"road waypoint final removal failed");this->phase=4;}OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"road waypoint removal publication failed");
				} else {
					OriginalNeed(std::ranges::none_of(views,[&](const auto &v){return v.actor.key==site.key || v.actor.pick.key==site.key;}) && facets==0 && pixels==0,"road waypoint stale root/facets/pixels");OriginalNeed(std::ranges::none_of(oracle.ids.table.Keys(),[&](const auto &id){return id.object==site.key;}),"road waypoint stale GPU ID key");OriginalCapture(driver,(prefix+"-removed.png").c_str());std::printf("W43-008 native mode=%u axis=%u stage=removed ghostRoots=0 ghostFacets=0 ghostIds=0 worldRaster=0 physicalFocusTest=0\n",unsigned(site.mode),unsigned(site.axis));std::fflush(stdout);if(++this->index==this->sites.size())return true;this->phase=1;
				}
			}
		}
		this->present=witness.present_sequence;return false;
	}
};
}
