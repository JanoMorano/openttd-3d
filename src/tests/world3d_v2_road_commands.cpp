/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../world3d/coordinate.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/road_tools.h"
#include "../world3d/frontend/construction_commands.h"
#include "world3d_v2_info_fixture.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../road_cmd.h"
#include "../road_map.h"
#include "../core/random_func.hpp"
#include "../window_func.h"
#include "../network/network.h"
#include "../network/network_internal.h"
#include "../world3d/picking/ray_geometry.h"
#include "../world3d/math/camera_matrices.h"
#include <thread>
using namespace World3D;
using namespace World3D::Frontend;
namespace {
ConstructionResult RoadReference(const RoadIntent &a,bool estimate)
{
	const auto start=TileXY(a.start.x,a.start.y),end=TileXY(a.end.x,a.end.y);ConstructionResult out;
	switch(a.operation) {
		case RoadOperation::BuildTile: out.cost=Command<Commands::BuildRoad>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,static_cast<RoadBits>(a.bits),static_cast<RoadType>(a.type),static_cast<DisallowedRoadDirections>(a.directions),TownID::Invalid()});break;
		case RoadOperation::Build: out.cost=Command<Commands::BuildRoadLong>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,start,static_cast<RoadType>(a.type),static_cast<Axis>(a.axis),static_cast<DisallowedRoadDirections>(a.directions),a.start_half,a.end_half,false});break;
		case RoadOperation::Remove: {
			const auto r=Command<Commands::RemoveRoadLong>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,start,static_cast<RoadType>(a.type),static_cast<Axis>(a.axis),a.start_half,a.end_half});
			out.cost=std::get<0>(r);out.additional_cash=std::get<1>(r);break;
		}
		case RoadOperation::Convert: out.cost=Command<Commands::ConvertRoad>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,start,static_cast<RoadType>(a.type),a.diagonal});break;
	}
	return out;
}
RoadIntent RoadAt(TileIndex tile,RoadOperation kind,uint8_t type=0)
{
	RoadIntent a;a.start={TileX(tile),TileY(tile)};a.end={a.start.x+2,a.start.y};a.operation=kind;a.type=type;a.end_half=true;a.bits=15;
	if(kind==RoadOperation::BuildTile)a.end=a.start;
	return a;
}
void SameRoadResult(ConstructionResult actual,ConstructionResult reference)
{
	CHECK(actual.cost.Succeeded()==reference.cost.Succeeded());CHECK(actual.cost.GetCost()==reference.cost.GetCost());
	CHECK(actual.cost.GetErrorMessage()==reference.cost.GetErrorMessage());CHECK(actual.cost.GetExtraErrorMessage()==reference.cost.GetExtraErrorMessage());
	CHECK(actual.cost.GetErrorOwner()==reference.cost.GetErrorOwner());CHECK(actual.cost.GetExpensesType()==reference.cost.GetExpensesType());
	CHECK(actual.cost.GetEncodedMessage()==reference.cost.GetEncodedMessage());CHECK(actual.additional_cash==reference.additional_cash);
}
}
TEST_CASE("W41-003 road arguments reject malformed payloads without native access")
{
	RoadIntent a;a.start={3,4};a.end={5,4};CHECK(ValidRoadIntent(a));
	a.type=63;CHECK_FALSE(ValidRoadIntent(a));a.type=0;
	a.axis=2;CHECK_FALSE(ValidRoadIntent(a));a.axis=0;
	a.directions=4;CHECK_FALSE(ValidRoadIntent(a));a.directions=0;
	a.operation=RoadOperation::BuildTile;a.end=a.start;a.bits=0;CHECK_FALSE(ValidRoadIntent(a));a.bits=15;CHECK(ValidRoadIntent(a));
	ConstructionCommands commands;ConstructionResult result;
	std::thread foreign([&]{result=commands.QueryConstruction({1,0,a});});foreign.join();
	CHECK(result.rejection==ConstructionRejection::WrongThread);
}

