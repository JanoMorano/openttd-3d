/* OpenTTD-3D, GNU GPL version 2. Test-owned GPU submission, not focused cursor acceptance. */
#include "../world3d/frontend/original_facility_placement.h"
#include "../world3d/coordinate.h"
#include "../world3d/ui/construction_presenter.h"
#include "../widgets/airport_widget.h"
#include "../core/random_func.hpp"
namespace {
void OriginalFacilityGpuStatus(World3D::Backend::Status status,const char *stage) {
	if(!status)throw std::runtime_error(std::string(stage)+": "+status.GetError().DebugMessage());
}
uint64_t OriginalFacilityGpuToken(World3D::Backend::Result<uint64_t> result,const char *stage) {
	if(!result)throw std::runtime_error(std::string(stage)+": "+result.GetError().DebugMessage());return result.Value();
}
struct OriginalFacilityToolsProbe {
	unsigned phase=0,index=0,variant=0;uint64_t present=0,mesh=0,material=0,object=0;
	TileIndex land=INVALID_TILE,water=INVALID_TILE;Window *picker=nullptr;
	World3DResourceCounts baseline{};std::vector<uint64_t> before;Money money{};decltype(_random) random{};
	std::optional<World3D::UI::ConstructionPreview> preview;World3D::UI::NativeConstructionPresenter presenter;
	static constexpr std::array<const char *,4> names{"rail","road","air","water"};
	void Clear(World3DRuntimeOwner &owner) {
		OriginalFacilityGpuStatus(owner.WaitIdle(),"facility GPU cleanup fence");
		if(this->object){OriginalFacilityGpuStatus(owner.DestroyNativeObject(this->object),"facility GPU object cleanup");this->object=0;}
		if(this->mesh){OriginalFacilityGpuStatus(owner.DestroyNativeMesh(this->mesh),"facility GPU mesh cleanup");this->mesh=0;}
		if(this->material){OriginalFacilityGpuStatus(owner.DestroyNativeMaterial(this->material),"facility GPU material cleanup");this->material=0;}
	}
	void Setup() {
		using namespace World3D;
		OriginalNeed(Map::SizeX()==512 && Map::SizeY()==512,"facility GPU requires512map");CloseNonVitalWindows();ResetObjectToPlace();
		OriginalNeed(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"facility GPU pause failed");
		{AutoRestoreBackup funds(Company::Get(_local_company)->money,Money{1'000'000'000});AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup actor(_current_company,CompanyID{OWNER_NONE});
			OriginalNeed(ExtractCommandCost(Command<Commands::ClearArea>::Do(DoCommandFlag::Execute,TileXY(127,127),TileXY(80,80),false)).Succeeded(),"facility GPU clear failed");const auto level=ExtractCommandCost(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute,TileXY(127,127),TileXY(80,80),false,LevelMode::Level));OriginalNeed(level.Succeeded() || level.GetErrorMessage()==STR_ERROR_ALREADY_LEVELLED,"facility GPU level failed");}
		for(unsigned y=80;y<120 && this->land==INVALID_TILE;++y)for(unsigned x=80;x<120;++x){const auto tile=TileXY(x,y);if(Command<Commands::BuildAirport>::Do({},tile,0,0,StationID::Invalid(),false).Succeeded() && Command<Commands::BuildRailStation>::Do({},tile,RAILTYPE_RAIL,Axis::X,2,3,STAT_CLASS_DFLT,0,StationID::Invalid(),false).Succeeded() && Command<Commands::BuildRoadStop>::Do({},tile,1,1,RoadStopType::Bus,true,DiagDirection::NE,ROADTYPE_ROAD,ROADSTOP_CLASS_DFLT,0,StationID::Invalid(),false).Succeeded()){this->land=tile;break;}}
		OriginalNeed(this->land!=INVALID_TILE,"facility GPU no native land site");
		for(auto tile:Map::Iterate())if(TileX(tile)>8 && TileY(tile)>8 && TileX(tile)+8<Map::MaxX() && TileY(tile)+8<Map::MaxY() && Command<Commands::BuildShipDepot>::Do({},tile,Axis::X).Succeeded()){this->water=tile;break;}
		OriginalNeed(this->water!=INVALID_TILE,"facility GPU no native water site");OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"facility GPU source publication failed");this->before=OriginalMapWords();this->money=Company::Get(_local_company)->money;this->random=_random;
	}
	TileIndex Target() const {return this->index/2==3?(this->index%2?this->land:this->water):(this->index%2?this->water:this->land);}
	std::optional<World3D::Frontend::FacilityIntent> Read() const {
		const auto tile=this->Target();const Point point{int(TileX(tile)*16+8),int(TileY(tile)*16+8)};
		switch(this->index/2){case 0:return ReadOriginalRailFacilityPlacement(point);case 1:return ReadOriginalRoadFacilityPlacement(point);case 2:return ReadOriginalAirFacilityPlacement(point);default:return ReadOriginalWaterFacilityPlacement(point);}
	}
	void Select(const World3D::Picking::TerrainInspectionFrame &frame) {
		CloseNonVitalWindows();ResetObjectToPlace();Window *toolbar=nullptr;
		switch(this->index/2) {
			case 0:toolbar=ShowBuildRailToolbar(RAILTYPE_RAIL);OriginalNeed(toolbar,"facility GPU rail toolbar missing");toolbar->OnClick({},WID_RAT_BUILD_STATION,1);this->picker=FindWindowById(WindowClass::BuildStation,TransportType::Rail);OriginalNeed(this->picker,"facility GPU rail picker missing");this->picker->OnClick({},WID_BRAS_PLATFORM_DIR_X,1);this->picker->OnClick({},WID_BRAS_PLATFORM_NUM_2,1);this->picker->OnClick({},WID_BRAS_PLATFORM_LEN_3,1);this->picker->OnClick({},WID_BRAS_HIGHLIGHT_OFF,1);break;
			case 1:toolbar=ShowBuildRoadToolbar(ROADTYPE_ROAD);OriginalNeed(toolbar,"facility GPU road toolbar missing");toolbar->OnClick({},WID_ROT_BUS_STATION,1);this->picker=FindWindowById(WindowClass::BuildBusStation,TransportType::Road);OriginalNeed(this->picker,"facility GPU road picker missing");this->picker->OnClick({},WID_BROS_STATION_X,1);this->picker->OnClick({},WID_BROS_LT_OFF,1);break;
			case 2:toolbar=ShowBuildAirToolbar();OriginalNeed(toolbar,"facility GPU air toolbar missing");toolbar->OnClick({},WID_AT_AIRPORT,1);this->picker=FindWindowById(WindowClass::BuildStation,TransportType::Air);OriginalNeed(this->picker,"facility GPU air picker missing");this->picker->OnDropdownSelect(WID_AP_CLASS_DROPDOWN,APC_SMALL.base(),0);this->picker->OnClick({},WID_AP_BTN_DONTHILIGHT,1);break;
			default:toolbar=ShowBuildDocksToolbar();OriginalNeed(toolbar,"facility GPU water toolbar missing");toolbar->OnClick({},WID_DT_DEPOT,1);this->picker=FindWindowById(WindowClass::BuildDepot,TransportType::Water);OriginalNeed(this->picker,"facility GPU water picker missing");this->picker->OnClick({},WID_BDD_X,1);break;
		}
		this->picker->left=8;this->picker->top=64;const auto tile=this->Target();const float x=TileX(tile),z=TileY(tile),h=TileHeight(tile)*World3D::Coordinate::HEIGHT_SCALE;
		OriginalNeed(World3D::CenterOnSelectionBounds({{x-7,h,z-7},{x+9,h+2,z+9}},float(frame.extent.drawable_width)/frame.extent.drawable_height),"facility GPU camera rejected");
	}
	void Install(VideoDriver_Cocoa &driver) {
		using namespace World3D;auto &runtime=*driver.world3d_landscape_runtime;const auto &frame=runtime.InspectionFrame();const auto copied=this->Read();OriginalNeed(bool(copied),"facility GPU native picker copy missing");
		auto terrain=frame.meshes;for(const auto &part:frame.indexed_terrain)terrain.push_back(part.mesh);
		std::vector<Frontend::PresentedPickTriangle> facets;for(const auto &mesh:terrain)for(size_t i=0;i<mesh->faces.size();++i){const auto &face=mesh->faces[i];if(face.wall || face.owner.category!=RenderObjectCategory::Tile)continue;Frontend::PresentedPickTriangle triangle;triangle.key=face.owner;triangle.tile={face.x,face.y};triangle.layer=Picking::PickLayer::Terrain;for(unsigned c=0;c<3;++c)triangle.positions[c]=mesh->vertices[mesh->indices[3*i+c]].position;facets.push_back(triangle);}
		auto result=this->presenter.Query({frame.source->world_epoch,_local_company.base(),*copied},{frame.generation,frame.source->revision,frame.source->world_epoch},facets);OriginalNeed(bool(result),result?"":"facility GPU query: "+result.GetError().DebugMessage());this->preview=std::move(result.Value());
		OriginalNeed(this->preview->query.cost.Succeeded()==(this->index%2==0),"facility GPU valid/rejected native query differs");OriginalNeed(this->preview->geometry && Scene::ValidateMeshDescriptor(*this->preview->geometry),"facility GPU preview has no valid volume");
		const auto occupied=Frontend::ReadNativeFacilityFootprint(*copied);OriginalNeed(this->preview->affected==occupied,"facility GPU occupied cells differ");OriginalNeed((!this->preview->coverage.empty())==(this->index==0 && this->variant==1),"facility GPU coverage toggle differs");
		auto &owner=*driver.world3d_runtime_owner;std::string error;OriginalNeed(owner.GetResourceCounts(this->baseline,error),error);
		this->mesh=OriginalFacilityGpuToken(owner.CreateNativeMesh(*this->preview->geometry,false),"facility GPU mesh");Scene::MaterialDescriptor material;material.mode=Scene::MaterialMode::Emissive;material.double_sided=true;material.cast_shadows=false;material.receive_shadows=false;
		this->material=OriginalFacilityGpuToken(owner.CreateNativeMaterial(material),"facility GPU material");const RenderObjectKey key{RenderObjectCategory::Effect,UINT32_MAX-1,frame.source->world_epoch};
		this->object=OriginalFacilityGpuToken(owner.CreateNativeObject(this->mesh,this->material,{Backend::MeshHandle::FromValue(this->mesh),Backend::MaterialHandle::FromValue(this->material),key,{},Scene::RenderLayer::Effects}),"facility GPU object");
		World3DResourceCounts now{};OriginalNeed(owner.GetResourceCounts(now,error),error);OriginalNeed(now.meshes==this->baseline.meshes+1 && now.materials==this->baseline.materials+1 && now.objects==this->baseline.objects+1,"facility GPU owned allocation delta differs");
	}
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		OriginalNeed(Company::IsValidID(_local_company),"facility GPU local company missing");AutoRestoreBackup company(_current_company,_local_company);_cursor.pos={0,0};_cursor.in_window=false;
		if(const auto viewport=GetNativeStrategyViewport()){auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;OriginalNeed(AdvanceStrategyNavigation(.05,false,focus,*viewport)>0,"facility GPU pose clock rejected");MarkWholeScreenDirty();}
		World3DRuntimeFrameWitness witness{};std::string error;OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);if(witness.present_sequence<=this->present+1)return false;auto &runtime=*driver.world3d_landscape_runtime;auto &owner=*driver.world3d_runtime_owner;
		_settings_client.gui.world3d_clouds=false; // Clouds come and go; the test counts native resources.
		if(this->phase==0){this->Setup();this->phase=1;}
		else {
			const auto &frame=runtime.InspectionFrame();if(frame.source!=Snapshot::LatestTickSnapshot())return false;const auto stats=runtime.Statistics();if(stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
			if(this->phase==1){this->Select(frame);this->phase=2;}
			else {
				const auto viewport=GetNativeStrategyViewport();const auto current=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;if(!current || current->matrices.view_projection.values!=frame.camera.view_projection.values)return false;
				if(this->phase==2){this->Install(driver);this->phase=3;}
				else if(this->phase==3) {
					World3DVisualCapture oracle;OriginalNeed(owner.CaptureVisual(oracle,error),error);const RenderObjectKey key{RenderObjectCategory::Effect,UINT32_MAX-1,frame.source->world_epoch};size_t pixels=0,red=0,green=0,blue=0;
					for(size_t i=0;i<oracle.depth.size();++i){const auto *rgb=oracle.ids.rgba.data()+4*i;const auto decoded=oracle.ids.table.Decode({rgb[0],rgb[1],rgb[2]});if(!decoded || decoded->object!=key)continue;++pixels;const auto *colour=oracle.colour.data()+4*i;red+=colour[0]>colour[1]+20 && colour[0]>colour[2]+20;green+=colour[1]>colour[0]+20 && colour[1]>colour[2]+20;blue+=colour[2]>colour[0]+20 && colour[2]>colour[1]+20;}
					const auto name=std::string("facility-tools-")+names[this->index/2]+(this->index%2?"-rejected":this->variant==1?"-coverage":this->variant==2?"-coverage-off":"-valid")+".png";OriginalCapture(driver,name.c_str());
					std::printf("W43-005 native %s gpuPixels=%zu red=%zu green=%zu blue=%zu occupied=%zu coverage=%zu directGpuSubmission=1 productionCursorRoute=deferred physicalFocusTest=0\n",name.c_str(),pixels,red,green,blue,this->preview->affected.size(),this->preview->coverage.size());std::fflush(stdout);
					OriginalNeed(pixels>0 && (this->index%2?red:green)>0,"facility GPU ID/owned colour not visible");OriginalNeed((blue>0)==(this->index==0 && this->variant==1),"facility GPU blue coverage differs");OriginalNeed(OriginalMapWords()==this->before && Company::Get(_local_company)->money==this->money && _random.state[0]==this->random.state[0] && _random.state[1]==this->random.state[1],"facility GPU preview mutated simulation");this->Clear(owner);
					World3DResourceCounts now{};OriginalNeed(owner.GetResourceCounts(now,error),error);OriginalNeed(now.meshes==this->baseline.meshes && now.materials==this->baseline.materials && now.objects==this->baseline.objects,"facility GPU cleanup leaked resources");this->phase=4;
				} else {
					World3DVisualCapture oracle;OriginalNeed(owner.CaptureVisual(oracle,error),error);OriginalNeed(std::ranges::none_of(oracle.ids.table.Keys(),[](const auto &key){return key.object.category==RenderObjectCategory::Effect && key.object.authoritative_id==UINT32_MAX-1;}),"facility GPU ghost key after cleanup");
					if(this->index==0 && this->variant<2){++this->variant;this->picker=FindWindowById(WindowClass::BuildStation,TransportType::Rail);OriginalNeed(this->picker,"the rail station window closed by itself");this->picker->OnClick({},this->variant==1?WID_BRAS_HIGHLIGHT_ON:WID_BRAS_HIGHLIGHT_OFF,1);this->phase=2;}
					else{ResetObjectToPlace();this->preview.reset();this->variant=0;if(++this->index==8){const auto trace=Frontend::ProcessRenderGuard().Trace();OriginalNeed(trace.classic[0]==0 && trace.classic[1]>0 && trace.classic[2]>0,"facility GPU raster contract violated");return true;}this->phase=1;}
				}
			}
		}
		this->present=witness.present_sequence;return false;
	}
};
}
