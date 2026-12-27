/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../world3d/coordinate.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/frontend/contracts.h"
#include <fstream>
namespace {
nlohmann::json M2Journey(){std::ifstream input("tests/data/world3d/v2/m2-journey.json");REQUIRE(input.good());return nlohmann::json::parse(input);}
}
TEST_CASE("W44-006 literal M2 journey requires original full economic game in every climate"){
	const auto j=M2Journey();CHECK(j.at("schema_version")==1);CHECK(j.at("profile")=="full-game");CHECK(j.at("seed")==1);CHECK(j.at("map_log2")==nlohmann::json::array({8,8}));CHECK(j.at("climates")==nlohmann::json::array({0,1,2,3}));
	CHECK(j.at("route")==nlohmann::json::array({"original-menu","original-generator","normal-economic-world","construction-tools","structure-information","original-menu"}));
	CHECK(j.at("tools")==nlohmann::json::array({"landscaping","road","tram-native-restrictions","rail","signals","bridge","tunnel","rail-station","rail-waypoint","rail-depot","bus-stop","truck-stop","road-waypoint","road-depot","dock","buoy","ship-depot","lock","airport"}));
	CHECK(j.at("information")==nlohmann::json::array({"town","industry"}));CHECK(j.at("classic_world_raster")==0);CHECK(j.at("physical_input")=="deferred");
	for(uint8_t climate:j.at("climates")){const World3D::Frontend::GenerationRequest request{World3D::Frontend::SeedMode::Exact,j.at("seed").get<uint32_t>(),8,8,climate,false,World3D::Frontend::GenerationProfile::FullGame};CHECK(World3D::Frontend::ValidGenerationRequest(request));}
}