TEST_CASE("W41-003 original road queries retain cost errors state halves and four yaw coordinates", "[.world3d-native]")
{
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();
	AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});
	UnInitWindowSystem();ConstructionCommands commands;const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;
	TileIndex target=INVALID_TILE;
	for(TileIndex t:Map::Iterate())if(IsValidTile(t) && IsTileType(t,TileType::Clear) && TileX(t)>4 && TileY(t)>4 && TileX(t)+3<Map::SizeX() && TileY(t)+3<Map::SizeY() && GetTileSlope(t)==SLOPE_FLAT) {target=t;break;}
	REQUIRE(target!=INVALID_TILE);const auto before=InfoMapBytes();const auto money=company->money;const auto random=_random;
	for(float yaw:{0,90,180,270}) {
		const float x=TileX(target),z=TileY(target),h=TileHeight(target)*World3D::Coordinate::HEIGHT_SCALE;
		CameraState camera;camera.target={x+.25f,h,z+.375f};camera.yaw=yaw;camera.distance=16;
		const auto matrices=BuildCameraMatrices(camera,{{{0,0,0},{float(Map::SizeX()),64,float(Map::SizeY())}},801.f/601});REQUIRE(matrices);
		const auto ray=ScreenPointToRay(*matrices,801,601,400,300);REQUIRE(ray);
		const auto hit=Picking::RayTriangle(*ray,{x,h,z},{x,h,z+1},{x+1,h,z+1});REQUIRE(hit);
		CHECK(uint32_t(std::floor(hit->point.x))==TileX(target));CHECK(uint32_t(std::floor(hit->point.z))==TileY(target));
		for(uint8_t type:{0,1})for(const auto op:{RoadOperation::BuildTile,RoadOperation::Build,RoadOperation::Remove,RoadOperation::Convert})for(bool half:{false,true}) {
			auto action=RoadAt(target,op,type);action.start={uint32_t(std::floor(hit->point.x)),uint32_t(std::floor(hit->point.z))};action.start_half=half;action.end_half=!half;action.diagonal=half;
			if(half && op!=RoadOperation::BuildTile && op!=RoadOperation::Convert) {action.axis=1;action.end={action.start.x,action.start.y+2};std::swap(action.start,action.end);}
			if(op==RoadOperation::BuildTile)action.directions=2;
			if(op==RoadOperation::Build && half)action.directions=2;
			const auto expected=RoadReference(action,true),actual=commands.QueryConstruction({epoch,company->index.base(),action});
			CHECK(actual.disposition==(expected.cost.Succeeded()?ConstructionDisposition::Estimated:ConstructionDisposition::Failed));SameRoadResult(actual,expected);
			CHECK(InfoMapBytes()==before);CHECK(company->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
		}
	}
	{
		AutoRestoreBackup actor(_current_company,COMPANY_SPECTATOR),spectator(_local_company,COMPANY_SPECTATOR);
		const auto action=RoadAt(target,RoadOperation::BuildTile);const auto expected=RoadReference(action,true);REQUIRE(expected.cost.Failed());
		const auto actual=commands.QueryConstruction({epoch,COMPANY_SPECTATOR.base(),action});SameRoadResult(actual,expected);
		CHECK(actual.disposition==ConstructionDisposition::Failed);CHECK(InfoMapBytes()==before);
	}
	for([[maybe_unused]]auto *window:Window::Iterate())FAIL("road query opened an original window");
}

