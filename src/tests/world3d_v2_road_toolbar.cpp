/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "world3d_v2_info_fixture.h"
#include "../road_gui.h"
#include "../window_gui.h"
#include "../window_func.h"
#include "../tilehighlight_func.h"
#include "../viewport_func.h"
#include "../widgets/road_widget.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../world3d/frontend/construction_commands.h"
#include "../command_func.h"
#include "../road_cmd.h"
using namespace World3D::Frontend;

TEST_CASE("W41-004 original road toolbar copies native axis halves remove and conversion without mutation", "[.world3d-native]")
{
	InfoFixture fixture;
	AutoRestoreBackup mode(_game_mode,GameMode::Editor);
	AutoRestoreBackup linked(_settings_client.gui.link_terraform_toolbar,false);
	AutoRestoreBackup control(_ctrl_pressed,false);
	AutoRestoreBackup highlight(_thd);
	AutoRestoreBackup special(_special_mouse_mode);
	REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();
	AutoRestoreBackup local(_local_company,company->index),current(_current_company,company->index);
	UnInitWindowSystem();InitWindowSystem();
	WindowDesc desc(WindowPosition::Manual,"",0,0,WindowClass::MainToolbar,WindowClass::None,{},{});
	auto *alignment=new Window(desc);alignment->window_class=WindowClass::MainToolbar;alignment->window_number=0;
	alignment->left=0;alignment->top=0;alignment->width=800;alignment->height=24;
	struct Cleanup {~Cleanup(){ResetObjectToPlace();UnInitWindowSystem();}} cleanup;
	CHECK_FALSE(ReadOriginalRoadPlacement({160,176}));
	const auto before=InfoMapBytes();const auto money=company->money;
	ConstructionCommands commands;const auto epoch=World3D::Snapshot::LatestTickSnapshot()->world_epoch;
	for(const auto type:{ROADTYPE_ROAD,ROADTYPE_TRAM}) {
		auto *toolbar=ShowBuildRoadScenToolbar(type);REQUIRE(toolbar);
		for(const auto widget:{WID_ROT_ROAD_X,WID_ROT_ROAD_Y,WID_ROT_AUTOROAD,WID_ROT_CONVERT_ROAD}) {
			ResetObjectToPlace();toolbar->OnClick({},widget,1);
			CHECK(_thd.GetCallbackWnd()==toolbar);
			const auto hover=ReadOriginalRoadPlacement({168,180});
			if(widget==WID_ROT_AUTOROAD)CHECK_FALSE(hover);
			else {REQUIRE(hover);CHECK(hover->type==type);CHECK(hover->start==World3D::Picking::PickTile{10,11});CHECK(hover->end==hover->start);
				CHECK(hover->operation==(widget==WID_ROT_CONVERT_ROAD?RoadOperation::Convert:RoadOperation::Build));
				if(widget!=WID_ROT_CONVERT_ROAD) {CHECK(hover->axis==(widget==WID_ROT_ROAD_X?0:1));CHECK(hover->start_half==(widget==WID_ROT_ROAD_X));CHECK(hover->end_half==hover->start_half);}}
			_tile_fract_coords={8,4};toolbar->OnPlaceObject({168,180},TileXY(10,11));
			const auto method=widget==WID_ROT_ROAD_X?VPM_FIX_Y:widget==WID_ROT_ROAD_Y?VPM_FIX_X:widget==WID_ROT_AUTOROAD?VPM_X_OR_Y:VPM_X_AND_Y;
			const auto process=widget==WID_ROT_ROAD_X?DDSP_PLACE_ROAD_X_DIR:widget==WID_ROT_ROAD_Y?DDSP_PLACE_ROAD_Y_DIR:widget==WID_ROT_AUTOROAD?DDSP_PLACE_AUTOROAD:DDSP_CONVERT_ROAD;
			_thd.size={48,16};toolbar->OnPlaceDrag(method,process,{216,180});
			const auto drag=ReadOriginalRoadPlacement({216,180});REQUIRE(drag);
			CHECK(drag->start==World3D::Picking::PickTile{10,11});CHECK(drag->end==World3D::Picking::PickTile{uint32_t(_thd.selend.x/16),uint32_t(_thd.selend.y/16)});
			CHECK(drag->type==type);
			if(widget!=WID_ROT_CONVERT_ROAD) {CHECK(drag->axis==(widget==WID_ROT_ROAD_Y?1:0));CHECK(drag->start_half==(widget!=WID_ROT_ROAD_Y));CHECK(drag->end_half==(widget!=WID_ROT_ROAD_Y));}
			else {_ctrl_pressed=true;REQUIRE(ReadOriginalRoadPlacement({216,180}));CHECK(ReadOriginalRoadPlacement({216,180})->diagonal);_ctrl_pressed=false;}
			const auto end=TileVirtXY(_thd.selend.x,_thd.selend.y),start=TileXY(10,11);
			const auto reference=widget==WID_ROT_CONVERT_ROAD?Command<Commands::ConvertRoad>::Do({},end,start,type,false):Command<Commands::BuildRoadLong>::Do({},end,start,type,widget==WID_ROT_ROAD_Y?Axis::Y:Axis::X,DisallowedRoadDirections{},widget!=WID_ROT_ROAD_Y,widget!=WID_ROT_ROAD_Y,false);
			const auto actual=commands.QueryConstruction({epoch,company->index.base(),*drag});
			CHECK(actual.cost.Succeeded()==reference.Succeeded());CHECK(actual.cost.GetCost()==reference.GetCost());CHECK(actual.cost.GetErrorMessage()==reference.GetErrorMessage());
		}
		ResetObjectToPlace();toolbar->OnClick({},WID_ROT_ROAD_X,1);toolbar->OnClick({},WID_ROT_REMOVE,1);
		REQUIRE(ReadOriginalRoadPlacement({160,176}));CHECK(ReadOriginalRoadPlacement({160,176})->operation==RoadOperation::Remove);
		ResetObjectToPlace();toolbar->OnClick({},WID_ROT_ROAD_X,1);
		if(type==ROADTYPE_ROAD) {toolbar->OnClick({},WID_ROT_ONE_WAY,1);REQUIRE(ReadOriginalRoadPlacement({160,176}));CHECK(ReadOriginalRoadPlacement({160,176})->directions==2);}
		else {REQUIRE(ReadOriginalRoadPlacement({160,176}));CHECK(ReadOriginalRoadPlacement({160,176})->directions==0);}
		ResetObjectToPlace();CHECK_FALSE(ReadOriginalRoadPlacement({160,176}));
	}
	CHECK_FALSE(ReadOriginalRoadPlacement({-1,176}));CHECK(InfoMapBytes()==before);CHECK(company->money==money);
}

