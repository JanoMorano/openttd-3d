/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/vs1_preview.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../command_func.h"
#include "../landscape_cmd.h"
#include "../company_func.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../timer/timer_game_calendar.h"
#include "../timer/timer_game_economy.h"
#include "../core/backup_type.hpp"
#include "../safeguards.h"
using namespace World3D::Landscape;
TEST_CASE("W09-032 only explicit local townless VS1 load enters read only preview")
{
	const VS1PreviewMap valid{512,512,202512,0,true,true,true,false};
	VS1PreviewState state; CHECK_FALSE(state.Enter(valid)); state.Request(); REQUIRE(state.Enter(valid)); CHECK(state.Active());
	for (int field=0;field<8;++field) {
		auto bad=valid;
		switch (field) { case 0:bad.width=64;break;case 1:bad.height=1024;break;case 2:bad.seed=0;break;case 3:bad.towns=1;break;case 4:bad.normal=false;break;case 5:bad.voxel=false;break;case 6:bad.temperate=false;break;case 7:bad.networked=true;break; }
		CHECK_FALSE(state.Enter(bad)); CHECK_FALSE(state.Active()); REQUIRE(state.Enter(valid));
	}
	state.Leave(); CHECK_FALSE(state.Active()); REQUIRE(state.Enter(valid));
}
struct PreviewCommandBoundary : CommandHelperBase {
	static bool Refuses(Commands command) { return std::get<0>(InternalPostBefore(command,GetCommandFlags(command),TileXY(10,10),StringID{},false)); }
};
TEST_CASE("W09-032 production command gate and frozen ticks preserve source and publication")
{
	AutoRestoreBackup preview(vs1_preview); AutoRestoreBackup mode(_game_mode,GameMode::Normal);
	AutoRestoreBackup local(_local_company,CompanyID{0}); AutoRestoreBackup current(_current_company,CompanyID{0}); AutoRestoreBackup pause(_pause_mode,PauseModes{});
	Map::Allocate(512,512);
	for (auto tile:Map::Iterate()) { if (IsInnerTile(tile)) MakeClear(tile,ClearGround::Grass,3); else MakeVoid(tile); SetTileHeight(tile,0); }
	vs1_preview.Request(); REQUIRE(vs1_preview.Enter({512,512,202512,0,true,true,true,false}));
	REQUIRE(PreviewCommandBoundary::Refuses(Commands::LandscapeClear));
	CHECK(PreviewCommandBoundary::Refuses(Commands::BuildVehicle));
	CHECK(PreviewCommandBoundary::Refuses(Commands::ChangeBankBalance));
	CHECK_FALSE(PreviewCommandBoundary::Refuses(Commands::Pause));
	CHECK_FALSE(Command<Commands::LandscapeClear>::Post(TileXY(10,10)));
	const auto calendar=TimerGameCalendar::date; const auto economy=TimerGameEconomy::date;
	for (int i=0;i<100;++i) StateGameLoop();
	CHECK(TimerGameCalendar::date==calendar); CHECK(TimerGameEconomy::date==economy);
	for (auto tile:Map::Iterate()) CHECK(TileHeight(tile)==0);
	const auto snapshot=World3D::Snapshot::LatestTickSnapshot(); REQUIRE(snapshot); CHECK(snapshot->width==512); CHECK(snapshot->height==512);
	vs1_preview.Leave(); CHECK_FALSE(PreviewCommandBoundary::Refuses(Commands::LandscapeClear));
	World3D::Snapshot::StopTickSnapshotSource();
}
