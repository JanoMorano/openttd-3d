/* OpenTTD-3D, GNU GPL version 2. Native command fixtures, no physical input. */
#ifndef WORLD3D_V2_WATER_AIR_SITES_H
#define WORLD3D_V2_WATER_AIR_SITES_H
#include "../openttd.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../command_func.h"
#include "../core/backup_type.hpp"
#include "../landscape_cmd.h"
#include "../terraform_cmd.h"
#include "../station_cmd.h"
#include "../station_map.h"
#include "../newgrf_airport.h"
#include "../settings_type.h"
#include "../town.h"
#include "table/strings.h"
#include "../water_cmd.h"
#include "../waypoint_cmd.h"
#include "../industry_cmd.h"
#include "../industry_map.h"
#include "../tile_cmd.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include <stdexcept>
#include <vector>
#include <map>
namespace World3D::TestFixture {
struct NativeAirportSite {TileIndex tile;uint8_t type;RenderObjectKey key;};
/** Build all nine original choices under explicitly scoped native test settings. */
inline std::vector<NativeAirportSite> CreateNativeAirportSites() {
	const auto need=[](bool okay,const char *message){if(!okay)throw std::runtime_error(message);};
	need(Map::SizeX()==512 && Map::SizeY()==512 && Company::IsValidID(_current_company),"airport fixture needs owned512map");
	AutoRestoreBackup funds(Company::Get(_current_company)->money,Money{1'000'000'000});
	{
		AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup actor(_current_company,CompanyID{OWNER_NONE});
		const auto clear=ExtractCommandCost(Command<Commands::ClearArea>::Do(DoCommandFlag::Execute,TileXY(159,143),TileXY(80,80),false));need(clear.Succeeded(),"airport fixture clear failed");
		const auto level=ExtractCommandCost(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute,TileXY(159,143),TileXY(80,80),false,LevelMode::Level));need(level.Succeeded() || level.GetErrorMessage()==STR_ERROR_ALREADY_LEVELLED,"airport fixture level failed");
	}
	AutoRestoreBackup year(TimerGameCalendar::year,TimerGameCalendar::Year{2020});AutoRestoreBackup expire(_settings_game.station.never_expire_airports,true);AutoRestoreBackup noise(_settings_game.economy.station_noise_level,false);
	AutoRestoreBackup spread(_settings_game.station.station_spread,decltype(_settings_game.station.station_spread){64});AutoRestoreBackup council(_settings_game.difficulty.town_council_tolerance,static_cast<decltype(_settings_game.difficulty.town_council_tolerance)>(TOWN_COUNCIL_PERMISSIVE));
	std::vector<NativeAirportSite> sites;
	for(uint8_t type=0;type<9;++type) {
		const auto *spec=AirportSpec::Get(type);TileIndex selected=INVALID_TILE;std::map<uint32_t,unsigned> errors;
		for(unsigned y=80;y+spec->size_y<=144 && selected==INVALID_TILE;++y)for(unsigned x=80;x+spec->size_x<=160;++x) {
			if(std::ranges::any_of(sites,[&](const auto &s){const auto *other=AirportSpec::Get(s.type);return x<TileX(s.tile)+other->size_x+2 && x+spec->size_x+2>TileX(s.tile) && y<TileY(s.tile)+other->size_y+2 && y+spec->size_y+2>TileY(s.tile);}))continue;
			const auto tile=TileXY(x,y);const auto query=Command<Commands::BuildAirport>::Do({},tile,type,0,NEW_STATION,true);if(query.Succeeded()){selected=tile;break;}++errors[query.GetErrorMessage().base()];
		}
		if(selected==INVALID_TILE){unsigned flat=0;for(unsigned y=80;y<144;++y)for(unsigned x=80;x<160;++x)flat+=IsTileFlat(TileXY(x,y));std::string why="airport fixture no command-valid site type"+std::to_string(type)+" available="+std::to_string(spec->IsAvailable())+" flat="+std::to_string(flat)+" spread="+std::to_string(_settings_game.station.station_spread)+" noise="+std::to_string(_settings_game.economy.station_noise_level)+" council="+std::to_string(_settings_game.difficulty.town_council_tolerance);for(const auto &[id,count]:errors)why+=" error"+std::to_string(id)+"="+std::to_string(count);throw std::runtime_error(why);}
		need(Command<Commands::BuildAirport>::Do(DoCommandFlag::Execute,selected,type,0,NEW_STATION,true).Succeeded(),"airport fixture query/execute mismatch");sites.push_back({selected,type,Snapshot::CurrentSourceKey(RenderObjectCategory::Station,GetStationIndex(selected).base())});
	}
	return sites;
}
struct NativeWaterSite {TileIndex tile;RenderObjectKey key;std::string name;};
/** One real native example per water family; all directions are covered by NI. */
inline std::vector<NativeWaterSite> CreateNativeWaterSites() {
	if(Map::SizeX()!=512 || Map::SizeY()!=512 || !Company::IsValidID(_current_company))throw std::runtime_error("water fixture needs owned512map");
	AutoRestoreBackup funds(Company::Get(_current_company)->money,Money{1'000'000'000});std::vector<TileIndex> used;
	const auto place=[&](auto command){for(TileIndex tile:Map::Iterate())if(TileX(tile)>5 && TileY(tile)>5 && TileX(tile)+7<Map::MaxX() && TileY(tile)+7<Map::MaxY() && std::ranges::none_of(used,[&](auto old){return std::abs(int(TileX(tile))-int(TileX(old)))<5 && std::abs(int(TileY(tile))-int(TileY(old)))<5;}) && command(DoCommandFlags{},tile).Succeeded()){if(command(DoCommandFlag::Execute,tile).Failed())throw std::runtime_error("water fixture query/execute mismatch");used.push_back(tile);return tile;}throw std::runtime_error("water fixture has no native valid site");};
	std::vector<NativeWaterSite> out;
	const auto depot=place([](auto flags,auto tile){return Command<Commands::BuildShipDepot>::Do(flags,tile,Axis::X);});out.push_back({depot,Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,GetShipDepotNorthTile(depot).base()),"ship-depot"});
	const auto buoy=place([](auto flags,auto tile){return Command<Commands::BuildBuoy>::Do(flags,tile);});out.push_back({buoy,Snapshot::CurrentSourceKey(RenderObjectCategory::Station,GetStationIndex(buoy).base()),"buoy"});
	const auto dock=place([](auto flags,auto tile){return Command<Commands::BuildDock>::Do(flags,tile,NEW_STATION,true);});out.push_back({dock,Snapshot::CurrentSourceKey(RenderObjectCategory::Station,GetStationIndex(dock).base()),"dock"});
	const auto lock=place([](auto flags,auto tile){return Command<Commands::BuildLock>::Do(flags,tile);});out.push_back({lock,Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,lock.base()),"lock"});
	{AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup actor(_current_company,CompanyID{OWNER_NONE});const auto oilrig=place([](auto flags,auto tile){return Command<Commands::BuildIndustry>::Do(flags,tile,IndustryType{5},0,false,7);});
		const auto ready=[&]{return IsTileType(oilrig,TileType::Station) && GetStationType(oilrig)==StationType::Oilrig;};for(unsigned pass=0;pass<16 && !ready();++pass)for(unsigned y=0;y<3;++y)for(unsigned x=0;x<2;++x){const auto tile=oilrig+TileDiffXY(x,y);if(IsTileType(tile,TileType::Industry))_tile_type_procs[TileType::Industry]->tile_loop_proc(tile);}if(!ready())throw std::runtime_error("water fixture oilrig construction incomplete");out.push_back({oilrig,Snapshot::CurrentSourceKey(RenderObjectCategory::Station,GetStationIndex(oilrig).base()),"oilrig"});}
	return out;
}
}
#endif
