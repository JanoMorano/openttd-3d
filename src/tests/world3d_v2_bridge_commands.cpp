/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/bridge_tools.h"
#include "../world3d/frontend/construction_commands.h"
#include "world3d_v2_info_fixture.h"
#include "world3d_v2_bridge_fixture.h"
#include "../rail.h"
#include "../core/pool_type.hpp"
#include "../rail_gui.h"
#include "../road_gui.h"
#include "../widgets/rail_widget.h"
#include "../widgets/road_widget.h"
#include "../widgets/bridge_widget.h"
#include "../window_func.h"
#include "../window_gui.h"
#include "../tilehighlight_func.h"
#include "../gui.h"
#include "../world3d/ui/construction_presenter.h"
#include "../world3d/landscape/terrain_mesher.h"
#include "../world3d/snapshot/openttd_world_source.h"
#include "../tunnelbridge.h"
#include "../tunnelbridge_map.h"
#include "../world3d/landscape/chunk_input.h"
#include "../signal_func.h"
#include <thread>
using namespace World3D;
using namespace World3D::Frontend;
namespace {
CommandCost BridgeReference(const BridgeIntent &a,bool estimate)
{
	const auto start=TileXY(a.start.x,a.start.y),end=TileXY(a.end.x,a.end.y);
	if(a.operation==BridgeOperation::Build)return Command<Commands::BuildBridge>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,start,static_cast<TransportType>(a.transport),a.type,static_cast<RailType>(a.rail_type),static_cast<RoadType>(a.road_type)});
	if(a.operation==BridgeOperation::Tunnel)return Command<Commands::BuildTunnel>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,static_cast<TransportType>(a.transport),static_cast<RailType>(a.rail_type),static_cast<RoadType>(a.road_type)});
	return Command<Commands::LandscapeClear>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start});
}
void SameBridgeCost(CommandCost a,CommandCost b)
{
	CHECK(a.Succeeded()==b.Succeeded());CHECK(a.GetCost()==b.GetCost());CHECK(a.GetErrorMessage()==b.GetErrorMessage());CHECK(a.GetExtraErrorMessage()==b.GetExtraErrorMessage());CHECK(a.GetErrorOwner()==b.GetErrorOwner());CHECK(a.GetExpensesType()==b.GetExpensesType());CHECK(a.GetEncodedMessage()==b.GetEncodedMessage());
}
struct Cleanup {~Cleanup(){Snapshot::StopTickSnapshotSource();PoolBase::Clean(PoolType::Normal);}};
}
TEST_CASE("W42-005 malformed bridge payload is rejected before native access")
{
	BridgeIntent a;a.start={3,4};a.end={7,4};CHECK(ValidBridgeIntent(a));a.operation=static_cast<BridgeOperation>(255);CHECK_FALSE(ValidBridgeIntent(a));a.operation=BridgeOperation::Build;a.transport=3;CHECK_FALSE(ValidBridgeIntent(a));a.transport=0;a.type=13;CHECK_FALSE(ValidBridgeIntent(a));a.type=0;a.rail_type=64;CHECK_FALSE(ValidBridgeIntent(a));a.rail_type=0;a.operation=BridgeOperation::Tunnel;CHECK_FALSE(ValidBridgeIntent(a));a.end=a.start;CHECK(ValidBridgeIntent(a));
	ConstructionCommands commands;ConstructionResult rejected;std::thread worker([&]{rejected=commands.QueryConstruction({1,0,a});});worker.join();CHECK(rejected.rejection==ConstructionRejection::WrongThread);
}
TEST_CASE("W42-005 native bridge costs preserve all13 styles six transport profiles and denied span errors", "[.world3d-ni]")
{
	AutoRestoreBackup settings(_settings_game);InfoFixture fixture;Cleanup cleanup;const auto sites=PrepareBridgeSites([](bool v,const std::string &why){INFO(why);REQUIRE(v);});REQUIRE(sites.size()==14);
	auto *company=*Company::Iterate().begin();AutoRestoreBackup actor(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});AutoRestoreBackup year(TimerGameCalendar::year,TimerGameCalendar::Year{2050});AutoRestoreBackup available(company->avail_railtypes,RailTypes{RAILTYPE_RAIL,RAILTYPE_ELECTRIC,RAILTYPE_MONO,RAILTYPE_MAGLEV});AutoRestoreBackup roads(company->avail_roadtypes,RoadTypes{ROADTYPE_ROAD,ROADTYPE_TRAM});
	ConstructionCommands commands;const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;const auto before=InfoMapBytes();const auto money=company->money;const auto random=_random;
	for(unsigned type=0;type<13;++type)for(unsigned mode=0;mode<6;++mode)for(bool reverse:{false,true}) {
		BridgeIntent a;a.start={24,46};a.end={24+(type==1 || type==9?3u:4u),46};a.type=type;a.transport=mode>=4;a.rail_type=mode>=4?255:mode;a.road_type=mode==4?0:mode==5?1:63;if(reverse)std::swap(a.start,a.end);
		const auto expected=BridgeReference(a,true);CAPTURE(type,mode,reverse,expected.GetErrorMessage());REQUIRE(expected.Succeeded());const auto result=commands.QueryConstruction({epoch,company->index.base(),a});SameBridgeCost(result.cost,expected);CHECK(result.disposition==ConstructionDisposition::Estimated);
	}
	for(unsigned variant=0;variant<4;++variant) {
		BridgeIntent a;a.start={24,46};a.end={28,46};if(variant==0)a.end=a.start;if(variant==1)a.end.y=47;if(variant==2){a.type=1;a.end={30,46};}if(variant==3)a.rail_type=63;
		const auto expected=BridgeReference(a,true);REQUIRE(expected.Failed());SameBridgeCost(commands.QueryConstruction({epoch,company->index.base(),a}).cost,expected);
	}
	CHECK(InfoMapBytes()==before);CHECK(company->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
}
TEST_CASE("W42-005 original bridge selector exposes its actual sorted row without mutation", "[.world3d-ni]")
{
	AutoRestoreBackup settings(_settings_game);InfoFixture fixture;Cleanup cleanup;PrepareBridgeSites([](bool v,const std::string &why){INFO(why);REQUIRE(v);});auto *company=*Company::Iterate().begin();AutoRestoreBackup actor(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup control(_ctrl_pressed,false);AutoRestoreBackup year(TimerGameCalendar::year,TimerGameCalendar::Year{2050});AutoRestoreBackup available(company->avail_railtypes,RailTypes{RAILTYPE_RAIL});AutoRestoreBackup cursor(_cursor);
	UnInitWindowSystem();InitWindowSystem();WindowDesc desc(WindowPosition::Manual,"",0,0,WindowClass::MainToolbar,WindowClass::None,{},{});auto *main=new Window(desc);main->window_class=WindowClass::MainToolbar;main->width=800;main->height=24;
	struct Windows{~Windows(){ResetObjectToPlace();UnInitWindowSystem();}}windows;
	const auto before=InfoMapBytes();const auto money=company->money;ShowBuildBridgeWindow(TileXY(24,46),TileXY(28,46),TransportType::Rail,RAILTYPE_RAIL,INVALID_ROADTYPE);
	auto *dialog=FindWindowById(WindowClass::BuildBridge,to_underlying(TransportType::Rail));REQUIRE(dialog);const auto *list=dialog->GetWidget<NWidgetBase>(WID_BBS_BRIDGE_LIST);REQUIRE(list);
	// Native Listing default is descending maximum speed: silicon tube12 first.
	_cursor.pos={dialog->left+list->pos_x+int(list->current_x/2),dialog->top+list->pos_y+int(dialog->resize.step_height/2)};const auto selection=ReadOriginalBridgeSelection();REQUIRE(selection);CHECK(selection->start==Picking::PickTile{24,46});CHECK(selection->end==Picking::PickTile{28,46});CHECK(selection->type==12);
	dialog->OnDropdownSelect(WID_BBS_DROPDOWN_CRITERIA,2,0);dialog->OnClick({},WID_BBS_DROPDOWN_ORDER,1);const auto sorted=ReadOriginalBridgeSelection();REQUIRE(sorted);CHECK(sorted->type!=selection->type);CHECK(InfoMapBytes()==before);CHECK(company->money==money);dialog->Close();CHECK_FALSE(ReadOriginalBridgeSelection());
}
TEST_CASE("W42-005 original road tram and rail structure tools copy native snapped endpoints", "[.world3d-ni]")
{
	AutoRestoreBackup settings(_settings_game);InfoFixture fixture;Cleanup cleanup;auto *company=*Company::Iterate().begin();AutoRestoreBackup actor(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup highlight(_thd);AutoRestoreBackup special(_special_mouse_mode);AutoRestoreBackup linked(_settings_client.gui.link_terraform_toolbar,false);
	AutoRestoreBackup roadtypes(company->avail_roadtypes,RoadTypes{ROADTYPE_ROAD,ROADTYPE_TRAM});
	UnInitWindowSystem();InitWindowSystem();WindowDesc desc(WindowPosition::Manual,"",0,0,WindowClass::MainToolbar,WindowClass::None,{},{});auto *main=new Window(desc);main->window_class=WindowClass::MainToolbar;main->width=800;main->height=24;
	struct Windows{~Windows(){ResetObjectToPlace();UnInitWindowSystem();}}windows;
	const auto before=InfoMapBytes();
	for(unsigned mode=0;mode<3;++mode)for(bool tunnel:{false,true}) {
		CAPTURE(mode,tunnel);
		ResetObjectToPlace();CloseWindowByClass(WindowClass::BuildToolbar);auto *toolbar=mode==0?ShowBuildRailToolbar(RAILTYPE_RAIL):ShowBuildRoadToolbar(mode==1?ROADTYPE_ROAD:ROADTYPE_TRAM);REQUIRE(toolbar);
		const WidgetID widget=mode==0?WidgetID(tunnel?WID_RAT_BUILD_TUNNEL:WID_RAT_BUILD_BRIDGE):WidgetID(tunnel?WID_ROT_BUILD_TUNNEL:WID_ROT_BUILD_BRIDGE);toolbar->OnClick({},widget,1);
		const auto read=[&]{return mode==0?ReadOriginalRailStructurePlacement({392,740}):ReadOriginalRoadStructurePlacement({392,740});};
		const auto hover=read();REQUIRE(hover);CHECK(hover->start==Picking::PickTile{24,46});CHECK(hover->end==hover->start);CHECK(hover->operation==(tunnel?BridgeOperation::Tunnel:BridgeOperation::Build));CHECK(hover->transport==(mode==0?0:1));CHECK(hover->road_type==(mode==0?63:mode==1?0:1));
		if(!tunnel){_special_mouse_mode=SpecialMouseMode::Sizing;_thd.selstart={384,736};_thd.selend={448,736};const auto drag=read();REQUIRE(drag);CHECK(drag->start==Picking::PickTile{24,46});CHECK(drag->end==Picking::PickTile{28,46});}
	}
	CHECK(InfoMapBytes()==before);
}
TEST_CASE("W42-005 native tunnel query owns the true exit and preview covers that exact route", "[.world3d-ni]")
{
	AutoRestoreBackup settings(_settings_game);InfoFixture fixture;Cleanup cleanup;const auto sites=PrepareBridgeSites([](bool v,const std::string &why){INFO(why);REQUIRE(v);});auto *company=*Company::Iterate().begin();AutoRestoreBackup actor(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});
	UpdateSignalsInBuffer(); // Finish the fixture's Do-only batch before a new top-level mutation.
	const auto entry=sites.back(),exit=GetOtherTunnelBridgeEnd(entry);BridgeIntent remove;remove.start=remove.end={TileX(entry),TileY(entry)};remove.operation=BridgeOperation::Remove;REQUIRE(BridgeReference(remove,false).Succeeded());
	BridgeIntent action;action.start=action.end=remove.start;action.operation=BridgeOperation::Tunnel;const auto expected=BridgeReference(action,true);REQUIRE(expected.Succeeded());
	AutoRestoreBackup scratch(_build_tunnel_endtile,TileXY(1,1));const auto before=InfoMapBytes();const auto money=company->money;const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;ConstructionCommands commands;const ConstructionIntent intent{epoch,company->index.base(),action};const auto query=commands.QueryConstruction(intent);SameBridgeCost(query.cost,expected);REQUIRE(query.route_end);CHECK(*query.route_end==Picking::PickTile{TileX(exit),TileY(exit)});CHECK(_build_tunnel_endtile==TileXY(1,1));
	const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);std::vector<Frontend::PresentedPickTriangle> facets;
	for(unsigned x=TileX(entry)/16;x<=TileX(exit)/16;++x){const auto input=Landscape::AssembleLandscapeChunk(root,{x,TileY(entry)/16});REQUIRE(input);const auto mesh=Landscape::BuildTerrain(input->Terrain(),input->Key(),input->Width(),input->Height(),input->Foundations());REQUIRE(mesh);for(size_t f=0;f<mesh->faces.size();++f)if(!mesh->faces[f].wall){Frontend::PresentedPickTriangle triangle;triangle.key=mesh->faces[f].owner;triangle.tile={mesh->faces[f].x,mesh->faces[f].y};triangle.layer=Picking::PickLayer::Terrain;for(unsigned c=0;c<3;++c)triangle.positions[c]=mesh->vertices[mesh->indices[3*f+c]].position;facets.push_back(triangle);}}
	UI::NativeConstructionPresenter presenter;const auto preview=presenter.Query(intent,{1,root->revision,epoch},facets);REQUIRE(preview);CHECK(preview.Value().affected.size()==GetTunnelBridgeLength(entry,exit)+2);REQUIRE(preview.Value().geometry);CHECK(preview.Value().geometry->bounds.min.x<=TileX(entry));CHECK(preview.Value().geometry->bounds.max.x>=TileX(exit)+1);CHECK(InfoMapBytes()==before);CHECK(company->money==money);CHECK(_build_tunnel_endtile==TileXY(1,1));
}
TEST_CASE("W42-005 native ownership and opposing ramp slope errors remain readonly", "[.world3d-ni]")
{
	AutoRestoreBackup settings(_settings_game);InfoFixture fixture;Cleanup cleanup;const auto sites=PrepareBridgeSites([](bool v,const std::string &why){INFO(why);REQUIRE(v);});UpdateSignalsInBuffer();auto *company=*Company::Iterate().begin();AutoRestoreBackup actor(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});ConstructionCommands commands;const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;
	REQUIRE(Company::CanAllocateItem());std::unique_ptr<Company> other(Company::Create());const auto head=sites.front(),tail=GetOtherBridgeEnd(head);const auto owner=GetTileOwner(head);SetTileOwner(head,Owner{other->index.base()});SetTileOwner(tail,Owner{other->index.base()});
	BridgeIntent remove;remove.start=remove.end={TileX(head),TileY(head)};remove.operation=BridgeOperation::Remove;const auto denied_map=InfoMapBytes();const auto denied=BridgeReference(remove,true);REQUIRE(denied.Failed());SameBridgeCost(commands.QueryConstruction({epoch,company->index.base(),remove}).cost,denied);CHECK(InfoMapBytes()==denied_map);SetTileOwner(head,owner);SetTileOwner(tail,owner);
	REQUIRE(ExtractCommandCost(Command<Commands::TerraformLand>::Do(DoCommandFlag::Execute,TileXY(24,46),SLOPE_SW,true)).Succeeded());REQUIRE(GetTileSlope(TileXY(24,46))==SLOPE_SW);BridgeIntent build;build.start={24,46};build.end={28,46};const auto before=InfoMapBytes();const auto money=company->money;const auto random=_random;const auto slope=BridgeReference(build,true);REQUIRE(slope.Failed());SameBridgeCost(commands.QueryConstruction({epoch,company->index.base(),build}).cost,slope);CHECK(InfoMapBytes()==before);CHECK(company->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
}
TEST_CASE("W42-005 independently reloaded bridge tunnel and removal commits match native map money and RNG", "[.world3d-ni]")
{
	AutoRestoreBackup settings(_settings_game);
	for(unsigned kind=0;kind<18;++kind) {
		BridgeIntent action;CommandCost expected;std::vector<uint64_t> expected_map;Money expected_money{};Randomizer expected_random{};
		const auto prepare=[&]{const auto sites=PrepareBridgeSites([](bool v,const std::string &why){INFO(why);REQUIRE(v);});UpdateSignalsInBuffer();const unsigned mode=kind%6;BridgeIntent a;a.transport=mode>=4;a.rail_type=mode>=4?255:mode;a.road_type=mode==4?0:mode==5?1:63;
			if(kind<6){a.type=mode==4?1:mode==5?9:0;a.start={24,46};a.end={24+(a.type==1 || a.type==9?3u:4u),46};}
			else if(kind<12){BridgeIntent remove;remove.operation=BridgeOperation::Remove;remove.start=remove.end={TileX(sites.back()),TileY(sites.back())};REQUIRE(BridgeReference(remove,false).Succeeded());a.operation=BridgeOperation::Tunnel;a.start=a.end=remove.start;}
			else{a.operation=BridgeOperation::Remove;a.start=a.end={TileX(sites[mode]),TileY(sites[mode])};}return a;};
		{InfoFixture fixture;Cleanup cleanup;auto *company=*Company::Iterate().begin();AutoRestoreBackup actor(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});AutoRestoreBackup year(TimerGameCalendar::year,TimerGameCalendar::Year{2050});AutoRestoreBackup railtypes(company->avail_railtypes,RailTypes{RAILTYPE_RAIL,RAILTYPE_ELECTRIC,RAILTYPE_MONO,RAILTYPE_MAGLEV});AutoRestoreBackup roadtypes(company->avail_roadtypes,RoadTypes{ROADTYPE_ROAD,ROADTYPE_TRAM});action=prepare();expected=BridgeReference(action,false);CAPTURE(kind,expected.GetErrorMessage());REQUIRE(expected.Succeeded());expected_map=InfoMapBytes();expected_money=company->money;expected_random=_random;}
		{InfoFixture fixture;Cleanup cleanup;auto *company=*Company::Iterate().begin();AutoRestoreBackup actor(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});AutoRestoreBackup year(TimerGameCalendar::year,TimerGameCalendar::Year{2050});AutoRestoreBackup railtypes(company->avail_railtypes,RailTypes{RAILTYPE_RAIL,RAILTYPE_ELECTRIC,RAILTYPE_MONO,RAILTYPE_MAGLEV});AutoRestoreBackup roadtypes(company->avail_roadtypes,RoadTypes{ROADTYPE_ROAD,ROADTYPE_TRAM});CAPTURE(kind);REQUIRE(prepare()==action);const auto before=InfoMapBytes();const auto money=company->money;ConstructionCommands commands;const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;ConstructionIntent intent{epoch,company->index.base(),action};const auto query=commands.QueryConstruction(intent);SameBridgeCost(query.cost,BridgeReference(action,true));CHECK(InfoMapBytes()==before);CHECK(company->money==money);const auto committed=commands.CommitConstruction(intent);SameBridgeCost(committed.cost,expected);CHECK(committed.disposition==ConstructionDisposition::Executed);CHECK(InfoMapBytes()==expected_map);CHECK(company->money==expected_money);CHECK(_random.state[0]==expected_random.state[0]);CHECK(_random.state[1]==expected_random.state[1]);auto stale=intent;++stale.epoch;CHECK(commands.CommitConstruction(stale).rejection==ConstructionRejection::StaleWorld);auto foreign=intent;foreign.company=255;CHECK(commands.CommitConstruction(foreign).rejection==ConstructionRejection::WrongCompany);CHECK(InfoMapBytes()==expected_map);}
	}
}