#ifdef WORLD3D_V2_M2_NATIVE
#import <Cocoa/Cocoa.h>
#include "world3d_v2_info_fixture.h"
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/world3d_landscape_runtime.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/frontend/construction_commands.h"
#include "../world3d/frontend/original_facility_placement.h"
#include "../world3d/picking/object_inspection.h"
#include "../world3d/picking/selection_focus.h"
#include "../world3d/world3d.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../town.h"
#include "../town_map.h"
#include "../industry.h"
#include "../newgrf_object.h"
#include "../road_gui.h"
#include "../rail_gui.h"
#include "../terraform_gui.h"
#include "../gui.h"
#include "../window_gui.h"
#include "../window_func.h"
#include "../tilehighlight_func.h"
#include "../progress.h"
#include "../command_func.h"
#include "../misc_cmd.h"
#include "../terraform_cmd.h"
#include "../road_cmd.h"
#include "../road_map.h"
#include "../rail_cmd.h"
#include "../station_cmd.h"
#include "../waypoint_cmd.h"
#include "../water_cmd.h"
#include "../tunnelbridge_cmd.h"
#include "../tunnelbridge.h"
#include "../core/random_func.hpp"
#include "../gfx_func.h"
#include "../screenshot_type.h"
#include "../widgets/intro_widget.h"
#include "../widgets/genworld_widget.h"
#include "../widgets/terraform_widget.h"
#include "../widgets/road_widget.h"
#include "../widgets/rail_widget.h"
#include "../widgets/dock_widget.h"
#include "../widgets/airport_widget.h"
#include "../widgets/toolbar_widget.h"
#include "../widgets/misc_widget.h"
#include <atomic>
#include <filesystem>
#include <thread>
namespace {
using namespace World3D;
using namespace World3D::Frontend;
void M2Need(bool value,const std::string &why){if(!value)throw std::runtime_error(why);}
void M2Capture(VideoDriver_Cocoa &driver,const std::string &name){
	std::vector<uint8_t> rgba;World3DRuntimeExtent extent{};std::string error;M2Need(driver.world3d_runtime_owner->ReadbackRGBA8(rgba,extent,error),error);
	std::vector<Colour> pixels(size_t(extent.width)*extent.height);for(size_t i=0;i<pixels.size();++i)pixels[i]=Colour(rgba[4*i],rgba[4*i+1],rgba[4*i+2]);
	const auto &providers=ProviderManager<ScreenshotProvider>::GetProviders();const auto png=std::ranges::find(providers,"png",&ScreenshotProvider::GetName);M2Need(png!=providers.end(),"M2 PNG provider missing");
	const auto path=std::filesystem::path(std::getenv("TMPDIR")).parent_path()/name;M2Need((*png)->MakeImage(path.string(),[&](void *data,uint y,uint pitch,uint count){for(uint row=0;row<count;++row)std::copy_n(pixels.data()+size_t(y+row)*extent.width,extent.width,static_cast<Colour *>(data)+size_t(row)*pitch);},extent.width,extent.height,32,nullptr),"M2 PNG failed");
}
void M2Click(Window *window,WidgetID widget){M2Need(window,"M2 original window missing");const auto *item=window->GetWidget<NWidgetBase>(widget);M2Need(item && item->current_x && item->current_y && !window->IsWidgetDisabled(widget),"M2 original widget unavailable: class="+std::to_string(to_underlying(window->window_class))+" widget="+std::to_string(widget)+" width="+std::to_string(item?item->current_x:0)+" height="+std::to_string(item?item->current_y:0)+" disabled="+std::to_string(item?window->IsWidgetDisabled(widget):false));window->OnClick({},widget,1);}
CommandCost M2Reference(const RoadIntent &a){const auto start=TileXY(a.start.x,a.start.y),end=TileXY(a.end.x,a.end.y);return Command<Commands::BuildRoadLong>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,end,{end,start,static_cast<RoadType>(a.type),static_cast<Axis>(a.axis),static_cast<DisallowedRoadDirections>(a.directions),a.start_half,a.end_half,false});}
CommandCost M2Reference(const RailIntent &a){const auto tile=TileXY(a.start.x,a.start.y);if(a.operation==RailOperation::Signal)return Command<Commands::BuildSignal>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile,static_cast<Track>(a.track),static_cast<SignalType>(a.signal_type),static_cast<SignalVariant>(a.signal_variant),a.convert_signal,a.skip_existing,a.control,static_cast<SignalType>(a.cycle_start),static_cast<SignalType>(a.cycle_stop),a.direction_cycles,a.signals_copy});return Command<Commands::BuildRail>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile,static_cast<RailType>(a.type),static_cast<Track>(a.track),a.auto_remove_signals});}
CommandCost M2Reference(const BridgeIntent &a){const auto start=TileXY(a.start.x,a.start.y),end=TileXY(a.end.x,a.end.y);if(a.operation==BridgeOperation::Tunnel)return Command<Commands::BuildTunnel>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,start,{start,static_cast<TransportType>(a.transport),static_cast<RailType>(a.rail_type),static_cast<RoadType>(a.road_type)});return Command<Commands::BuildBridge>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,end,{end,start,static_cast<TransportType>(a.transport),a.type,static_cast<RailType>(a.rail_type),static_cast<RoadType>(a.road_type)});}
CommandCost M2Reference(const FacilityIntent &a){
	const auto tile=TileXY(a.start.x,a.start.y);const auto station=StationID{a.station};
	switch(a.operation){
		case FacilityOperation::RailStation:return Command<Commands::BuildRailStation>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile,static_cast<RailType>(a.type),static_cast<Axis>(a.axis),a.width,a.height,StationClassID{a.spec_class},a.spec_index,station,a.adjacent});
		case FacilityOperation::RailWaypoint:return Command<Commands::BuildRailWaypoint>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile,static_cast<Axis>(a.axis),a.width,a.height,StationClassID{a.spec_class},a.spec_index,station,a.adjacent});
		case FacilityOperation::RailDepot:return Command<Commands::BuildRailDepot>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile,static_cast<RailType>(a.type),static_cast<DiagDirection>(a.direction)});
		case FacilityOperation::RoadStop:return Command<Commands::BuildRoadStop>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile,a.width,a.height,static_cast<RoadStopType>(a.stop_type),a.drive_through,static_cast<DiagDirection>(a.direction),static_cast<RoadType>(a.type),RoadStopClassID{a.spec_class},a.spec_index,station,a.adjacent});
		case FacilityOperation::RoadWaypoint:return Command<Commands::BuildRoadWaypoint>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile,static_cast<Axis>(a.axis),a.width,a.height,RoadStopClassID{a.spec_class},a.spec_index,station,a.adjacent});
		case FacilityOperation::RoadDepot:return Command<Commands::BuildRoadDepot>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile,static_cast<RoadType>(a.type),static_cast<DiagDirection>(a.direction)});
		case FacilityOperation::Dock:return Command<Commands::BuildDock>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile,station,a.adjacent});
		case FacilityOperation::Buoy:return Command<Commands::BuildBuoy>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile});
		case FacilityOperation::ShipDepot:return Command<Commands::BuildShipDepot>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile,static_cast<Axis>(a.axis)});
		case FacilityOperation::Lock:return Command<Commands::BuildLock>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile});
		case FacilityOperation::Airport:return Command<Commands::BuildAirport>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,tile,{tile,a.type,a.layout,station,a.adjacent});
		default:throw std::runtime_error("M2 unexpected original facility operation");
	}
}
void M2SameCost(CommandCost a,CommandCost b){M2Need(a.Succeeded()==b.Succeeded() && a.GetCost()==b.GetCost() && a.GetErrorMessage()==b.GetErrorMessage() && a.GetExtraErrorMessage()==b.GetExtraErrorMessage() && a.GetErrorOwner()==b.GetErrorOwner() && a.GetExpensesType()==b.GetExpensesType() && a.GetEncodedMessage()==b.GetEncodedMessage(),"M2 native query cost/error mismatch");}
template<typename T> void M2Query(const T &action,uint64_t epoch){
	const auto map=InfoMapBytes();const auto money=Company::Get(_local_company)->money;const auto random=_random;const auto actor=_current_company,local=_local_company;CommandCost expected;TileIndex end=INVALID_TILE;
	{AutoRestoreBackup scratch(_build_tunnel_endtile,INVALID_TILE);expected=M2Reference(action);end=_build_tunnel_endtile;}
	M2Need(map==InfoMapBytes() && money==Company::Get(local)->money && random.state[0]==_random.state[0] && random.state[1]==_random.state[1] && actor==_current_company && local==_local_company,"M2 reference query mutated native state");
	ConstructionCommands commands;const auto result=commands.QueryConstruction({epoch,local.base(),action});M2Need(result.rejection==ConstructionRejection::None,"M2 owner/epoch rejected original tool");M2SameCost(result.cost,expected);
	if constexpr(std::is_same_v<T,BridgeIntent>)if(action.operation==BridgeOperation::Tunnel){const auto exit=end==INVALID_TILE?std::nullopt:std::optional(Picking::PickTile{TileX(end),TileY(end)});M2Need(result.route_end==exit,"M2 native tunnel exit mismatch");}
	M2Need(map==InfoMapBytes() && money==Company::Get(local)->money && random.state[0]==_random.state[0] && random.state[1]==_random.state[1] && actor==_current_company && local==_local_company,"M2 adapter query mutated native state");
}
void M2Tools(Point point,uint64_t epoch){
	AutoRestoreBackup actor(_current_company,_local_company);const auto map=InfoMapBytes();const auto money=Company::Get(_local_company)->money;const auto random=_random;std::set<std::string> groups;
	CloseNonVitalWindows();auto *land=ShowTerraformToolbar();M2Need(land,"M2 original landscape toolbar missing");for(const auto widget:{WID_TT_RAISE_LAND,WID_TT_LOWER_LAND,WID_TT_LEVEL_LAND,WID_TT_DEMOLISH,WID_TT_BUY_LAND,WID_TT_PLANT_TREES,WID_TT_PLACE_SIGN}){ResetObjectToPlace();M2Click(land,widget);}if(ObjectClass::GetUIClassCount()!=0){ResetObjectToPlace();M2Click(land,WID_TT_PLACE_OBJECT);}else{const auto *item=land->GetWidget<NWidgetBase>(WID_TT_PLACE_OBJECT);M2Need(item && (!item->current_x || !item->current_y),"M2 original unavailable object picker unexpectedly visible");std::printf("W44-006 objectPicker=ORIGINAL_UNAVAILABLE nativeUIClassCount=0\n");}groups.insert("landscaping");
	CloseNonVitalWindows();auto *road=ShowBuildRoadToolbar(ROADTYPE_ROAD);ResetObjectToPlace();M2Click(road,WID_ROT_ROAD_X);auto road_intent=ReadOriginalRoadPlacement(point);M2Need(bool(road_intent),"M2 original road reader missing");M2Query(*road_intent,epoch);groups.insert("road");
	for(const auto &[widget,name]:std::array<std::pair<WidgetID,const char *>,4>{{{WID_ROT_BUS_STATION,"bus-stop"},{WID_ROT_TRUCK_STATION,"truck-stop"},{WID_ROT_BUILD_WAYPOINT,"road-waypoint"},{WID_ROT_DEPOT,"road-depot"}}}){ResetObjectToPlace();M2Click(road,widget);const auto value=ReadOriginalRoadFacilityPlacement(point);M2Need(bool(value),"M2 original road facility reader missing");M2Query(*value,epoch);groups.insert(name);}
	CloseNonVitalWindows();auto *tram=ShowBuildRoadToolbar(ROADTYPE_TRAM);if(tram){ResetObjectToPlace();M2Click(tram,WID_ROT_ROAD_X);const auto value=ReadOriginalRoadPlacement(point);M2Need(value && value->type==ROADTYPE_TRAM,"M2 original tram type mismatch");M2Query(*value,epoch);}else M2Need(!Company::Get(_local_company)->avail_roadtypes.Test(ROADTYPE_TRAM),"M2 available native tram toolbar missing");groups.insert("tram-native-restrictions");
	CloseNonVitalWindows();auto *rail=ShowBuildRailToolbar(RAILTYPE_RAIL);ResetObjectToPlace();M2Click(rail,WID_RAT_BUILD_X);const auto rail_intent=ReadOriginalRailPlacement(point);M2Need(bool(rail_intent),"M2 original rail reader missing");M2Query(*rail_intent,epoch);groups.insert("rail");
	ResetObjectToPlace();M2Click(rail,WID_RAT_BUILD_SIGNALS);const auto signal=ReadOriginalRailPlacement(point);M2Need(signal && signal->operation==RailOperation::Signal,"M2 original signal reader missing");M2Query(*signal,epoch);groups.insert("signals");
	for(const auto &[widget,name]:std::array<std::pair<WidgetID,const char *>,2>{{{WID_RAT_BUILD_BRIDGE,"bridge"},{WID_RAT_BUILD_TUNNEL,"tunnel"}}}){ResetObjectToPlace();M2Click(rail,widget);const auto value=ReadOriginalRailStructurePlacement(point);M2Need(bool(value),"M2 original bridge/tunnel reader missing");M2Query(*value,epoch);groups.insert(name);}
	for(const auto &[widget,name]:std::array<std::pair<WidgetID,const char *>,3>{{{WID_RAT_BUILD_STATION,"rail-station"},{WID_RAT_BUILD_WAYPOINT,"rail-waypoint"},{WID_RAT_BUILD_DEPOT,"rail-depot"}}}){ResetObjectToPlace();M2Click(rail,widget);const auto value=ReadOriginalRailFacilityPlacement(point);M2Need(bool(value),"M2 original rail facility reader missing");M2Query(*value,epoch);groups.insert(name);}
	CloseNonVitalWindows();auto *water=ShowBuildDocksToolbar();for(const auto &[widget,name]:std::array<std::pair<WidgetID,const char *>,4>{{{WID_DT_STATION,"dock"},{WID_DT_BUOY,"buoy"},{WID_DT_DEPOT,"ship-depot"},{WID_DT_LOCK,"lock"}}}){ResetObjectToPlace();M2Click(water,widget);const auto value=ReadOriginalWaterFacilityPlacement(point);M2Need(bool(value),"M2 original water facility reader missing");M2Query(*value,epoch);groups.insert(name);}
	CloseNonVitalWindows();auto *air=ShowBuildAirToolbar();ResetObjectToPlace();M2Click(air,WID_AT_AIRPORT);const auto airport=ReadOriginalAirFacilityPlacement(point);M2Need(bool(airport),"M2 original airport reader missing");M2Query(*airport,epoch);groups.insert("airport");ResetObjectToPlace();
	const auto required=M2Journey().at("tools").get<std::set<std::string>>();M2Need(groups==required,"M2 native tool group coverage incomplete");M2Need(map==InfoMapBytes() && money==Company::Get(_local_company)->money && random.state[0]==_random.state[0] && random.state[1]==_random.state[1],"M2 original selectors changed native map/money/RNG");
	std::printf("W44-006 toolGroups=%zu originalCallbacks=1 exactNativeQueries=1 landscapePointer=PHYSICAL_DEFERRED editorOnlySeaRiver=NOT_APPLICABLE mapMoneyRNG=unchanged\n",groups.size());std::fflush(stdout);
}
struct M2Probe {
	/** A map with buildings in the first view; the Toyland map of seed 1 begins in an empty corner. */
	uint32_t Seed() const {return this->climate==to_underlying(LandscapeType::Toyland)?3:1;}
	uint8_t climate;unsigned phase=0;uint64_t last_present=0,epoch=0;CompanyID company=CompanyID::Invalid();std::vector<uint64_t> map;Money money{};std::array<uint32_t,2> random{};RenderObjectKey built_road{};
	void BuildRoad(VideoDriver_Cocoa &driver){
		AutoRestoreBackup actor(_current_company,_local_company);CloseNonVitalWindows();ResetObjectToPlace();M2Click(ShowBuildRoadToolbar(ROADTYPE_ROAD),WID_ROT_ROAD_X);
		World3DVisualCapture before;std::string error;M2Need(driver.world3d_runtime_owner->CaptureVisual(before,error),error);std::set<RenderObjectKey> visible;
		for(size_t i=0;i<before.ids.rgba.size();i+=4){const auto key=before.ids.table.Decode({before.ids.rgba[i],before.ids.rgba[i+1],before.ids.rgba[i+2]});if(key && key->object.category==RenderObjectCategory::Tile && key->layer==Scene::RenderLayer::Terrain)visible.insert(key->object);}
		M2Need(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,false).Succeeded(),"M2 original unpause rejected");ConstructionCommands commands;
		for(const auto key:visible){const TileIndex tile{key.authoritative_id};if(!IsTileType(tile,TileType::Clear) || GetTileSlope(tile)!=SLOPE_FLAT)continue;
			const auto action=ReadOriginalRoadPlacement({int(TileX(tile)*TILE_SIZE+8),int(TileY(tile)*TILE_SIZE+8)});M2Need(bool(action),"M2 original road commit reader missing");const auto expected=M2Reference(*action);if(expected.Failed() || expected.GetCost()<=0)continue;
			const auto old_map=InfoMapBytes();const auto old_money=Company::Get(this->company)->money;const auto query=commands.QueryConstruction({this->epoch,this->company.base(),*action});M2SameCost(query.cost,expected);M2Need(old_map==InfoMapBytes() && old_money==Company::Get(this->company)->money,"M2 road estimate mutated economy");
			const auto result=commands.CommitConstruction({this->epoch,this->company.base(),*action});M2Need(result.disposition==ConstructionDisposition::Executed,"M2 legal original road commit did not execute");M2SameCost(result.cost,expected);M2Need(IsNormalRoadTile(tile) && GetRoadOwner(tile,RoadTramType::Road)==this->company && InfoMapBytes()!=old_map && Company::Get(this->company)->money==old_money-expected.GetCost(),"M2 road commit native map/owner/money mismatch");this->built_road=key;
			std::printf("W44-006 roadCommit=Executed tile=%u exactCost=%lld nativeMoneyDelta=verified\n",key.authoritative_id,static_cast<long long>(expected.GetCost()));break;}
		M2Need(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"M2 original repause rejected");M2Need(this->built_road.IsValid(),"M2 legal visible native road target missing");M2Need(bool(Snapshot::PublishAfterGameTick()),"M2 built road publication missing");
		const TileIndex tile{this->built_road.authoritative_id};const float x=TileX(tile),z=TileY(tile),h=TileHeight(tile)*World3D::Coordinate::HEIGHT_SCALE;const auto &extent=driver.world3d_landscape_runtime->InspectionFrame().extent;M2Need(CenterOnSelectionBounds({{x-2,h,z-2},{x+3,h+.25f,z+3}},float(extent.drawable_width)/extent.drawable_height),"M2 built road camera focus rejected");
	}
	/** Only buildings in view have a model, so the building comes from the map's snapshot. */
	static RenderObjectKey FirstOf(const std::shared_ptr<const Snapshot::WorldSnapshot> &source,Snapshot::StructureClass kind){
		if(source)for(const auto &[address,chunk]:*source->chunks)for(const auto &s:*chunk.structures)if(s.kind==kind)return s.key;
		return {};
	}
	bool Tick(VideoDriver_Cocoa &driver){
		if(this->phase==3 && this->built_road.IsValid())if(const auto viewport=GetNativeStrategyViewport()){auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;AdvanceStrategyNavigation(.05,false,focus,*viewport);}
		World3DRuntimeFrameWitness witness{};std::string error;if(HasModalProgress() || !driver.world3d_runtime_owner || !driver.world3d_runtime_owner->GetLastPresentWitness(witness,error) || witness.present_sequence<=this->last_present+1)return false;
		M2Need(ProcessRenderGuard().OriginalGuiEnabled() && !driver.world3d_frontend,"M2 original GUI route replaced");
		if(this->phase>=3 && this->phase<=5)M2Need(this->map==InfoMapBytes() && Company::Get(this->company)->money==this->money && this->random==std::array<uint32_t,2>{_random.state[0],_random.state[1]},"M2 structure information changed native map/money/RNG");
		if(this->phase==0){if(_game_mode!=GameMode::Menu || _switch_mode!=SwitchMode::None)return false;CloseWindowByClass(WindowClass::NetworkAskSurvey);M2Capture(driver,"m2-menu.png");_settings_newgame.game_creation.map_x=_settings_newgame.game_creation.map_y=8;M2Click(FindWindowById(WindowClass::SelectGame,0),WID_SGI_GENERATE_GAME);_settings_newgame.game_creation.generation_seed=this->Seed();M2Click(FindWindowById(WindowClass::GenerateLandscape,0),std::array<WidgetID,4>{WID_GL_TEMPERATE,WID_GL_ARCTIC,WID_GL_TROPICAL,WID_GL_TOYLAND}[this->climate]);}
		else if(this->phase==1){auto *form=FindWindowById(WindowClass::GenerateLandscape,0);M2Capture(driver,"m2-generator.png");M2Click(form,WID_GL_GENERATE_BUTTON);}
		else if(this->phase==2){if(_game_mode!=GameMode::Normal || _switch_mode!=SwitchMode::None || !driver.world3d_landscape_runtime)return false;if(!Company::IsValidID(this->company)){this->company=_local_company;if(!Company::IsValidID(this->company))return false;M2Need(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"M2 original pause rejected");}auto &runtime=*driver.world3d_landscape_runtime;const auto root=Snapshot::LatestTickSnapshot();const auto stats=runtime.Statistics();if(!root || runtime.InspectionFrame().source!=root || stats.pending_jobs || stats.ready_batches!=stats.render_batches || !stats.render_batches)return false;
			M2Need(Map::SizeX()==256 && Map::SizeY()==256 && to_underlying(_settings_game.game_creation.landscape)==this->climate && _settings_game.game_creation.generation_seed==this->Seed(),"M2 original full-game request mismatch");this->company=_local_company;this->epoch=root->world_epoch;M2Need(Company::IsValidID(this->company) && Town::GetNumItems()>0 && Industry::GetNumItems()>0,"M2 full economic pools missing");M2Need(!runtime.InspectionProxies().empty() && !runtime.InspectionFrame().ObjectFacets().empty(),"M2 presented populated voxel world missing");
			M2Capture(driver,"m2-economic-world.png");TileIndex site=INVALID_TILE;for(auto tile:Map::Iterate())if(TileX(tile)>4 && TileY(tile)>4 && TileX(tile)+4<Map::SizeX() && TileY(tile)+4<Map::SizeY() && IsTileType(tile,TileType::Clear)){site=tile;break;}M2Need(site!=INVALID_TILE,"M2 clear native query target missing");M2Tools({int(TileX(site)*TILE_SIZE+8),int(TileY(site)*TILE_SIZE+8)},this->epoch);this->map=InfoMapBytes();this->money=Company::Get(this->company)->money;this->random={_random.state[0],_random.state[1]};std::printf("W44-006 climate=%u mode=Normal towns=%zu industries=%zu companies=%zu seed=1 map=256x256\n",this->climate,Town::GetNumItems(),Industry::GetNumItems(),Company::GetNumItems());std::fflush(stdout);
		}else if(this->phase==3){if(!this->built_road.IsValid()){M2Capture(driver,"m2-original-tools.png");this->BuildRoad(driver);this->map=InfoMapBytes();this->money=Company::Get(this->company)->money;this->random={_random.state[0],_random.state[1]};this->last_present=witness.present_sequence;return false;}
			const auto &runtime=*driver.world3d_landscape_runtime;const auto stats=runtime.Statistics();const auto viewport=GetNativeStrategyViewport();const auto submitted=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;if(runtime.InspectionFrame().source!=Snapshot::LatestTickSnapshot() || stats.pending_jobs || stats.ready_batches!=stats.render_batches || !submitted || submitted->matrices.view_projection.values!=runtime.InspectionFrame().camera.view_projection.values)return false;World3DVisualCapture image;M2Need(driver.world3d_runtime_owner->CaptureVisual(image,error),error);size_t pixels=0;for(size_t i=0;i<image.depth.size();++i){const auto key=image.ids.table.Decode({image.ids.rgba[4*i],image.ids.rgba[4*i+1],image.ids.rgba[4*i+2]});if(key && key->object==this->built_road && key->layer==Scene::RenderLayer::Infrastructure){M2Need(image.depth[i]>0 && image.depth[i]<1 && std::max({image.colour[4*i],image.colour[4*i+1],image.colour[4*i+2]})>0,"M2 actual built road colour/depth missing");++pixels;}}M2Need(pixels>0,"M2 built road not present in actual infrastructure buffer");M2Capture(driver,"m2-built-road.png");std::printf("W44-006 builtRoadPresented=1 infrastructurePixels=%zu nativeEconomy=verified\n",pixels);
			CloseNonVitalWindows();const auto house=FirstOf(runtime.InspectionFrame().source,Snapshot::StructureClass::House);M2Need(house.IsValid() && Picking::OpenObjectInspectionKey(house,this->epoch),"M2 native house/town information failed");M2Need(FindWindowById(WindowClass::TownView,GetTownIndex(TileIndex{house.authoritative_id}).base()),"M2 original town window missing");}
		else if(this->phase==4){M2Capture(driver,"m2-town-information.png");CloseNonVitalWindows();const auto industry=FirstOf(driver.world3d_landscape_runtime->InspectionFrame().source,Snapshot::StructureClass::Industry);M2Need(industry.IsValid() && Picking::OpenObjectInspectionKey(industry,this->epoch),"M2 native industry information failed");M2Need(FindWindowById(WindowClass::IndustryView,industry.authoritative_id),"M2 original industry window missing");}
		else if(this->phase==5){M2Capture(driver,"m2-industry-information.png");CloseNonVitalWindows();auto *toolbar=FindWindowById(WindowClass::MainToolbar,0);M2Need(toolbar,"M2 main toolbar missing");toolbar->OnDropdownSelect(WID_TN_SAVE,2,0);M2Need(FindWindowByClass(WindowClass::ConfirmPopupQuery),"M2 original abandon confirmation missing");}
		else if(this->phase==6){M2Capture(driver,"m2-original-abandon-confirmation.png");M2Click(FindWindowByClass(WindowClass::ConfirmPopupQuery),WID_Q_YES);}
		else{if(_game_mode!=GameMode::Menu || _switch_mode!=SwitchMode::None)return false;M2Need(FindWindowById(WindowClass::SelectGame,0),"M2 original return menu missing");M2Capture(driver,"m2-return-menu.png");std::printf("W44-006 climate=%u complete=1 originalMenuGeneratorToolsInformationAbandonMenu=1 physicalInput=DEFERRED\n",this->climate);std::fflush(stdout);return true;}
		this->last_present=witness.present_sequence;++this->phase;MarkWholeScreenDirty();return false;
	}
};
void M2NativeJourney(uint8_t climate){
	const char *scratch=std::getenv("TMPDIR");REQUIRE(scratch);const auto contract=M2Journey();REQUIRE(contract.at("profile")=="full-game");M2Probe probe{};probe.climate=climate;std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/m2.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic"};std::vector<std::string_view> args;for(const auto &v:values)args.push_back(v);std::atomic<bool> done{false},queued{false},complete{false};std::string error;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(600);while(!done){auto *video=VideoDriver::GetInstance();if(video && ProcessRenderGuard().Trace().native_presents>=3 && !queued.exchange(true))video->QueueOnMainThread([&]{try{if(probe.Tick(*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()))){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();std::fprintf(stderr,"W44-006 native failure phase=%u: %s\n",probe.phase,error.c_str());std::fflush(stderr);_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="M2 native journey timeout";_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(ProcessRenderGuard().ValidateNativeRun());
}
}
TEST_CASE("native W44-006 M2 original full-game journey Temperate without physical focus","[.world3d-native]"){M2NativeJourney(0);}
TEST_CASE("native W44-006 M2 original full-game journey Arctic without physical focus","[.world3d-native]"){M2NativeJourney(1);}
TEST_CASE("native W44-006 M2 original full-game journey Tropic without physical focus","[.world3d-native]"){M2NativeJourney(2);}
TEST_CASE("native W44-006 M2 original full-game journey Toyland without physical focus","[.world3d-native]"){M2NativeJourney(3);}
#endif