TEST_CASE("W41-003 commits match independently reloaded native junction drag one-way removal tram and conversion", "[.world3d-native]")
{
	for(unsigned kind=0;kind<7;++kind) {
		CAPTURE(kind);RoadIntent action;ConstructionResult expected;std::vector<uint64_t> expected_map;Money expected_money{};Randomizer expected_random{};
		const auto prepare=[&]() {
			TileIndex target=INVALID_TILE;
			for(TileIndex t:Map::Iterate())if(IsValidTile(t) && IsTileType(t,TileType::Clear) && TileX(t)>4 && TileY(t)>4 && TileX(t)+3<Map::SizeX() && TileY(t)+3<Map::SizeY()) {
				auto scout=RoadAt(t,RoadOperation::Build,kind==4?1:0);
				if(kind==6){scout.axis=1;scout.end={scout.start.x,scout.start.y+2};scout.directions=2;std::swap(scout.start,scout.end);}
				if(RoadReference(scout,true).cost.Succeeded()) {target=t;break;}
			}
			REQUIRE(target!=INVALID_TILE);
			auto a=RoadAt(target,kind==0 || kind==2?RoadOperation::BuildTile:kind==3?RoadOperation::Remove:kind==5?RoadOperation::Convert:RoadOperation::Build,kind==4?1:0);
			if(kind==2 || kind==3 || kind==5)REQUIRE(RoadReference(RoadAt(target,RoadOperation::Build),false).cost.Succeeded());
			if(kind==2) {a.bits=10;a.directions=2;}
			if(kind==6){a.axis=1;a.end={a.start.x,a.start.y+2};a.directions=2;std::swap(a.start,a.end);}
			return a;
		};
		{
			InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();
			AutoRestoreBackup mode(_game_mode,kind==4?GameMode::Editor:GameMode::Normal);
			AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});UnInitWindowSystem();
			action=prepare();expected=RoadReference(action,false);expected_map=InfoMapBytes();expected_money=company->money;expected_random=_random;
		}
		{
			InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();
			AutoRestoreBackup mode(_game_mode,kind==4?GameMode::Editor:GameMode::Normal);
			AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});UnInitWindowSystem();
			CHECK(prepare()==action);const auto before=InfoMapBytes();const auto money=company->money;
			const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;ConstructionCommands commands;
			const ConstructionIntent intent{epoch,company->index.base(),action};
			const auto reference=RoadReference(action,true);SameRoadResult(commands.QueryConstruction(intent),reference);SameRoadResult(commands.QueryConstruction(intent),reference);
			CHECK(InfoMapBytes()==before);CHECK(company->money==money);
			const auto actual=commands.CommitConstruction(intent);SameRoadResult(actual,expected);
			CHECK(actual.disposition==(expected.cost.Succeeded()?ConstructionDisposition::Executed:ConstructionDisposition::Failed));
			CHECK(InfoMapBytes()==expected_map);CHECK(company->money==expected_money);
			CHECK(_random.state[0]==expected_random.state[0]);CHECK(_random.state[1]==expected_random.state[1]);
			auto stale=intent;++stale.epoch;CHECK(commands.CommitConstruction(stale).rejection==ConstructionRejection::StaleWorld);
			auto foreign=intent;foreign.company=COMPANY_SPECTATOR.base();CHECK(commands.CommitConstruction(foreign).rejection==ConstructionRejection::WrongCompany);
			CHECK(InfoMapBytes()==expected_map);
		}
	}
}

TEST_CASE("W41-003 network road command remains queued and executes exactly once", "[.world3d-native]")
{
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();
	AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});UnInitWindowSystem();
	RoadIntent action;bool found=false;
	for(TileIndex tile:Map::Iterate())if(IsValidTile(tile) && IsTileType(tile,TileType::Clear)) {
		action=RoadAt(tile,RoadOperation::BuildTile);if(RoadReference(action,true).cost.Succeeded()){found=true;break;}
	}
	REQUIRE(found);const auto expected=RoadReference(action,true);const auto before=InfoMapBytes();
	const auto money=company->money;const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;
	AutoRestoreBackup networking(_networking,true),server(_network_server,true);AutoRestoreBackup frame(_frame_counter),max_frame(_frame_counter_max);
	struct Queues {Queues(){NetworkFreeLocalCommandQueue();}~Queues(){NetworkFreeLocalCommandQueue();}} queues;
	ConstructionCommands commands;const auto queued=commands.CommitConstruction({epoch,company->index.base(),action});
	CHECK(queued.disposition==ConstructionDisposition::Queued);CHECK(InfoMapBytes()==before);CHECK(company->money==money);
	NetworkDistributeCommands();_frame_counter=_frame_counter_max+1;NetworkExecuteLocalCommandQueue();
	const auto applied=InfoMapBytes();CHECK(applied!=before);CHECK(company->money==money-expected.cost.GetCost());
	const auto tile=TileXY(action.end.x,action.end.y);REQUIRE(IsNormalRoadTile(tile));CHECK(GetRoadBits(tile,RoadTramType::Road).base()==15);
	NetworkExecuteLocalCommandQueue();CHECK(InfoMapBytes()==applied);CHECK(company->money==money-expected.cost.GetCost());
}