TEST_CASE("W41-004 original road hotkeys retain selectors and native restrictions", "[.world3d-native]")
{
	InfoFixture fixture;AutoRestoreBackup linked(_settings_client.gui.link_terraform_toolbar,false);
	REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();
	AutoRestoreBackup local(_local_company,company->index),current(_current_company,company->index);
	UnInitWindowSystem();InitWindowSystem();
	WindowDesc desc(WindowPosition::Manual,"",0,0,WindowClass::MainToolbar,WindowClass::None,{},{});
	auto *alignment=new Window(desc);alignment->window_class=WindowClass::MainToolbar;alignment->window_number=0;
	alignment->left=0;alignment->top=0;alignment->width=800;alignment->height=24;
	struct Cleanup {~Cleanup(){ResetObjectToPlace();UnInitWindowSystem();}} cleanup;
	const auto before=InfoMapBytes();auto *toolbar=ShowBuildRoadToolbar(ROADTYPE_ROAD);REQUIRE(toolbar);
	for(const auto widget:{WID_ROT_ROAD_X,WID_ROT_ROAD_Y,WID_ROT_AUTOROAD,WID_ROT_DEMOLISH,WID_ROT_DEPOT,WID_ROT_BUILD_WAYPOINT,WID_ROT_BUS_STATION,WID_ROT_TRUCK_STATION,WID_ROT_BUILD_BRIDGE,WID_ROT_BUILD_TUNNEL,WID_ROT_CONVERT_ROAD}) {
		ResetObjectToPlace();CHECK_FALSE(toolbar->IsWidgetDisabled(widget));
		CHECK(toolbar->OnHotkey(widget)==EventState::Handled);CHECK(_thd.GetCallbackWnd()==toolbar);CHECK(toolbar->IsWidgetLowered(widget));
		if(widget==WID_ROT_DEPOT)CHECK(FindWindowById(WindowClass::BuildDepot,TransportType::Road));
		if(widget==WID_ROT_BUILD_WAYPOINT)CHECK_FALSE(FindWindowById(WindowClass::BuildWaypoint,TransportType::Road));
		if(widget==WID_ROT_BUS_STATION)CHECK(FindWindowById(WindowClass::BuildBusStation,TransportType::Road));
		if(widget==WID_ROT_TRUCK_STATION)CHECK(FindWindowById(WindowClass::BuildTruckStation,TransportType::Road));
	}
	CHECK(InfoMapBytes()==before);
	ResetObjectToPlace();toolbar->Close();Window::DeleteClosedWindows();
	CHECK_FALSE(ShowBuildRoadToolbar(ROADTYPE_TRAM)); // Base save has no introduced tram vehicle type.
}
