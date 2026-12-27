/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/* Included only by the opt-in Cocoa test owner after its native helpers. */
#include "../world3d/frontend/world_input.h"
#include "../world3d/frontend/selection.h"
#include "../world3d/ui/views/facility_info.h"
#include "../world3d/ui/views/structure_info.h"
#include "../station_base.h"
#include "../station_cmd.h"
#include "../station_map.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../road_cmd.h"
#include "../newgrf_roadstop.h"
#include "../depot_func.h"
#include "../object_base.h"
#include "../object_map.h"
#include "../window_func.h"
#include "../table/strings.h"

static void NativeInformationFixtures(World3DFrontend &front)
{
	using namespace UI;
	std::string error; auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());
	GenerationNeed(front.Menu()->CurrentPhase()==Phase::Menu,"inspection fixture requires retired shipping world");
	GenerationNeed(front.SetMenuVisible(false,error),error);
	const char *save=std::getenv("WORLD3D_INSPECTION_SAVE"); GenerationNeed(save,"inspection native save missing");
	AutoRestoreBackup mode(_game_mode,GameMode::Normal); Snapshot::StopTickSnapshotSource();
	GenerationNeed(SaveOrLoad(save,SaveLoadOperation::Load,DetailedFileType::GameFile,Subdirectory::None,false)==SaveLoadResult::Ok,"original native inspection save load failed");
	GenerationNeed(VideoDriver::GetInstance()==&driver,"fixture replaced Cocoa driver");
	GenerationNeed(Company::GetNumItems()>0,"original fixture company missing");
	const auto company=(*Company::Iterate().begin())->index;
	AutoRestoreBackup current(_current_company,company); AutoRestoreBackup local(_local_company,company);
	std::vector<TileIndex> reserved;
	for(TileIndex tile:Map::Iterate()) if(IsTileType(tile,TileType::Station)) reserved.push_back(tile);
	const auto place=[&](auto command) {
		for(TileIndex tile:Map::Iterate()) if(IsValidTile(tile) && (IsTileType(tile,TileType::Clear)||IsTileType(tile,TileType::Water)) &&
			std::none_of(reserved.begin(),reserved.end(),[&](auto other){return std::abs(int(TileX(tile))-int(TileX(other)))<12 && std::abs(int(TileY(tile))-int(TileY(other)))<12;}) && command(DoCommandFlags{},tile).Succeeded()) {
			GenerationNeed(command(DoCommandFlag::Execute,tile).Succeeded(),"original facility authoring failed"); reserved.push_back(tile); return tile;
		}
		throw std::runtime_error("no original-command-valid native facility fixture site");
	};
	place([](auto flags,auto tile){return Command<Commands::BuildRoadStop>::Do(flags,tile,1,1,RoadStopType::Bus,false,DiagDirection::NW,ROADTYPE_ROAD,RoadStopClassID{0},0,StationID::Invalid(),true);});
	place([](auto flags,auto tile){return Command<Commands::BuildRoadStop>::Do(flags,tile,1,1,RoadStopType::Truck,false,DiagDirection::NW,ROADTYPE_ROAD,RoadStopClassID{0},0,StationID::Invalid(),true);});
	place([](auto flags,auto tile){return Command<Commands::BuildAirport>::Do(flags,tile,0,0,StationID::Invalid(),true);});
	place([](auto flags,auto tile){return Command<Commands::BuildDock>::Do(flags,tile,StationID::Invalid(),true);});
	const auto depot=place([](auto flags,auto tile){return Command<Commands::BuildRoadDepot>::Do(flags,tile,ROADTYPE_ROAD,DiagDirection::NW);});
	UnInitWindowSystem(); World3D::Invalidate(); const auto root=Snapshot::PublishAfterGameTick(); GenerationNeed(bool(root),"native fixture snapshot missing");
	struct Case { std::string name; RenderObjectKey key; Picking::PickTile tile; std::string title,row; };
	std::vector<Case> cases;
	const auto add=[&](std::string name,RenderObjectKey key,TileIndex tile,std::string title,std::string row={}) {
		GenerationNeed(key.IsValid(),"fixture has no original source key"); cases.push_back({std::move(name),key,{TileX(tile),TileY(tile)},std::move(title),std::move(row)});
	};
	for(TileIndex tile:Map::Iterate()) if(IsValidTile(tile)&&IsTileType(tile,TileType::Clear)) {
		TileDesc desc{}; GetTileDesc(tile,desc); add("land",Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,tile.base()),tile,GetString(STR_LAND_AREA_INFORMATION_CAPTION),GetString(desc.str,desc.dparam)); break;
	}
	const std::array<std::pair<StationFacility,const char *>,5> facilities{{{StationFacility::Train,"train"},{StationFacility::BusStop,"bus"},{StationFacility::TruckStop,"truck"},{StationFacility::Airport,"airport"},{StationFacility::Dock,"dock"}}};
	for(const auto &[kind,name]:facilities) {
		const auto count=cases.size();
		for(const auto *station:Station::Iterate()) if(station->facilities.Test(kind)) {
			add(name,Snapshot::CurrentSourceKey(RenderObjectCategory::Station,station->index.base()),station->xy,GetString(STR_STATION_NAME,station->index.base())); break;
		}
		GenerationNeed(cases.size()==count+1,std::string("original facility class absent: ")+name);
	}
	TileDesc desc{}; GetTileDesc(depot,desc);
	add("depot",Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,depot.base()),depot,GetString(desc.str,desc.dparam));
	for(TileIndex tile:Map::Iterate()) if(IsValidTile(tile)&&IsHangarTile(tile)) {
		add("hangar",Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,tile.base()),tile,GetString(STR_STATION_NAME,Station::GetByTile(tile)->index.base())); break;
	}
	for(TileIndex tile:Map::Iterate()) if(IsTileType(tile,TileType::House)) {
		const auto *town=Town::GetByTile(tile);
		add("house-town",Snapshot::CurrentSourceKey(RenderObjectCategory::House,tile.base()),tile,GetString(STR_TOWN_NAME,town->index.base()),GetString(STR_TOWN_VIEW_POPULATION_HOUSES,town->cache.population,town->cache.num_houses)); break;
	}
	for(const auto *industry:Industry::Iterate()) {
		std::string row; for(const auto &cargo:industry->produced) if(cargo.cargo<NUM_CARGO) {row=GetString(STR_STATION_VIEW_WAITING_CARGO,cargo.cargo,cargo.history[LAST_MONTH].production);break;}
		add("industry",Snapshot::CurrentSourceKey(RenderObjectCategory::Industry,industry->index.base()),industry->location.tile,GetString(STR_INDUSTRY_NAME,industry->index.base()),row); break;
	}
	for(bool hq:{false,true}) for(const auto *object:Object::Iterate()) if((object->type==OBJECT_HQ)==hq) {
		TileDesc original{}; GetTileDesc(object->location.tile,original);
		add(hq?"HQ":"object",Snapshot::CurrentSourceKey(RenderObjectCategory::Object,object->index.base()),object->location.tile,hq?GetString(STR_COMPANY_NAME,GetTileOwner(object->location.tile).base()):GetString(original.str,original.dparam)); break;
	}
	GenerationNeed(cases.size()==12,"not all twelve original information fixture classes are present");
	const auto map=InfoMapBytes(); const auto random=_random;
	const auto path=std::filesystem::path([NSBundle.mainBundle.resourcePath fileSystemRepresentation])/"World3D/menu.pack.json";
	std::ifstream file(path); const std::string bytes{std::istreambuf_iterator<char>(file),{}}; const auto pack=ReadUiVoxelPack(bytes); GenerationNeed(bool(pack),"native UI fixture pack missing");
	Backend::OgreRenderBackend backend(std::make_unique<PublicationAttachment>(front.Resources()),{});
	const auto extent=front.Lifecycle().Extent(); GenerationNeed(bool(backend.Initialize(extent)),"native fixture resource attachment failed");
	UiSceneResources ui(*backend.Meshes(),*backend.Materials(),*backend.Objects(),*backend.Fence()); NativeTextSource text; NativeInfoQueries queries;
	const auto label=[&](const std::string &value) { const auto run=text.Copy(value,FontSize::Normal); GenerationNeed(bool(run),"original fixture glyph copy failed"); return run.Value(); };
	const auto proto=BuildUiScene(pack.Value(),extent,{front.Lifecycle().Stamp().surface_generation,1,root->world_epoch},std::array<UiControl,1>{{{9990,"panel",{UiAnchor::TopLeft,20,20,40,40}}}}); GenerationNeed(bool(proto),"solid fixture volume missing");
	const auto mesh=proto.Value().meshes.front().descriptor;
	const auto geometry=backend.Meshes()->Create(mesh,false); GenerationNeed(bool(geometry),"native fixture mesh rejected");
	Scene::MaterialDescriptor paint; paint.mode=Scene::MaterialMode::Emissive;
	const auto material=backend.Materials()->Create(paint); GenerationNeed(bool(material),"native fixture material rejected");
	WorldInput picking; SelectionState selection;
	for(const auto &item:cases) {
		const float base=TileHeight(TileXY(item.tile.x,item.tile.y))*.25f;
		Scene::RenderTransform transform; const auto box=mesh.bounds;
		transform.scale={.9f/(box.max.x-box.min.x),1.f/(box.max.y-box.min.y),.9f/(box.max.z-box.min.z)};
		transform.translation={item.tile.x+.05f-box.min.x*transform.scale.x,base-box.min.y*transform.scale.y,item.tile.y+.05f-box.min.z*transform.scale.z};
		const auto matrix=Scene::BuildObjectMatrix(transform); GenerationNeed(bool(matrix),"fixture transform invalid");
		const auto object=backend.Objects()->Create({geometry.Value(),material.Value(),item.key,transform,Scene::RenderLayer::OpaqueObjects}); GenerationNeed(bool(object),"native information volume rejected");
		auto facets=std::make_shared<std::vector<PresentedPickTriangle>>();
		for(size_t i=0;i<mesh.indices.size();i+=3) {
			PresentedPickTriangle face; face.key=item.key; face.tile=item.tile; face.layer=Picking::PickLayer::Structure;
			for(unsigned c=0;c<3;++c) { const auto p=Scene::TransformPoint(*matrix,mesh.positions[mesh.indices[i+c]]); GenerationNeed(bool(p),"native fixture facet invalid"); face.positions[c]=*p; }
			facets->push_back(face);
		}
		for(unsigned scale:{1,2}) {
			const auto publish=[&](float yaw,float pitch,const std::optional<InspectionPresentation> &view) {
				const auto generation=front.Lifecycle().Stamp().surface_generation;
				CameraState camera; camera.target={item.tile.x+.5f,base+.5f,item.tile.y+.5f}; camera.distance=8; camera.yaw=yaw; camera.pitch=pitch;
				const CameraDomain domain{{{0,0,0},{float(root->width),66,float(root->height)}},float(extent.logical_width)/extent.logical_height};
				const auto matrices=BuildCameraMatrices(camera,domain); GenerationNeed(bool(matrices),"inspection camera rejected");
				CameraFrame frame{*matrices,extent,generation};
				const SceneStamp stamp{generation,front.Lifecycle().Stamp().scene_revision+1,root->world_epoch};
				auto hud=BuildWorldHud(pack.Value(),extent,stamp,label("Native inspection fixture"),{},scale); GenerationNeed(bool(hud),"native HUD failed");
				if(view) { InfoPanelText content{label(view->title),label(GetString(STR_GOAL_QUESTION_BUTTON_CLOSE)),{}}; for(const auto &row:view->rows) content.rows.push_back(label(row)); GenerationNeed(bool(AppendInfoPanel(hud.Value(),pack.Value(),content,scale)),"actual native info panel failed"); }
				GenerationNeed(bool(ui.Replace(hud.Value())),"native info resources rejected");
				const World3DRuntimeCamera native{generation,{matrices->position.x,matrices->position.y,matrices->position.z},{camera.target.x,camera.target.y,camera.target.z},camera.fov,camera.near_plane,camera.far_plane,{0,0,extent.logical_width,extent.logical_height},{0,0,extent.drawable_width,extent.drawable_height}};
				GenerationNeed(front.SetCamera(native,error),error); GenerationNeed(front.PublishScene(stamp.scene_revision,stamp.world_epoch,error),error);
				GenerationNeed(front.QueueUiScene(std::make_shared<const UiScene>(hud.Value()),error),error);
				picking.QueueFrame(stamp,frame,facets);
				UiInputResult unpresented{false,false,{},UiInputEvent{UiEventKind::Down,{400,300},UiButton::Left}};
				GenerationNeed(!picking.PickPresented(unpresented,stamp),"unpresented fixture was selectable");
				GenerationPaint(front); GenerationNeed(picking.CommitPresented(stamp),"fixture present acknowledgement rejected");
				return hud.Value();
			};
			for(float yaw:{0,90,180,270}) for(float pitch:{20,55,85}) {
				const auto hud=publish(yaw,pitch,{}); UiInputResult down;
				GenerationNeed(front.RouteUiInput({UiEventKind::Down,{400,300},UiButton::Left},hud.stamp,down,error),error);
				const auto hit=picking.PickPresented(down,hud.stamp); GenerationNeed(hit && hit->key==item.key && hit->tile==item.tile,"native front-facet pick selected wrong original fixture key");
				selection.Route(down,hit,*root); GenerationNeed(selection.Current() && selection.Current()->key==item.key,"native fixture selection lost original root");
				UiInputResult up; GenerationNeed(front.RouteUiInput({UiEventKind::Up,{400,300},UiButton::Left},hud.stamp,up,error),error);
				auto stale=hud.stamp; --stale.scene_revision; GenerationNeed(!picking.PickPresented(down,stale),"stale inspection frame accepted");
			}
			const auto view=ReadInspectionPresentation(queries,selection.Current()->key,root->world_epoch); GenerationNeed(view && view->title==item.title,"visible panel has wrong original native title");
			if(!item.row.empty()) GenerationNeed(std::find(view->rows.begin(),view->rows.end(),item.row)!=view->rows.end(),"native population/production/land row differs from original");
			const auto hud=publish(45,55,view);
			World3DVisualCapture capture; GenerationNeed(front.Resources().CaptureVisual(capture,error),error);
			size_t panel=0,glyphs=0,solid=0;
			for(size_t i=0;i<capture.depth.size();++i) { const auto *rgb=capture.ids.rgba.data()+4*i; const auto key=capture.ids.table.Decode({rgb[0],rgb[1],rgb[2]}); if(!key) continue;
				GenerationNeed(capture.reverse_depth?capture.depth[i]>0:capture.depth[i]<1,"native fixture visible ID has background depth");
				panel+=key->layer==Scene::RenderLayer::Selection&&key->object.authoritative_id==InfoPanelControl;
				glyphs+=key->layer==Scene::RenderLayer::Selection&&key->object.authoritative_id==8110;
				solid+=key->layer==Scene::RenderLayer::OpaqueObjects&&key->object==item.key;
			}
			GenerationNeed(panel>100&&glyphs>10,"native information panel or original title glyphs invisible");
			/* At scale2 the right panel can occlude the centre fixture; selection was checked before it opened. */
			if(scale==1) GenerationNeed(solid>10,"native selected solid fixture invisible");
			const auto name="w39-"+item.name+"-scale"+std::to_string(scale); GenerationCapture(front,(name+".png").c_str());
			const auto directory=std::filesystem::path(std::getenv("TMPDIR")).parent_path();
			const auto write=[&](const char *suffix,const auto &data){std::ofstream output(directory/(name+suffix),std::ios::binary);output.write(reinterpret_cast<const char *>(data.data()),data.size()*sizeof(data[0]));GenerationNeed(bool(output),"native fixture capture not saved");};
			write(".ids",capture.ids.rgba);write(".depth.f32",capture.depth);
			UiInputResult over; GenerationNeed(front.RouteUiInput({UiEventKind::Down,{600,150},UiButton::Left},hud.stamp,over,error),error);
			GenerationNeed(over.consumed&&!picking.PickPresented(over,hud.stamp),"native panel clicked through to world");
			selection.Route(over,picking.PickPresented(over,hud.stamp),*root); GenerationNeed(selection.Current()&&selection.Current()->key==item.key,"UI click changed original selection");
			UiInputResult release; GenerationNeed(front.RouteUiInput({UiEventKind::Up,{600,150},UiButton::Left},hud.stamp,release,error),error);
			std::printf("W39-GATE class=%s scale=%u yaw_pitch=12 native_key=%u:%u title_exact=1 panel_pixels=%zu glyph_pixels=%zu world_pixels=%zu\n",item.name.c_str(),scale,unsigned(item.key.category),item.key.authoritative_id,panel,glyphs,solid);
		}
		GenerationNeed(bool(ui.Clear()),"fixture HUD did not retire"); GenerationNeed(bool(backend.Objects()->Destroy(object.Value())),"fixture object did not retire");
	}
	GenerationNeed(InfoMapBytes()==map && _random.state[0]==random.state[0] && _random.state[1]==random.state[1],"native inspection changed original map/RNG");
	GenerationNeed(bool(backend.Meshes()->Destroy(geometry.Value()))&&bool(backend.Materials()->Destroy(material.Value())),"fixture GPU resources leaked");
	GenerationNeed(backend.Objects()->LiveCount()==0&&backend.Meshes()->LiveCount()==0&&backend.Materials()->LiveCount()==0,"native fixture resource counts nonzero");
	GenerationNeed(bool(backend.Shutdown()),"native fixture attachment shutdown failed");
	picking.Reset(); GenerationNeed(front.SetMenuVisible(true,error),error); GenerationPaint(front); GenerationCapture(front,"w39-fixture-retired-menu.png");
	for([[maybe_unused]]auto *window:Window::Iterate()) GenerationNeed(false,"native inspection opened a Classic window");
	GenerationNeed(bool(ProcessRenderGuard().CheckNoClassicWork()),"native fixture used Classic rendering");
}
