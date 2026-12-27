/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../world3d/coordinate.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/rail_tools.h"
#include "../world3d/frontend/construction_commands.h"
#include "world3d_v2_info_fixture.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../rail_cmd.h"
#include "../rail_map.h"
#include "../core/random_func.hpp"
#include "../tilehighlight_func.h"
#include "../viewport_func.h"
#include "../window_func.h"
#include "../network/network.h"
#include "../network/network_internal.h"
#include "../world3d/picking/ray_geometry.h"
#include "../world3d/math/camera_matrices.h"
#include <thread>
using namespace World3D;
using namespace World3D::Frontend;
namespace {
CommandCost RailReference(const RailIntent &a,bool estimate)
{
	const auto start=TileXY(a.start.x,a.start.y),end=TileXY(a.end.x,a.end.y);const auto track=static_cast<Track>(a.track);const auto type=static_cast<RailType>(a.type);
	switch(a.operation) {
		case RailOperation::BuildTile:return Command<Commands::BuildRail>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,type,track,a.auto_remove_signals});
		case RailOperation::Build:return Command<Commands::BuildRailLong>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,start,type,track,a.auto_remove_signals,a.fail_on_obstacle});
		case RailOperation::RemoveTile:return Command<Commands::RemoveRail>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,track});
		case RailOperation::Remove:return Command<Commands::RemoveRailLong>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,start,track});
		case RailOperation::Convert:return Command<Commands::ConvertRail>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,end,{end,start,type,a.diagonal});
		case RailOperation::Signal:return Command<Commands::BuildSignal>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,track,static_cast<SignalType>(a.signal_type),static_cast<SignalVariant>(a.signal_variant),a.convert_signal,a.skip_existing,a.control,static_cast<SignalType>(a.cycle_start),static_cast<SignalType>(a.cycle_stop),a.direction_cycles,a.signals_copy});
		case RailOperation::RemoveSignal:return Command<Commands::RemoveSignal>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,track});
		case RailOperation::SignalDrag:return Command<Commands::BuildSignalLong>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,end,track,static_cast<SignalType>(a.signal_type),static_cast<SignalVariant>(a.signal_variant),a.mode,a.autofill,a.minimise_gaps,a.signal_density});
		case RailOperation::RemoveSignalDrag:return Command<Commands::RemoveSignalLong>::Unsafe<CommandCallback>(StringID{0},nullptr,true,estimate,start,{start,end,track,a.autofill});
	}return CMD_ERROR;
}
void SameRailCost(CommandCost a,CommandCost b)
{
	CHECK(a.Succeeded()==b.Succeeded());CHECK(a.GetCost()==b.GetCost());CHECK(a.GetErrorMessage()==b.GetErrorMessage());CHECK(a.GetExtraErrorMessage()==b.GetExtraErrorMessage());
	CHECK(a.GetErrorOwner()==b.GetErrorOwner());CHECK(a.GetExpensesType()==b.GetExpensesType());CHECK(a.GetEncodedMessage()==b.GetEncodedMessage());
}
TileIndex RailSite()
{
	for(TileIndex tile:Map::Iterate())if(TileX(tile)>4 && TileY(tile)>4 && TileX(tile)+4<Map::SizeX() && TileY(tile)+4<Map::SizeY()) {
		RailIntent a;a.start={TileX(tile),TileY(tile)};a.end={a.start.x+3,a.start.y};a.operation=RailOperation::Build;
		if(IsTileType(tile,TileType::Clear) && GetTileSlope(tile)==SLOPE_FLAT && RailReference(a,true).Succeeded())return tile;
	}
	return INVALID_TILE;
}
RailIntent RailAt(TileIndex tile,RailOperation op)
{
	RailIntent a;a.operation=op;a.start={TileX(tile),TileY(tile)};a.end={a.start.x+3,a.start.y};
	if(op==RailOperation::BuildTile || op==RailOperation::RemoveTile || op==RailOperation::Signal || op==RailOperation::RemoveSignal)a.end=a.start;
	return a;
}
}
TEST_CASE("W42-002 malformed rail payload is rejected before native access")
{
	RailIntent a;a.start={3,4};a.end=a.start;CHECK(ValidRailIntent(a));
	a.type=64;CHECK_FALSE(ValidRailIntent(a));a.type=63;CHECK(ValidRailIntent(a));a.type=0;
	a.track=6;CHECK_FALSE(ValidRailIntent(a));a.track=5;CHECK(ValidRailIntent(a));a.track=0;
	a.operation=static_cast<RailOperation>(255);CHECK_FALSE(ValidRailIntent(a));a.operation=RailOperation::Signal;
	a.signal_type=6;CHECK_FALSE(ValidRailIntent(a));a.signal_type=5;a.signal_variant=2;CHECK_FALSE(ValidRailIntent(a));a.signal_variant=1;CHECK(ValidRailIntent(a));
	ConstructionCommands commands;ConstructionResult denied;std::thread foreign([&]{denied=commands.QueryConstruction({1,0,a});});foreign.join();CHECK(denied.rejection==ConstructionRejection::WrongThread);
}
TEST_CASE("W42-002 four yaw dense subtile samples use original autorail snapping and readonly costs", "[.world3d-native]")
{
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();
	AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});
	AutoRestoreBackup tips(_settings_client.gui.measure_tooltip,false);AutoRestoreBackup highlight(_thd);UnInitWindowSystem();
	const auto tile=RailSite();REQUIRE(tile!=INVALID_TILE);const float x=TileX(tile),z=TileY(tile),h=TileHeight(tile)*World3D::Coordinate::HEIGHT_SCALE;
	const auto before=InfoMapBytes();const auto money=company->money;const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;const auto random=_random;ConstructionCommands commands;
	std::array<unsigned,6> covered{};
	for(float yaw:{0,90,180,270})for(unsigned sx=0;sx<16;++sx) {
		for(unsigned sz=0;sz<16;++sz) {
			CameraState camera;camera.target={x+(sx+.5f)/16,h,z+(sz+.5f)/16};camera.yaw=yaw;camera.distance=16;
			const auto matrices=BuildCameraMatrices(camera,{{{0,0,0},{float(Map::SizeX()),64,float(Map::SizeY())}},801.f/601});REQUIRE(matrices);
			const auto ray=ScreenPointToRay(*matrices,801,601,400,300);REQUIRE(ray);
			auto hit=Picking::RayTriangle(*ray,{x,h,z},{x,h,z+1},{x+1,h,z+1});if(!hit)hit=Picking::RayTriangle(*ray,{x,h,z},{x+1,h,z+1},{x+1,h,z});REQUIRE(hit);
			const Point point{int(std::floor(hit->point.x*16)),int(std::floor(hit->point.z*16))};CHECK(point==Point{int(x*16+sx),int(z*16+sz)});
			_thd.selstart=point;VpSelectTilesWithMethod(point.x,point.y,VPM_RAILDIRS);
			RailIntent a=RailAt(tile,RailOperation::BuildTile);a.track=uint8_t(_thd.next_drawstyle&HT_DIR_MASK);a.type=sx%4;REQUIRE(a.track<6);++covered[a.track];
			const auto expected=RailReference(a,true);const auto actual=commands.QueryConstruction({epoch,company->index.base(),a});
			SameRailCost(actual.cost,expected);CHECK(actual.disposition==(expected.Succeeded()?ConstructionDisposition::Estimated:ConstructionDisposition::Failed));
			CHECK(company->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
		}
		CHECK(InfoMapBytes()==before);
	}
	for(auto n:covered)CHECK(n>0);
}
TEST_CASE("W42-002 rail drag conversion and signal modifiers retain exact native errors without mutation", "[.world3d-native]")
{
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();
	AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});AutoRestoreBackup highlight(_thd);AutoRestoreBackup tips(_settings_client.gui.measure_tooltip,false);UnInitWindowSystem();
	const auto tile=RailSite();REQUIRE(tile!=INVALID_TILE);const auto before=InfoMapBytes();const auto money=company->money;const auto random=_random;const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;ConstructionCommands commands;
	for(const auto method:{VPM_RAILDIRS,VPM_RAILDIRS|VPM_FIX_X,VPM_RAILDIRS|VPM_FIX_Y,VPM_RAILDIRS|VPM_FIX_HORIZONTAL,VPM_RAILDIRS|VPM_FIX_VERTICAL})for(int dx:{-3,0,3})for(int dy:{-3,0,3}) {
		_thd.selstart={int(TileX(tile)*16),int(TileY(tile)*16)};VpSelectTilesWithMethod(_thd.selstart.x+dx*16+3,_thd.selstart.y+dy*16+12,method);
		RailIntent a;a.operation=RailOperation::Build;a.start={TileX(tile),TileY(tile)};a.end={uint32_t(_thd.selend.x/16),uint32_t(_thd.selend.y/16)};a.track=uint8_t(_thd.next_drawstyle&HT_DIR_MASK);
		SameRailCost(commands.QueryConstruction({epoch,company->index.base(),a}).cost,RailReference(a,true));CHECK(InfoMapBytes()==before);
	}
	for(unsigned operation=0;operation<9;++operation)for(uint8_t track=0;track<6;++track)for(bool modifier:{false,true}) {
		RailIntent a=RailAt(tile,static_cast<RailOperation>(operation));a.track=track;a.type=modifier?1:0;a.control=modifier;a.diagonal=modifier;a.auto_remove_signals=modifier;a.fail_on_obstacle=modifier;
		a.signal_type=track;a.signal_variant=modifier;a.cycle_start=modifier?4:0;a.cycle_stop=modifier?5:3;a.direction_cycles=modifier?2:0;a.signals_copy=modifier?15:0;a.convert_signal=modifier;a.skip_existing=modifier;a.mode=modifier;a.autofill=modifier;a.minimise_gaps=modifier;a.signal_density=modifier?20:1;
		if(modifier)std::swap(a.start,a.end);
		const auto expected=RailReference(a,true);const auto actual=commands.QueryConstruction({epoch,company->index.base(),a});CAPTURE(operation,track,modifier);SameRailCost(actual.cost,expected);
		CHECK(actual.disposition==(expected.Succeeded()?ConstructionDisposition::Estimated:ConstructionDisposition::Failed));CHECK(InfoMapBytes()==before);CHECK(company->money==money);CHECK(_random.state[0]==random.state[0]);CHECK(_random.state[1]==random.state[1]);
	}
	// Invalid density/cycle are original command errors, not invented frontend policy.
	for(unsigned kind=0;kind<3;++kind){auto a=RailAt(tile,RailOperation::SignalDrag);a.signal_density=kind==0?0:kind==1?21:2;if(kind==2){a.operation=RailOperation::Signal;a.cycle_start=5;a.cycle_stop=0;}SameRailCost(commands.QueryConstruction({epoch,company->index.base(),a}).cost,RailReference(a,true));CHECK(InfoMapBytes()==before);}
	{AutoRestoreBackup actor(_current_company,COMPANY_SPECTATOR),spectator(_local_company,COMPANY_SPECTATOR);const auto a=RailAt(tile,RailOperation::BuildTile);const auto expected=RailReference(a,true);REQUIRE(expected.Failed());SameRailCost(commands.QueryConstruction({epoch,COMPANY_SPECTATOR.base(),a}).cost,expected);CHECK(InfoMapBytes()==before);}
	REQUIRE(RailReference(RailAt(tile,RailOperation::Build),false).Succeeded());
	for(bool existing:{false,true}) {
		if(existing)REQUIRE(RailReference(RailAt(tile,RailOperation::Signal),false).Succeeded());
		const auto rail_map=InfoMapBytes();const auto rail_money=company->money;const auto rail_random=_random;
		for(uint8_t type=0;type<6;++type)for(uint8_t variant=0;variant<2;++variant)for(unsigned flags=0;flags<8;++flags){auto a=RailAt(tile,RailOperation::Signal);a.signal_type=type;a.signal_variant=variant;a.control=flags&1;a.convert_signal=flags&2;a.skip_existing=flags&4;a.direction_cycles=flags%3;
			SameRailCost(commands.QueryConstruction({epoch,company->index.base(),a}).cost,RailReference(a,true));CHECK(InfoMapBytes()==rail_map);CHECK(company->money==rail_money);CHECK(_random.state[0]==rail_random.state[0]);CHECK(_random.state[1]==rail_random.state[1]);}
	}
}
TEST_CASE("W42-002 independently reloaded rail and signal commits match original map money and RNG", "[.world3d-native]")
{
	for(unsigned kind=0;kind<29;++kind) {
		RailIntent action;CommandCost expected;std::vector<uint64_t> expected_map;Money expected_money{};Randomizer expected_random{};
		const auto prepare=[&]{const auto tile=RailSite();REQUIRE(tile!=INVALID_TILE);auto a=RailAt(tile,kind<9?static_cast<RailOperation>(kind):RailOperation::Signal);
			if(kind>=9 && kind<21){a.signal_type=(kind-9)%6;a.signal_variant=(kind-9)/6;}
			if(kind>=21){a.operation=kind>=26?RailOperation::SignalDrag:RailOperation::Signal;if(kind>=26)a.end={a.start.x+3,a.start.y};a.control=kind==21;a.signals_copy=kind==22?12:0;a.direction_cycles=kind==23?1:0;a.skip_existing=kind==24;a.convert_signal=kind==25;a.signal_type=kind==25?4:0;a.autofill=kind==26;a.mode=kind==27;a.minimise_gaps=kind==28;a.signal_density=3;}
			if(a.operation!=RailOperation::BuildTile && a.operation!=RailOperation::Build){auto foundation=RailAt(tile,RailOperation::Build);REQUIRE(RailReference(foundation,false).Succeeded());}
			if(a.operation==RailOperation::RemoveSignal || a.operation==RailOperation::RemoveSignalDrag){auto signals=RailAt(tile,RailOperation::SignalDrag);REQUIRE(RailReference(signals,false).Succeeded());}
			if(kind>=23 && kind<=25){auto signals=RailAt(tile,RailOperation::Signal);REQUIRE(RailReference(signals,false).Succeeded());}
			if(a.operation==RailOperation::Convert)a.type=1;return a;};
		{InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});AutoRestoreBackup available(company->avail_railtypes,RailTypes{RAILTYPE_RAIL,RAILTYPE_ELECTRIC,RAILTYPE_MONO,RAILTYPE_MAGLEV});UnInitWindowSystem();
			action=prepare();expected=RailReference(action,false);CAPTURE(kind,expected.GetErrorMessage());REQUIRE(expected.Succeeded());expected_map=InfoMapBytes();expected_money=company->money;expected_random=_random;}
		{InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});AutoRestoreBackup available(company->avail_railtypes,RailTypes{RAILTYPE_RAIL,RAILTYPE_ELECTRIC,RAILTYPE_MONO,RAILTYPE_MAGLEV});UnInitWindowSystem();
			CAPTURE(kind);CHECK(prepare()==action);const auto before=InfoMapBytes();const auto money=company->money;const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;ConstructionCommands commands;ConstructionIntent intent{epoch,company->index.base(),action};
			SameRailCost(commands.QueryConstruction(intent).cost,RailReference(action,true));CHECK(InfoMapBytes()==before);CHECK(company->money==money);
			const auto result=commands.CommitConstruction(intent);SameRailCost(result.cost,expected);CHECK(result.disposition==ConstructionDisposition::Executed);CHECK(InfoMapBytes()==expected_map);CHECK(company->money==expected_money);CHECK(_random.state[0]==expected_random.state[0]);CHECK(_random.state[1]==expected_random.state[1]);
			auto stale=intent;++stale.epoch;CHECK(commands.CommitConstruction(stale).rejection==ConstructionRejection::StaleWorld);auto foreign=intent;foreign.company=COMPANY_SPECTATOR.base();CHECK(commands.CommitConstruction(foreign).rejection==ConstructionRejection::WrongCompany);CHECK(InfoMapBytes()==expected_map);
		}
	}
}
TEST_CASE("W42-002 network rail command is queued and applies once", "[.world3d-native]")
{
	InfoFixture fixture;REQUIRE(Company::GetNumItems());auto *company=*Company::Iterate().begin();AutoRestoreBackup current(_current_company,company->index),local(_local_company,company->index);AutoRestoreBackup pause(_pause_mode,PauseModes{});UnInitWindowSystem();
	const auto tile=RailSite();REQUIRE(tile!=INVALID_TILE);const auto a=RailAt(tile,RailOperation::BuildTile);const auto before=InfoMapBytes();const auto money=company->money;const auto expected=RailReference(a,true);REQUIRE(expected.Succeeded());
	const auto epoch=Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,0).generation;AutoRestoreBackup network(_networking,true),server(_network_server,true);AutoRestoreBackup frame(_frame_counter),max_frame(_frame_counter_max);struct Queues{Queues(){NetworkFreeLocalCommandQueue();}~Queues(){NetworkFreeLocalCommandQueue();}}queues;
	ConstructionCommands commands;CHECK(commands.CommitConstruction({epoch,company->index.base(),a}).disposition==ConstructionDisposition::Queued);CHECK(InfoMapBytes()==before);CHECK(company->money==money);
	NetworkDistributeCommands();_frame_counter=_frame_counter_max+1;NetworkExecuteLocalCommandQueue();const auto applied=InfoMapBytes();CHECK(applied!=before);REQUIRE(IsPlainRailTile(tile));CHECK(GetTrackBits(tile)==Track::X);CHECK(company->money==money-expected.GetCost());NetworkExecuteLocalCommandQueue();CHECK(InfoMapBytes()==applied);CHECK(company->money==money-expected.GetCost());
}
