/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/facility_tools.h"
#include "../world3d/frontend/construction_commands.h"
#include "world3d_v2_info_fixture.h"
#include "world3d_v2_water_air_sites.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../station_cmd.h"
#include "../waypoint_cmd.h"
#include "../rail_cmd.h"
#include "../road_cmd.h"
#include "../water_cmd.h"
#include "../landscape_cmd.h"
#include "../core/random_func.hpp"
#include "../window_func.h"
#include "../rail_map.h"
#include "../station_map.h"
#include "../timer/timer_game_calendar.h"
#include "../network/network.h"
#include "../network/network_internal.h"
#include <thread>
using namespace World3D;
using namespace World3D::Frontend;
namespace {
CommandCost FacilityReference(const FacilityIntent &a,bool estimate) {
	const auto start=TileXY(a.start.x,a.start.y),end=TileXY(a.end.x,a.end.y);const auto axis=static_cast<Axis>(a.axis);const auto join=StationID{a.station};
	switch(a.operation) {
		case FacilityOperation::RailStation:return Command<Commands::BuildRailStation>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,static_cast<RailType>(a.type),axis,a.width,a.height,StationClassID{a.spec_class},a.spec_index,join,a.adjacent});
		case FacilityOperation::RemoveRailStation:return Command<Commands::RemoveFromRailStation>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,start,a.keep_rail});
		case FacilityOperation::RailWaypoint:return Command<Commands::BuildRailWaypoint>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,axis,a.width,a.height,StationClassID{a.spec_class},a.spec_index,join,a.adjacent});
		case FacilityOperation::RemoveRailWaypoint:return Command<Commands::RemoveFromRailWaypoint>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,start,a.keep_rail});
		case FacilityOperation::RailDepot:return Command<Commands::BuildRailDepot>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,static_cast<RailType>(a.type),static_cast<DiagDirection>(a.direction)});
		case FacilityOperation::RoadStop:return Command<Commands::BuildRoadStop>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,a.width,a.height,static_cast<RoadStopType>(a.stop_type),a.drive_through,static_cast<DiagDirection>(a.direction),static_cast<RoadType>(a.type),RoadStopClassID{a.spec_class},a.spec_index,join,a.adjacent});
		case FacilityOperation::RemoveRoadStop:return Command<Commands::RemoveRoadStop>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,a.width,a.height,static_cast<RoadStopType>(a.stop_type),a.remove_road});
		case FacilityOperation::RoadWaypoint:return Command<Commands::BuildRoadWaypoint>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,axis,a.width,a.height,RoadStopClassID{a.spec_class},a.spec_index,join,a.adjacent});
		case FacilityOperation::RemoveRoadWaypoint:return Command<Commands::RemoveFromRoadWaypoint>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,start});
		case FacilityOperation::RoadDepot:return Command<Commands::BuildRoadDepot>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,static_cast<RoadType>(a.type),static_cast<DiagDirection>(a.direction)});
		case FacilityOperation::Dock:return Command<Commands::BuildDock>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,join,a.adjacent});
		case FacilityOperation::Buoy:return Command<Commands::BuildBuoy>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start});
		case FacilityOperation::ShipDepot:return Command<Commands::BuildShipDepot>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,axis});
		case FacilityOperation::Airport:return Command<Commands::BuildAirport>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,a.type,a.layout,join,a.adjacent});
		case FacilityOperation::Lock:return Command<Commands::BuildLock>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start});
		case FacilityOperation::Demolish:return Command<Commands::LandscapeClear>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start});
	}return CMD_ERROR;
}
void SameFacilityCost(CommandCost a,CommandCost b) {
	CHECK(a.Succeeded()==b.Succeeded());CHECK(a.GetCost()==b.GetCost());CHECK(a.GetErrorMessage()==b.GetErrorMessage());CHECK(a.GetExtraErrorMessage()==b.GetExtraErrorMessage());CHECK(a.GetErrorOwner()==b.GetErrorOwner());CHECK(a.GetExpensesType()==b.GetExpensesType());CHECK(a.GetEncodedMessage()==b.GetEncodedMessage());
}
struct FacilityEnvironment {
	InfoFixture map;
	Company *company=[] {REQUIRE(Company::GetNumItems());return *Company::Iterate().begin();}();
	AutoRestoreBackup<CompanyID> current{_current_company,company->index},local{_local_company,company->index};
	AutoRestoreBackup<Money> funds{company->money,Money{1'000'000'000}};
	AutoRestoreBackup<PauseModes> pause{_pause_mode,PauseModes{}};
	AutoRestoreBackup<RailTypes> rails{company->avail_railtypes,RailTypes{RAILTYPE_RAIL,RAILTYPE_ELECTRIC,RAILTYPE_MONO,RAILTYPE_MAGLEV}};
	AutoRestoreBackup<RoadTypes> roads{company->avail_roadtypes,RoadTypes{ROADTYPE_ROAD,ROADTYPE_TRAM}};
	AutoRestoreBackup<TimerGameCalendar::Year> year{TimerGameCalendar::year,TimerGameCalendar::Year{2020}};
	AutoRestoreBackup<bool> expiry{_settings_game.station.never_expire_airports,true};
	AutoRestoreBackup<bool> distant{_settings_game.station.distant_join_stations,true};
	FacilityEnvironment() {UnInitWindowSystem();}
};
TileIndex LegalFacilitySite(FacilityIntent &a) {
	for(TileIndex tile:Map::Iterate())if(TileX(tile)>8 && TileY(tile)>8 && TileX(tile)+16<Map::MaxX() && TileY(tile)+16<Map::MaxY()) {
		a.start={TileX(tile),TileY(tile)};a.end=a.start;if(FacilityReference(a,true).Succeeded())return tile;
	}
	FAIL("No native command-valid facility site for operation"<<unsigned(a.operation));return INVALID_TILE;
}
FacilityIntent PrepareFacility(unsigned kind) {
	if(kind>=30) {
		const auto rail=PrepareFacility(0);REQUIRE(FacilityReference(rail,false).Succeeded());FacilityIntent a;a.operation=FacilityOperation::RoadStop;a.adjacent=true;a.station=kind==30?GetStationIndex(TileXY(rail.start.x,rail.start.y)).base():NEW_STATION.base();
		for(auto point:{Picking::PickTile{rail.start.x+3,rail.start.y},{rail.start.x,rail.start.y+2},{rail.start.x-1,rail.start.y},{rail.start.x,rail.start.y-1}})for(uint8_t direction=0;direction<4;++direction){a.start=point;a.end=point;a.direction=direction;if(FacilityReference(a,true).Succeeded())return a;}
		FAIL("No native adjacent road stop join/separate site");return a;
	}
	const unsigned base=kind%15;FacilityIntent a;a.station=NEW_STATION.base();a.adjacent=true;
	switch(base) {
		case 0:a.operation=FacilityOperation::RailStation;a.width=2;a.height=3;break;
		case 1:a.operation=FacilityOperation::RailWaypoint;a.axis=1;a.spec_class=STAT_CLASS_WAYP.base();break;
		case 2:a.operation=FacilityOperation::RailDepot;a.direction=3;break;
		case 3:a.operation=FacilityOperation::RoadStop;a.direction=1;break;
		case 4:a.operation=FacilityOperation::RoadStop;a.stop_type=1;a.drive_through=true;break;
		case 5:a.operation=FacilityOperation::RoadStop;a.type=1;a.direction=1;a.drive_through=true;break;
		case 6:a.operation=FacilityOperation::RoadWaypoint;a.spec_class=ROADSTOP_CLASS_WAYP.base();break;
		case 7:a.operation=FacilityOperation::RoadDepot;break;
		case 8:a.operation=FacilityOperation::RoadDepot;a.type=1;a.direction=3;break;
		case 9:a.operation=FacilityOperation::ShipDepot;break;
		case 10:a.operation=FacilityOperation::ShipDepot;a.axis=1;break;
		case 11:a.operation=FacilityOperation::Dock;break;
		case 12:a.operation=FacilityOperation::Buoy;break;
		case 13:a.operation=FacilityOperation::Lock;break;
		case 14:a.operation=FacilityOperation::Airport;break;
	}
	TileIndex tile=INVALID_TILE;
	if(base==1 || base==6) {
		for(auto candidate:Map::Iterate())if(TileX(candidate)>8 && TileY(candidate)>8 && IsTileType(candidate,TileType::Clear) && IsTileFlat(candidate)) {
			const auto support=[&](DoCommandFlags flags){return base==1?Command<Commands::BuildRail>::Do(flags,candidate,RAILTYPE_RAIL,AxisToTrack(static_cast<Axis>(a.axis)),false):Command<Commands::BuildRoad>::Do(flags,candidate,a.axis?ROAD_Y:ROAD_X,ROADTYPE_ROAD,DisallowedRoadDirections{},TownID::Invalid());};
			if(support({}).Succeeded()){REQUIRE(support(DoCommandFlag::Execute).Succeeded());tile=candidate;break;}
		}
		REQUIRE(tile!=INVALID_TILE);a.start={TileX(tile),TileY(tile)};a.end=a.start;REQUIRE(FacilityReference(a,true).Succeeded());
	} else tile=LegalFacilitySite(a);
	if(kind>=15) {
		REQUIRE(FacilityReference(a,false).Succeeded());
		if(base==0){a.operation=FacilityOperation::RemoveRailStation;a.end={a.start.x+2,a.start.y+1};}
		else if(base==1)a.operation=FacilityOperation::RemoveRailWaypoint;
		else if(base==6)a.operation=FacilityOperation::RemoveRoadWaypoint;
		else if(base>=3 && base<=5)a.operation=FacilityOperation::RemoveRoadStop;
		else a.operation=FacilityOperation::Demolish;
	}
	return a;
}
}
TEST_CASE("W43-004 facility payload and owner admission precede native access") {
	FacilityIntent a;a.start={3,4};a.end=a.start;CHECK(ValidFacilityIntent(a));
	a.operation=static_cast<FacilityOperation>(255);CHECK_FALSE(ValidFacilityIntent(a));a.operation=FacilityOperation::RailStation;
	a.axis=2;CHECK_FALSE(ValidFacilityIntent(a));a.axis=0;a.type=64;CHECK_FALSE(ValidFacilityIntent(a));a.type=0;
	a.operation=FacilityOperation::RoadStop;a.direction=4;CHECK_FALSE(ValidFacilityIntent(a));a.direction=0;a.stop_type=2;CHECK_FALSE(ValidFacilityIntent(a));a.stop_type=0;a.type=63;CHECK_FALSE(ValidFacilityIntent(a));a.type=0;CHECK(ValidFacilityIntent(a));
	a.end.x++;CHECK_FALSE(ValidFacilityIntent(a));a.operation=FacilityOperation::RemoveRailStation;CHECK(ValidFacilityIntent(a));
	ConstructionCommands commands;ConstructionResult result;std::thread foreign([&]{result=commands.QueryConstruction({1,0,a});});foreign.join();CHECK(result.rejection==ConstructionRejection::WrongThread);
}
TEST_CASE("W43-004 facility native query errors and modifiers are readonly for all operations", "[.world3d-native]") {
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});UnInitWindowSystem();
	const auto before=InfoMapBytes();const auto money=company->money;const auto random=_random;const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;ConstructionCommands commands;
	for(unsigned op=0;op<16;++op)for(unsigned mode=0;mode<4;++mode) {
		FacilityIntent a;a.start={24+mode,26};a.end=a.start;a.operation=static_cast<FacilityOperation>(op);a.axis=mode%2;a.direction=mode;a.width=mode?2:0;a.height=mode?3:0;a.adjacent=mode&1;a.drive_through=mode&2;a.keep_rail=mode&1;a.remove_road=mode&2;a.stop_type=mode%2;a.station=mode&1?NEW_STATION.base():StationID::Invalid().base();if(a.operation==FacilityOperation::RailWaypoint)a.spec_class=STAT_CLASS_WAYP.base();if(a.operation==FacilityOperation::RoadWaypoint)a.spec_class=ROADSTOP_CLASS_WAYP.base();if(a.operation==FacilityOperation::Airport){a.type=mode?mode==3?255:8:0;a.layout=mode==2?255:0;}
		const auto expected=FacilityReference(a,true);const auto actual=commands.QueryConstruction({epoch,company->index.base(),a});CAPTURE(op,mode);SameFacilityCost(actual.cost,expected);CHECK(actual.disposition==(expected.Succeeded()?ConstructionDisposition::Estimated:ConstructionDisposition::Failed));CHECK(company->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
	}
	CHECK(InfoMapBytes()==before);
}
TEST_CASE("W43-004 independently reloaded native facility build removal and cost results match", "[.world3d-native]") {
	for(unsigned kind=0;kind<32;++kind) {
		FacilityIntent action;CommandCost expected;std::vector<uint64_t> expected_map;Money expected_money{};Randomizer expected_random{};
		{FacilityEnvironment fixture;action=PrepareFacility(kind);expected=FacilityReference(action,false);CAPTURE(kind,expected.GetErrorMessage());REQUIRE(expected.Succeeded());expected_map=InfoMapBytes();expected_money=fixture.company->money;expected_random=_random;}
		{FacilityEnvironment fixture;CAPTURE(kind);REQUIRE(PrepareFacility(kind)==action);const auto before=InfoMapBytes();const auto money=fixture.company->money;const auto random=_random;const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;ConstructionCommands commands;ConstructionIntent intent{epoch,fixture.company->index.base(),action};
			StationID touching=StationID::Invalid();if(kind>=30){for(auto point:{Picking::PickTile{action.start.x-1,action.start.y},{action.start.x+1,action.start.y},{action.start.x,action.start.y-1},{action.start.x,action.start.y+1}}){const auto tile=TileXY(point.x,point.y);if(IsRailStationTile(tile))touching=GetStationIndex(tile);}REQUIRE(touching!=StationID::Invalid());}
			SameFacilityCost(commands.QueryConstruction(intent).cost,FacilityReference(action,true));CHECK(InfoMapBytes()==before);CHECK(fixture.company->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
			const auto result=commands.CommitConstruction(intent);SameFacilityCost(result.cost,expected);CHECK(result.disposition==ConstructionDisposition::Executed);CHECK(InfoMapBytes()==expected_map);CHECK(fixture.company->money==expected_money);CHECK(_random.state[0]==expected_random.state[0]);CHECK(_random.state[1]==expected_random.state[1]);
			if(kind>=30)CHECK((GetStationIndex(TileXY(action.start.x,action.start.y))==touching)==(kind==30));
			auto stale=intent;++stale.epoch;CHECK(commands.CommitConstruction(stale).rejection==ConstructionRejection::StaleWorld);auto foreign=intent;foreign.company=COMPANY_SPECTATOR.base();CHECK(commands.CommitConstruction(foreign).rejection==ConstructionRejection::WrongCompany);auto outside=intent;std::get<FacilityIntent>(outside.action).start.x=Map::SizeX();CHECK(commands.QueryConstruction(outside).rejection==ConstructionRejection::InvalidArguments);CHECK(InfoMapBytes()==expected_map);
		}
	}
}
TEST_CASE("W43-004 all nine native base airport choices have positive readonly estimates", "[.world3d-native]") {
	FacilityEnvironment fixture;const auto sites=TestFixture::CreateNativeAirportSites();REQUIRE(sites.size()==9);ConstructionCommands commands;const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;
	AutoRestoreBackup noise(_settings_game.economy.station_noise_level,false);AutoRestoreBackup policy(_settings_game.difficulty.town_council_tolerance,static_cast<decltype(_settings_game.difficulty.town_council_tolerance)>(TOWN_COUNCIL_LENIENT));
	for(const auto &site:sites) {
		REQUIRE(Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute,site.tile).Succeeded());FacilityIntent a;a.start={TileX(site.tile),TileY(site.tile)};a.end=a.start;a.operation=FacilityOperation::Airport;a.type=site.type;a.station=NEW_STATION.base();a.adjacent=true;
		const auto before=InfoMapBytes();const auto money=fixture.company->money;const auto random=_random;CAPTURE(site.type);
		if(site.type==0){const auto denied=FacilityReference(a,true);CAPTURE(denied.GetErrorMessage().base());REQUIRE(denied.GetErrorMessage()==STR_ERROR_LOCAL_AUTHORITY_REFUSES_AIRPORT);SameFacilityCost(commands.QueryConstruction({epoch,fixture.company->index.base(),a}).cost,denied);}
		AutoRestoreBackup council(_settings_game.difficulty.town_council_tolerance,static_cast<decltype(_settings_game.difficulty.town_council_tolerance)>(TOWN_COUNCIL_PERMISSIVE));const auto expected=FacilityReference(a,true);CAPTURE(expected.GetErrorMessage().base());REQUIRE(expected.Succeeded());const auto actual=commands.QueryConstruction({epoch,fixture.company->index.base(),a});SameFacilityCost(actual.cost,expected);CHECK(actual.disposition==ConstructionDisposition::Estimated);CHECK(InfoMapBytes()==before);CHECK(fixture.company->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
	}
}
TEST_CASE("W43-004 explicit station joining modifiers and keep infrastructure remain native", "[.world3d-native]") {
	FacilityEnvironment fixture;auto station=PrepareFacility(0);REQUIRE(FacilityReference(station,false).Succeeded());const auto root=GetStationIndex(TileXY(station.start.x,station.start.y));
	ConstructionCommands commands;const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;const auto before=InfoMapBytes();const auto money=fixture.company->money;const auto random=_random;
	for(uint16_t join:{StationID::Invalid().base(),NEW_STATION.base(),root.base(),uint16_t{63999}})for(bool adjacent:{false,true})for(bool distant:{false,true}) {
		AutoRestoreBackup setting(_settings_game.station.distant_join_stations,distant);auto a=station;a.start.x+=3;a.end=a.start;a.station=join;a.adjacent=adjacent;CAPTURE(join,adjacent,distant);SameFacilityCost(commands.QueryConstruction({epoch,fixture.company->index.base(),a}).cost,FacilityReference(a,true));
	}
	for(bool keep:{false,true}){auto a=station;a.operation=FacilityOperation::RemoveRailStation;a.end={a.start.x+2,a.start.y+1};a.keep_rail=keep;SameFacilityCost(commands.QueryConstruction({epoch,fixture.company->index.base(),a}).cost,FacilityReference(a,true));}
	{AutoRestoreBackup actor(_current_company,COMPANY_SPECTATOR),local(_local_company,COMPANY_SPECTATOR);auto a=station;a.operation=FacilityOperation::RemoveRailStation;const auto expected=FacilityReference(a,true);REQUIRE(expected.Failed());SameFacilityCost(commands.QueryConstruction({epoch,COMPANY_SPECTATOR.base(),a}).cost,expected);}
	CHECK(InfoMapBytes()==before);CHECK(fixture.company->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
}
TEST_CASE("W43-004 network facility command is queued and applies exactly once", "[.world3d-native]") {
	FacilityEnvironment fixture;auto a=PrepareFacility(0);const auto before=InfoMapBytes();const auto money=fixture.company->money;const auto expected=FacilityReference(a,true);REQUIRE(expected.Succeeded());const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;
	AutoRestoreBackup network(_networking,true),server(_network_server,true);AutoRestoreBackup frame(_frame_counter),max_frame(_frame_counter_max);struct Queues{Queues(){NetworkFreeLocalCommandQueue();}~Queues(){NetworkFreeLocalCommandQueue();}}queues;
	ConstructionCommands commands;CHECK(commands.CommitConstruction({epoch,fixture.company->index.base(),a}).disposition==ConstructionDisposition::Queued);CHECK(InfoMapBytes()==before);CHECK(fixture.company->money==money);NetworkDistributeCommands();_frame_counter=_frame_counter_max+1;NetworkExecuteLocalCommandQueue();const auto applied=InfoMapBytes();CHECK(applied!=before);CHECK(IsRailStationTile(TileXY(a.start.x,a.start.y)));CHECK(fixture.company->money==money-expected.GetCost());NetworkExecuteLocalCommandQueue();CHECK(InfoMapBytes()==applied);CHECK(fixture.company->money==money-expected.GetCost());
}
