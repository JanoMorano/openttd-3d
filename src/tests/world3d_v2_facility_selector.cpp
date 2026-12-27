/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "world3d_v2_info_fixture.h"
#include "world3d_v2_water_air_sites.h"
#include "../world3d/frontend/facility_tools.h"
#include "../world3d/ui/construction_presenter.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../station_map.h"
#include "../rail_map.h"
#include "../water_map.h"
#include "../core/random_func.hpp"
#include "../timer/timer_game_tick.h"
#include "../world3d/frontend/original_facility_placement.h"
#include "../rail_gui.h"
#include "../road_gui.h"
#include "../gui.h"
#include "../window_gui.h"
#include "../window_func.h"
#include "../tilehighlight_func.h"
#include "../viewport_func.h"
#include "../widgets/rail_widget.h"
#include "../widgets/road_widget.h"
#include "../widgets/airport_widget.h"
#include "../widgets/dock_widget.h"
#include "../engine_base.h"
#include "../vehicle_func.h"
#include <set>
using namespace World3D;
using namespace World3D::Frontend;
namespace {
struct FacilitySelectorWindows {
	InfoFixture map;
	Company *company=[] {REQUIRE(Company::GetNumItems());return *Company::Iterate().begin();}();
	AutoRestoreBackup<CompanyID> actor{_current_company,company->index},local{_local_company,company->index};
	AutoRestoreBackup<decltype(_settings_client.gui)> settings{_settings_client.gui};
	AutoRestoreBackup<decltype(_thd)> highlight{_thd};
	AutoRestoreBackup<SpecialMouseMode> special{_special_mouse_mode,SpecialMouseMode::None};
	AutoRestoreBackup<bool> control{_ctrl_pressed,false};
	AutoRestoreBackup<RoadTypes> roads{company->avail_roadtypes,RoadTypes{ROADTYPE_ROAD,ROADTYPE_TRAM}};
	WindowDesc alignment{WindowPosition::Manual,"",0,0,WindowClass::MainToolbar,WindowClass::None,{},{}};
	FacilitySelectorWindows() {
		_settings_client.gui.link_terraform_toolbar=false;_settings_client.gui.station_show_coverage=false;_settings_client.gui.station_dragdrop=false;_settings_client.gui.station_numtracks=2;_settings_client.gui.station_platlength=3;
		UnInitWindowSystem();InitWindowSystem();auto *toolbar=new Window(this->alignment);toolbar->window_class=WindowClass::MainToolbar;toolbar->width=800;toolbar->height=24;
		_thd.pos=_thd.new_pos={160,176};_thd.size=_thd.new_size={16,16};_thd.outersize=_thd.new_outersize={};_thd.offs={};
	}
	~FacilitySelectorWindows(){ResetObjectToPlace();UnInitWindowSystem();}
};
}
TEST_CASE("W43-005 native facility occupied cells respect dimensions axes and invalid bounds", "[.world3d-native]") {
	InfoFixture fixture;FacilityIntent a;a.start=a.end={10,10};a.width=2;a.height=3;
	CHECK(ReadNativeFacilityFootprint(a)==std::vector<Picking::PickTile>{{10,10},{10,11},{11,10},{11,11},{12,10},{12,11}});
	a.axis=1;CHECK(ReadNativeFacilityFootprint(a)==std::vector<Picking::PickTile>{{10,10},{10,11},{10,12},{11,10},{11,11},{11,12}});
	a.operation=FacilityOperation::RoadStop;CHECK(ReadNativeFacilityFootprint(a)==std::vector<Picking::PickTile>{{10,10},{10,11},{10,12},{11,10},{11,11},{11,12}});
	a.operation=FacilityOperation::ShipDepot;a.axis=0;CHECK(ReadNativeFacilityFootprint(a)==std::vector<Picking::PickTile>{{10,10},{11,10}});a.axis=1;CHECK(ReadNativeFacilityFootprint(a)==std::vector<Picking::PickTile>{{10,10},{10,11}});
	a.axis=0;a.start=a.end={Map::MaxX(),10};CHECK(ReadNativeFacilityFootprint(a)==std::vector<Picking::PickTile>{a.start});
	a.operation=FacilityOperation::Airport;a.type=255;a.start=a.end={10,10};CHECK(ReadNativeFacilityFootprint(a)==std::vector<Picking::PickTile>{a.start});a.type=0;a.layout=255;CHECK(ReadNativeFacilityFootprint(a)==std::vector<Picking::PickTile>{a.start});a.layout=0;CHECK(ReadNativeFacilityFootprint(a).size()==12);
	a.operation=FacilityOperation::RailStation;a.width=0;CHECK(ReadNativeFacilityFootprint(a)==std::vector<Picking::PickTile>{a.start});
}
TEST_CASE("W43-005 footprints match actual native airport dock depot and lock occupied tiles", "[.world3d-native]") {
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();AutoRestoreBackup actor(_current_company,company->index),local(_local_company,company->index);
	const auto airports=TestFixture::CreateNativeAirportSites();const auto water=TestFixture::CreateNativeWaterSites();const auto before=InfoMapBytes();const auto money=company->money;const auto random=_random;
	for(const auto &site:airports) {
		FacilityIntent a;a.start=a.end={TileX(site.tile),TileY(site.tile)};a.operation=FacilityOperation::Airport;a.type=site.type;std::set<Picking::PickTile> actual;
		for(auto tile:Map::Iterate())if(IsTileType(tile,TileType::Station) && GetStationIndex(tile).base()==site.key.authoritative_id)actual.insert({TileX(tile),TileY(tile)});
		CAPTURE(site.type);CHECK(ReadNativeFacilityFootprint(a)==std::vector<Picking::PickTile>(actual.begin(),actual.end()));
	}
	for(const auto &site:water) {
		if(site.name=="oilrig")continue;FacilityIntent a;a.start=a.end={TileX(site.tile),TileY(site.tile)};a.operation=site.name=="ship-depot"?FacilityOperation::ShipDepot:site.name=="dock"?FacilityOperation::Dock:site.name=="lock"?FacilityOperation::Lock:FacilityOperation::Buoy;std::set<Picking::PickTile> actual;
		for(auto tile:Map::Iterate())if((a.operation==FacilityOperation::ShipDepot && IsShipDepotTile(tile) && GetShipDepotNorthTile(tile)==GetShipDepotNorthTile(site.tile)) || ((a.operation==FacilityOperation::Dock || a.operation==FacilityOperation::Buoy) && IsTileType(tile,TileType::Station) && GetStationIndex(tile).base()==site.key.authoritative_id) || (a.operation==FacilityOperation::Lock && IsTileType(tile,TileType::Water) && IsLock(tile) && std::abs(int(TileX(tile))-int(TileX(site.tile)))+std::abs(int(TileY(tile))-int(TileY(site.tile)))<=1))actual.insert({TileX(tile),TileY(tile)});
		CAPTURE(site.name);CHECK(ReadNativeFacilityFootprint(a)==std::vector<Picking::PickTile>(actual.begin(),actual.end()));
	}
	CHECK(InfoMapBytes()==before);CHECK(company->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
}
TEST_CASE("W43-005 coverage is separate blue geometry and changes without simulation ticks", "[.world3d-native]") {
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();AutoRestoreBackup actor(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{PauseMode::Normal});
	TileIndex selected=INVALID_TILE;for(auto tile:Map::Iterate())if(TileX(tile)>3 && TileY(tile)>3 && TileX(tile)+5<Map::MaxX() && TileY(tile)+5<Map::MaxY() && IsTileType(tile,TileType::Clear) && IsTileFlat(tile) && Command<Commands::BuildRailStation>::Do({},tile,RAILTYPE_RAIL,Axis::X,2,3,STAT_CLASS_DFLT,0,NEW_STATION,true).Succeeded()){selected=tile;break;}REQUIRE(selected!=INVALID_TILE);
	FacilityIntent a;a.start=a.end={TileX(selected),TileY(selected)};a.width=2;a.height=3;a.station=NEW_STATION.base();a.adjacent=true;a.coverage=FacilityCoverage{-1,-1,2,2};
	const auto root=Snapshot::LatestTickSnapshot();REQUIRE(root);std::vector<PresentedPickTriangle> facets;
	for(unsigned x=a.start.x-1;x<a.start.x+4;++x)for(unsigned y=a.start.y-1;y<a.start.y+3;++y){const float h=TileHeight(TileXY(x,y))*.25f;const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,TileXY(x,y).base());facets.push_back({{Vec3{float(x),h,float(y)},Vec3{float(x),h,float(y+1)},Vec3{float(x+1),h,float(y+1)}},key,Picking::PickLayer::Terrain,{x,y}});facets.push_back({{Vec3{float(x),h,float(y)},Vec3{float(x+1),h,float(y+1)},Vec3{float(x+1),h,float(y)}},key,Picking::PickLayer::Terrain,{x,y}});}
	const auto before=InfoMapBytes();const auto money=company->money;const auto random=_random;const auto tick=TimerGameTick::counter;UI::NativeConstructionPresenter presenter;
	const auto preview=presenter.Query({root->world_epoch,company->index.base(),a},{1,root->revision,root->world_epoch},facets);REQUIRE(preview);CHECK(preview.Value().affected.size()==6);CHECK(preview.Value().coverage.size()==14);REQUIRE(preview.Value().geometry);CHECK(std::ranges::count(preview.Value().geometry->colours,std::array<float,4>{.1f,.4f,1,1})==14*48);CHECK(std::ranges::count(preview.Value().geometry->colours,std::array<float,4>{.1f,1,.2f,1})==6*48);
	a.coverage.reset();const auto off=presenter.Query({root->world_epoch,company->index.base(),a},{1,root->revision,root->world_epoch},facets);REQUIRE(off);CHECK(off.Value().affected.size()==6);CHECK(off.Value().coverage.empty());REQUIRE(off.Value().geometry);CHECK(off.Value().geometry->positions.size()==6*48);CHECK(InfoMapBytes()==before);CHECK(company->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);CHECK(TimerGameTick::counter==tick);
}
TEST_CASE("W43-005 original rail station depot and coverage controls copy without mutation", "[.world3d-native]") {
	FacilitySelectorWindows fixture;const auto before=InfoMapBytes();const auto money=fixture.company->money;const auto random=_random;auto *toolbar=ShowBuildRailToolbar(RAILTYPE_RAIL);REQUIRE(toolbar);
	toolbar->OnClick({},WID_RAT_BUILD_STATION,1);auto *picker=FindWindowById(WindowClass::BuildStation,TransportType::Rail);REQUIRE(picker);CHECK(_thd.GetCallbackWnd()==toolbar);
	for(unsigned axis=0;axis<2;++axis){picker->OnClick({},WID_BRAS_PLATFORM_DIR_X+axis,1);picker->OnClick({},WID_BRAS_PLATFORM_NUM_2,1);picker->OnClick({},WID_BRAS_PLATFORM_LEN_3,1);const auto copied=ReadOriginalRailFacilityPlacement({168,180});REQUIRE(copied);CHECK(copied->start==Picking::PickTile{10,11});CHECK(copied->end==copied->start);CHECK(copied->operation==FacilityOperation::RailStation);CHECK(copied->axis==axis);CHECK(copied->width==2);CHECK(copied->height==3);CHECK(copied->spec_class==STAT_CLASS_DFLT.base());CHECK(copied->spec_index==0);}
	picker->OnClick({},WID_BRAS_HIGHLIGHT_ON,1);const auto on=ReadOriginalRailFacilityPlacement({168,180});REQUIRE(on);REQUIRE(on->coverage);CHECK(on->coverage->left==_thd.offs.x/16);CHECK(on->coverage->extra_width==_thd.new_outersize.x/16);picker->OnClick({},WID_BRAS_HIGHLIGHT_OFF,1);const auto off=ReadOriginalRailFacilityPlacement({168,180});REQUIRE(off);CHECK_FALSE(off->coverage);CHECK(*on!=*off);
	ResetObjectToPlace();toolbar->OnClick({},WID_RAT_BUILD_DEPOT,1);picker=FindWindowById(WindowClass::BuildDepot,TransportType::Rail);REQUIRE(picker);for(unsigned direction=0;direction<4;++direction){picker->OnClick({},WID_BRAD_DEPOT_NE+direction,1);const auto copied=ReadOriginalRailFacilityPlacement({168,180});REQUIRE(copied);CHECK(copied->operation==FacilityOperation::RailDepot);CHECK(copied->direction==direction);CHECK_FALSE(copied->coverage);}
	ResetObjectToPlace();CHECK_FALSE(ReadOriginalRailFacilityPlacement({168,180}));CHECK_FALSE(ReadOriginalRailFacilityPlacement({-1,180}));CHECK(InfoMapBytes()==before);CHECK(fixture.company->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
}
TEST_CASE("W43-005 original bus truck tram and depot selectors retain native orientations", "[.world3d-native]") {
	FacilitySelectorWindows fixture;const auto before=InfoMapBytes();const auto money=fixture.company->money;
	for(const auto type:{ROADTYPE_ROAD,ROADTYPE_TRAM}) {
		auto *toolbar=ShowBuildRoadToolbar(type);REQUIRE(toolbar);
		std::optional<AutoRestoreBackup<RoadType>> tram;
		if(type==ROADTYPE_TRAM) {
			CHECK_FALSE(CanBuildVehicleInfrastructure(VehicleType::Road,RoadTramType::Tram));for(const auto widget:{WID_ROT_DEPOT,WID_ROT_BUILD_WAYPOINT,WID_ROT_BUS_STATION,WID_ROT_TRUCK_STATION})CHECK(toolbar->IsWidgetDisabled(widget));toolbar->OnClick({},WID_ROT_BUS_STATION,1);CHECK_FALSE(ReadOriginalRoadFacilityPlacement({168,180}));
			Engine *available=nullptr;for(auto *engine:Engine::IterateType(VehicleType::Road))if(engine->company_avail.Test(fixture.company->index)){available=engine;break;}REQUIRE(available);tram.emplace(available->VehInfo<RoadVehicleInfo>().roadtype,ROADTYPE_TRAM);REQUIRE(CanBuildVehicleInfrastructure(VehicleType::Road,RoadTramType::Tram));toolbar->OnInvalidateData();CHECK_FALSE(toolbar->IsWidgetDisabled(WID_ROT_BUS_STATION));
		}
		for(unsigned stop=0;stop<2;++stop){ResetObjectToPlace();const auto widget=stop?WID_ROT_TRUCK_STATION:WID_ROT_BUS_STATION;toolbar->OnClick({},widget,1);CAPTURE(unsigned(type),stop,toolbar->IsWidgetDisabled(widget),toolbar->IsWidgetLowered(widget),_thd.GetCallbackWnd()==toolbar);std::string open;for(const auto *window:Window::Iterate())open+=std::to_string(unsigned(window->window_class))+":"+std::to_string(int32_t(window->window_number))+" ";INFO(open);auto *picker=FindWindowById(stop?WindowClass::BuildTruckStation:WindowClass::BuildBusStation,TransportType::Road);REQUIRE(picker);for(unsigned orientation=type==ROADTYPE_TRAM?4:0;orientation<6;++orientation){picker->OnClick({},WID_BROS_STATION_NE+orientation,1);const auto copied=ReadOriginalRoadFacilityPlacement({168,180});REQUIRE(copied);CHECK(copied->operation==FacilityOperation::RoadStop);CHECK(copied->type==type);CHECK(copied->stop_type==stop);CHECK(copied->drive_through==(orientation>=4));CHECK(copied->direction==(orientation>=4?orientation-4:orientation));}}
		ResetObjectToPlace();toolbar->OnClick({},WID_ROT_DEPOT,1);auto *picker=FindWindowById(WindowClass::BuildDepot,TransportType::Road);REQUIRE(picker);for(unsigned direction=0;direction<4;++direction){picker->OnClick({},WID_BROD_DEPOT_NE+direction,1);const auto copied=ReadOriginalRoadFacilityPlacement({168,180});REQUIRE(copied);CHECK(copied->operation==FacilityOperation::RoadDepot);CHECK(copied->type==type);CHECK(copied->direction==direction);}
		ResetObjectToPlace();tram.reset();if(type==ROADTYPE_TRAM){CHECK_FALSE(CanBuildVehicleInfrastructure(VehicleType::Road,RoadTramType::Tram));toolbar->OnInvalidateData();CHECK(toolbar->IsWidgetDisabled(WID_ROT_BUS_STATION));}
	}
	ResetObjectToPlace();CHECK_FALSE(ReadOriginalRoadFacilityPlacement({168,180}));CHECK(InfoMapBytes()==before);CHECK(fixture.company->money==money);
}
TEST_CASE("W43-005 original airport class and list selectors expose nine base choices", "[.world3d-native]") {
	FacilitySelectorWindows fixture;AutoRestoreBackup year(TimerGameCalendar::year,TimerGameCalendar::Year{2020});AutoRestoreBackup expiry(_settings_game.station.never_expire_airports,true);const auto before=InfoMapBytes();const auto money=fixture.company->money;
	auto *toolbar=ShowBuildAirToolbar();REQUIRE(toolbar);toolbar->OnClick({},WID_AT_AIRPORT,1);auto *picker=FindWindowById(WindowClass::BuildStation,TransportType::Air);REQUIRE(picker);std::set<unsigned> choices;
	for(unsigned cls=0;cls<AirportClass::GetClassCount();++cls){picker->OnDropdownSelect(WID_AP_CLASS_DROPDOWN,cls,0);const auto *group=AirportClass::Get(AirportClassID{uint8_t(cls)});for(unsigned row=0;row<group->GetSpecCount();++row){const auto *spec=group->GetSpec(row);if(!spec->IsAvailable())continue;auto *scroll=picker->GetScrollbar(WID_AP_SCROLLBAR);scroll->ScrollTowards(row);const auto *list=picker->GetWidget<NWidgetBase>(WID_AP_AIRPORT_LIST);REQUIRE(scroll->GetCapacity()>0);const int step=list->current_y/scroll->GetCapacity();picker->OnClick({int(list->pos_x+1),int(list->pos_y+(row-scroll->GetPosition())*step+step/2)},WID_AP_AIRPORT_LIST,1);const auto copied=ReadOriginalAirFacilityPlacement({168,180});REQUIRE(copied);CHECK(copied->operation==FacilityOperation::Airport);CHECK(copied->type==spec->GetIndex());CHECK(copied->layout==0);choices.insert(copied->type);}}
	CHECK(choices==std::set<unsigned>{0,1,2,3,4,5,6,7,8});ResetObjectToPlace();CHECK_FALSE(ReadOriginalAirFacilityPlacement({168,180}));CHECK(InfoMapBytes()==before);CHECK(fixture.company->money==money);
}
TEST_CASE("W43-005 original water selectors preserve depot axes and editor widget inventory", "[.world3d-native]") {
	FacilitySelectorWindows fixture;const auto before=InfoMapBytes();const auto money=fixture.company->money;auto *toolbar=ShowBuildDocksToolbar();REQUIRE(toolbar);
	for(const auto widget:{WID_DT_DEPOT,WID_DT_STATION,WID_DT_BUOY,WID_DT_LOCK}){ResetObjectToPlace();toolbar->OnClick({},widget,1);const auto copied=ReadOriginalWaterFacilityPlacement({168,180});REQUIRE(copied);CHECK(copied->operation==(widget==WID_DT_DEPOT?FacilityOperation::ShipDepot:widget==WID_DT_STATION?FacilityOperation::Dock:widget==WID_DT_BUOY?FacilityOperation::Buoy:FacilityOperation::Lock));if(widget==WID_DT_DEPOT){auto *picker=FindWindowById(WindowClass::BuildDepot,TransportType::Water);REQUIRE(picker);for(unsigned axis=0;axis<2;++axis){picker->OnClick({},WID_BDD_X+axis,1);const auto selected=ReadOriginalWaterFacilityPlacement({168,180});REQUIRE(selected);CHECK(selected->axis==axis);}}}
	ResetObjectToPlace();CloseWindowByClass(WindowClass::BuildToolbar);{AutoRestoreBackup mode(_game_mode,GameMode::Editor);auto *editor=ShowBuildDocksScenToolbar();REQUIRE(editor);editor->OnClick({},WID_DT_LOCK,1);REQUIRE(ReadOriginalWaterFacilityPlacement({168,180}));editor->OnClick({},WID_DT_CANAL,1);CHECK_FALSE(ReadOriginalWaterFacilityPlacement({168,180}));ResetObjectToPlace();editor->Close();Window::DeleteClosedWindows();}
	ResetObjectToPlace();CHECK(InfoMapBytes()==before);CHECK(fixture.company->money==money);
}
TEST_CASE("W43-005 reverse rail drags and native keep rail control retain exact arguments", "[.world3d-native]") {
	FacilitySelectorWindows fixture;const auto before=InfoMapBytes();const auto money=fixture.company->money;auto *toolbar=ShowBuildRailToolbar(RAILTYPE_RAIL);REQUIRE(toolbar);toolbar->OnClick({},WID_RAT_BUILD_STATION,1);auto *picker=FindWindowById(WindowClass::BuildStation,TransportType::Rail);REQUIRE(picker);picker->OnClick({},WID_BRAS_PLATFORM_DIR_X,1);picker->OnClick({},WID_BRAS_PLATFORM_DRAG_N_DROP,1);REQUIRE(_settings_client.gui.station_dragdrop);
	toolbar->OnPlaceObject({248,232},TileXY(15,14));toolbar->OnPlaceDrag(VPM_X_AND_Y_LIMITED,DDSP_BUILD_STATION,{200,200});REQUIRE(_special_mouse_mode==SpecialMouseMode::Sizing);const auto build=ReadOriginalRailFacilityPlacement({200,200});REQUIRE(build);CHECK(build->operation==FacilityOperation::RailStation);CHECK(build->start==Picking::PickTile{12,12});CHECK(build->end==build->start);CHECK(build->width==3);CHECK(build->height==4);
	ResetObjectToPlace();toolbar->OnClick({},WID_RAT_BUILD_STATION,1);toolbar->OnClick({},WID_RAT_REMOVE,1);toolbar->OnPlaceObject({248,232},TileXY(15,14));toolbar->OnPlaceDrag(VPM_X_AND_Y_LIMITED,DDSP_REMOVE_STATION,{200,200});for(bool ctrl:{false,true}){_ctrl_pressed=ctrl;const auto remove=ReadOriginalRailFacilityPlacement({200,200});REQUIRE(remove);CHECK(remove->operation==FacilityOperation::RemoveRailStation);CHECK(remove->start==Picking::PickTile{15,14});CHECK(remove->end==Picking::PickTile{12,12});CHECK(remove->keep_rail==!ctrl);}
	CHECK_FALSE(ReadOriginalRailFacilityPlacement({-1,200}));CHECK(InfoMapBytes()==before);CHECK(fixture.company->money==money);
}
TEST_CASE("W43-005 reverse road stop drags and native remove road control retain exact arguments", "[.world3d-native]") {
	FacilitySelectorWindows fixture;const auto before=InfoMapBytes();const auto money=fixture.company->money;auto *toolbar=ShowBuildRoadToolbar(ROADTYPE_ROAD);REQUIRE(toolbar);toolbar->OnClick({},WID_ROT_BUS_STATION,1);auto *picker=FindWindowById(WindowClass::BuildBusStation,TransportType::Road);REQUIRE(picker);picker->OnClick({},WID_BROS_STATION_X,1);
	toolbar->OnPlaceObject({248,232},TileXY(15,14));toolbar->OnPlaceDrag(VPM_X_AND_Y_LIMITED,DDSP_BUILD_BUSSTOP,{200,200});const auto build=ReadOriginalRoadFacilityPlacement({200,200});REQUIRE(build);CHECK(build->operation==FacilityOperation::RoadStop);CHECK(build->start==Picking::PickTile{12,12});CHECK(build->end==build->start);CHECK(build->width==4);CHECK(build->height==3);CHECK(build->drive_through);CHECK(build->direction==0);
	ResetObjectToPlace();toolbar->OnClick({},WID_ROT_BUS_STATION,1);toolbar->OnClick({},WID_ROT_REMOVE,1);toolbar->OnPlaceObject({248,232},TileXY(15,14));toolbar->OnPlaceDrag(VPM_X_AND_Y,DDSP_REMOVE_BUSSTOP,{200,200});for(bool ctrl:{false,true}){_ctrl_pressed=ctrl;const auto remove=ReadOriginalRoadFacilityPlacement({200,200});REQUIRE(remove);CHECK(remove->operation==FacilityOperation::RemoveRoadStop);CHECK(remove->start==Picking::PickTile{12,12});CHECK(remove->end==remove->start);CHECK(remove->width==4);CHECK(remove->height==3);CHECK(remove->remove_road==ctrl);}
	CHECK(InfoMapBytes()==before);CHECK(fixture.company->money==money);
}
TEST_CASE("W43-005 original waypoint empty target copies original native error fallback", "[.world3d-native]") {
	FacilitySelectorWindows fixture;TileIndex selected=INVALID_TILE;for(auto tile:Map::Iterate())if(TileX(tile)>3 && TileY(tile)>3 && IsTileType(tile,TileType::Clear)){selected=tile;break;}REQUIRE(selected!=INVALID_TILE);const Point point{int(TileX(selected)*16+8),int(TileY(selected)*16+8)};const auto before=InfoMapBytes();const auto money=fixture.company->money;const auto root=Snapshot::LatestTickSnapshot();REQUIRE(root);ConstructionCommands commands;
	auto *toolbar=ShowBuildRailToolbar(RAILTYPE_RAIL);REQUIRE(toolbar);toolbar->OnClick({},WID_RAT_BUILD_WAYPOINT,1);const auto rail=ReadOriginalRailFacilityPlacement(point);REQUIRE(rail);CHECK(rail->operation==FacilityOperation::RailWaypoint);CHECK(rail->axis==0);CHECK(rail->width==1);CHECK(rail->height==1);CHECK(rail->spec_class==STAT_CLASS_WAYP.base());CHECK(rail->spec_index==0);CHECK_FALSE(rail->adjacent);const auto expected_rail=Command<Commands::BuildRailWaypoint>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,selected,{selected,Axis::X,1,1,STAT_CLASS_WAYP,0,StationID::Invalid(),false});REQUIRE(expected_rail.Failed());const auto actual_rail=commands.QueryConstruction({root->world_epoch,fixture.company->index.base(),*rail});CHECK(actual_rail.disposition==ConstructionDisposition::Failed);CHECK(actual_rail.cost.GetErrorMessage()==expected_rail.GetErrorMessage());
	ResetObjectToPlace();toolbar=ShowBuildRoadToolbar(ROADTYPE_ROAD);REQUIRE(toolbar);toolbar->OnClick({},WID_ROT_BUILD_WAYPOINT,1);const auto road=ReadOriginalRoadFacilityPlacement(point);REQUIRE(road);CHECK(road->operation==FacilityOperation::RoadWaypoint);CHECK(road->axis==0);CHECK(road->width==1);CHECK(road->height==1);CHECK(road->spec_class==ROADSTOP_CLASS_WAYP.base());CHECK(road->spec_index==0);CHECK_FALSE(road->adjacent);const auto expected_road=Command<Commands::BuildRoadWaypoint>::Unsafe<CommandCallback>(StringID{0},nullptr,true,true,selected,{selected,Axis::X,1,1,ROADSTOP_CLASS_WAYP,0,StationID::Invalid(),false});REQUIRE(expected_road.Failed());const auto actual_road=commands.QueryConstruction({root->world_epoch,fixture.company->index.base(),*road});CHECK(actual_road.disposition==ConstructionDisposition::Failed);CHECK(actual_road.cost.GetErrorMessage()==expected_road.GetErrorMessage());CHECK(InfoMapBytes()==before);CHECK(fixture.company->money==money);
}
