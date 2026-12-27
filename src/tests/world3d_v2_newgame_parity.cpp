/* OpenTTD-3D, GNU GPL version 2. Full original generation, not M1 preview. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/frontend/native_simulation.h"
#include "../world3d/frontend/session.h"
#include "../world3d/ui/generation_form.h"
#include <filesystem>
#include <fstream>
#include <set>
using namespace World3D;
using namespace World3D::Frontend;
namespace {
nlohmann::json NewgameCases() {
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"tests/data/world3d/v2/newgame-cases.json");REQUIRE(file);return nlohmann::json::parse(file);
}
}
TEST_CASE("W44-001 full generation matrix preserves eight literal original startup cases") {
	const auto cases=NewgameCases();CHECK(cases.at("schema_version")==1);CHECK(cases.at("profile")=="FullGame");CHECK(cases.at("side")==256);CHECK(cases.at("sequence")==nlohmann::json::array({"original settings live","SwitchToMode NewGame","GWM_NEWGAME","MakeNewGameDone"}));REQUIRE(cases.at("cases").size()==8);
	std::set<std::pair<uint8_t,uint32_t>> seen;for(const auto &c:cases.at("cases")){const uint8_t climate=c.at("climate");const uint32_t seed=c.at("seed");CHECK(climate<4);CHECK((seed==1 || seed==202512));CHECK(seen.emplace(climate,seed).second);}for(uint8_t c=0;c<4;++c)for(uint32_t seed:{1,202512})CHECK(seen.contains({c,seed}));
}
TEST_CASE("W44-001 explicit full profile reaches form mailbox and session without changing M1 defaults") {
	UI::GenerationForm form;CHECK(form.profile==GenerationProfile::LandscapePreview);form.width=form.height=256;CHECK_FALSE(form.Validate());form.profile=GenerationProfile::FullGame;
	const auto valid=form.Validate();CHECK(bool(valid));if(valid){CHECK(valid.Value().profile==GenerationProfile::FullGame);CHECK(valid.Value().map_log2_x==8);CHECK(valid.Value().map_log2_y==8);}
	GenerationRequest request{SeedMode::Exact,202512,8,8,0,false,GenerationProfile::FullGame};NativeSimulationPort mailbox;CHECK(bool(mailbox.RequestLandscape(1,request)));
	NativeSimulationPort owner;FrontendSession session(owner,[]{return true;});REQUIRE(session.Start());CHECK(bool(session.BeginLandscape(request)));
}
TEST_CASE("W44-001 full profile rejects M1 example injection and unknown profile values") {
	GenerationRequest request{SeedMode::Exact,1,6,6,0,true,GenerationProfile::FullGame};NativeSimulationPort road;CHECK_FALSE(road.RequestLandscape(1,request));
	request.include_road_example=false;request.profile=static_cast<GenerationProfile>(99);NativeSimulationPort unknown;CHECK_FALSE(unknown.RequestLandscape(1,request));
}
TEST_CASE("W44-001 full map bounds follow native powers of two without changing preview bounds") {
	for(uint8_t x=6;x<=12;++x)for(uint8_t y=6;y<=12;++y){UI::GenerationForm form;form.profile=GenerationProfile::FullGame;form.width=1u<<x;form.height=1u<<y;form.seed_mode=SeedMode::Exact;form.exact_seed="202512";const auto valid=form.Validate();REQUIRE(valid);CHECK(valid.Value().profile==GenerationProfile::FullGame);CHECK(valid.Value().map_log2_x==x);CHECK(valid.Value().map_log2_y==y);NativeSimulationPort port;CHECK(bool(port.RequestLandscape(1,valid.Value())));}
	for(uint8_t bits:{0,5,13,255}){GenerationRequest request{SeedMode::Exact,1,bits,8,0,false,GenerationProfile::FullGame};NativeSimulationPort port;CHECK_FALSE(port.RequestLandscape(1,request));}
	UI::GenerationForm form;form.profile=GenerationProfile::FullGame;form.width=257;CHECK_FALSE(form.Validate());form.width=256;form.include_road_example=true;CHECK(form.Issue()==UI::GenerationIssue::PreviewExample);
}

#ifdef WORLD3D_V2_NEWGAME_NATIVE
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/cocoa_v.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/snapshot/content_hash.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../genworld.h"
#include "../openttd.h"
#include "../settings_type.h"
#include "../core/backup_type.hpp"
#include "../core/random_func.hpp"
#include "../town.h"
#include "../industry.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../engine_base.h"
#include "../cargotype.h"
#include "../economy_func.h"
#include "../economy_type.h"
#include "../timer/timer_game_tick.h"
#include "../progress.h"
#include <atomic>
#include <thread>
namespace {
using nlohmann::json;
void NewgameNeed(bool okay,const std::string &why){if(!okay)throw std::runtime_error(why);}
template<typename T> int64_t NativeNumber(T value){if constexpr(requires{value.base();})return value.base();else return static_cast<int64_t>(value);}
template<typename... T> json NativeNumbers(T... value){return json::array({NativeNumber(value)...});}
struct NewgameSample {std::vector<uint8_t> tiles;json metadata;};
NewgameSample ReadNewgameSample() {
	NewgameSample out;out.tiles.reserve(Map::Size()*12);const auto byte=[&](uint16_t v,bool word=false){out.tiles.push_back(v&255);if(word)out.tiles.push_back(v>>8);};
	for(auto tile:Map::Iterate()){byte(tile.type());byte(tile.height());byte(tile.m1());byte(tile.m2(),true);byte(tile.m3());byte(tile.m4());byte(tile.m5());byte(tile.m6());byte(tile.m7());byte(tile.m8(),true);}
	const auto &c=_settings_game.game_creation;const auto &d=_settings_game.difficulty;
	json towns=json::array(),industries=json::array(),companies=json::array(),engines=json::array(),prices=json::array(),cargo=json::array();
	for(const auto *t:Town::Iterate()){auto row=NativeNumbers(t->index,t->xy,t->cache.population,t->cache.num_houses,t->townnametype,t->townnameparts,t->flags,t->have_ratings,t->statues,t->exclusivity,t->exclusive_counter);row.push_back(std::vector<uint8_t>(t->townnamegrfid.begin(),t->townnamegrfid.end()));for(const auto r:t->ratings)row.push_back(r);towns.push_back(std::move(row));}
	for(const auto *i:Industry::Iterate()){auto row=NativeNumbers(i->index,i->location.tile,i->location.w,i->location.h,i->type,i->owner,i->prod_level,i->counter,i->random_colour,i->last_prod_year,i->founder,i->construction_date,i->construction_type,i->selected_layout,i->exclusive_supplier,i->exclusive_consumer);json produced=json::array(),accepted=json::array();for(const auto &p:i->produced)produced.push_back(NativeNumbers(p.cargo,p.waiting,p.rate));for(const auto &a:i->accepted)accepted.push_back(NativeNumbers(a.cargo,a.waiting,a.accumulated_waiting,a.last_accepted));row.push_back(produced);row.push_back(accepted);industries.push_back(std::move(row));}
	for(const auto *co:Company::Iterate()){auto row=NativeNumbers(co->index,co->money,co->money_fraction,co->current_loan,co->max_loan,co->colour,co->face.style,co->face.bits,co->name_1,co->name_2,co->president_name_1,co->president_name_2,co->inaugurated_year,co->inaugurated_year_calendar,co->avail_railtypes,co->avail_roadtypes,co->months_of_bankruptcy);row.push_back(co->face.style_label);for(const auto &l:co->livery)row.push_back(NativeNumbers(l.in_use,l.colour1,l.colour2));companies.push_back(std::move(row));}
	for(const auto *e:Engine::Iterate())engines.push_back(NativeNumbers(e->index,e->type,e->intro_date,e->age,e->company_avail,e->company_hidden,e->reliability,e->reliability_spd_dec,e->reliability_start,e->reliability_max,e->reliability_final,e->duration_phase_1,e->duration_phase_2,e->duration_phase_3,e->flags,e->preview_company,e->preview_wait));
	for(const auto &p:_price)prices.push_back(p.base());
	for(uint8_t index=0;index<NUM_CARGO;++index){const auto type=static_cast<CargoType>(index);const auto *spec=CargoSpec::Get(type);cargo.push_back(NativeNumbers(type,spec->initial_payment,spec->current_payment));}
	out.metadata={{"mode",NativeNumber(_game_mode)},{"width",Map::SizeX()},{"height",Map::SizeY()},{"creation",NativeNumbers(c.generation_seed,c.map_x,c.map_y,c.landscape,c.starting_year,c.ending_year,c.land_generator,c.snow_line_height,c.snow_coverage,c.desert_coverage,c.tree_placer,c.tgen_smoothness,c.water_borders,c.custom_town_number,c.custom_industry_number,c.variety,c.average_height,c.min_river_length,c.amount_of_rivers,c.world_presentation)},
		{"difficulty",NativeNumbers(d.number_towns,d.industry_density,d.max_loan,d.initial_interest)},{"map_height_limit",_settings_game.construction.map_height_limit},{"freeform_edges",_settings_game.construction.freeform_edges},
		{"random",NativeNumbers(_random.state[0],_random.state[1])},{"date",NativeNumbers(TimerGameCalendar::date,TimerGameEconomy::date,TimerGameTick::counter)},{"company_owner",NativeNumbers(_local_company,_current_company)},
		{"economy",NativeNumbers(_economy.max_loan,_economy.fluct,_economy.interest_rate,_economy.infl_amount,_economy.infl_amount_pr,_economy.industry_daily_change_counter,_economy.industry_daily_increment,_economy.inflation_prices,_economy.inflation_payment,_economy.old_max_loan_unround,_economy.old_max_loan_unround_fract)},
		{"towns",towns},{"industries",industries},{"companies",companies},{"engines",engines},{"prices",prices},{"cargo",cargo}};
	return out;
}
uint64_t SampleHash(std::string_view bytes){Snapshot::ContentHasher h;for(unsigned char c:bytes)h.Add(c);return h.Value();}
void DumpNewgameSample(const std::filesystem::path &folder,const std::string &id,const NewgameSample &s){std::ofstream tiles(folder/(id+".bin"),std::ios::binary);tiles.write(reinterpret_cast<const char *>(s.tiles.data()),s.tiles.size());NewgameNeed(bool(tiles),"newgame native bytes not saved");std::ofstream metadata(folder/(id+".json"));metadata<<s.metadata.dump(2)<<'\n';NewgameNeed(bool(metadata),"newgame native metadata not saved");}
void CompareFullNewgameMatrix() {
	const auto fixture=NewgameCases();GameSettings baseline;baseline=_settings_newgame;const auto interactive=_interactive_random;const auto folder=std::filesystem::path(std::getenv("TMPDIR")).parent_path();
	for(const auto &item:fixture.at("cases")){
		const uint8_t climate=item.at("climate");const uint32_t seed=item.at("seed");const auto id="climate-"+std::to_string(climate)+"-seed-"+std::to_string(seed)+"-size-256";
		const auto reset=[&]{Snapshot::StopTickSnapshotSource();_settings_newgame=baseline;_settings_newgame.game_creation.world_presentation=WorldPresentation::Classic;_settings_newgame.game_creation.landscape=static_cast<LandscapeType>(climate);_settings_newgame.game_creation.map_x=_settings_newgame.game_creation.map_y=8;_settings_newgame.game_creation.generation_seed=seed;_interactive_random=interactive;_game_mode=GameMode::Menu;_switch_mode=SwitchMode::None;};
		reset();StartNewGameWithoutGUI(seed);NewgameNeed(_switch_mode==SwitchMode::NewGame,"independent original menu selected wrong startup mode");SwitchToMode(_switch_mode);_switch_mode=SwitchMode::None;const auto reference=ReadNewgameSample();
		reset();NativeSimulationPort port;NewgameNeed(bool(port.RequestLandscape(1,{SeedMode::Exact,seed,8,8,climate,false,GenerationProfile::FullGame})),"full native mailbox rejected");NewgameNeed(bool(port.PumpGameOwner()),"full native owner rejected");const auto world=port.TakeCompletedWorld();const auto p=port.ReadProgress();NewgameNeed(world && world->snapshot && world->snapshot->width==256 && world->snapshot->height==256 && world->resolved_seed==seed && !world->road_example_cost && p.finished && !p.aborted && !p.error && p.total>0 && p.percent>=99,"full native completion/progress missing");
		const auto actual=ReadNewgameSample();DumpNewgameSample(folder,id+".reference",reference);DumpNewgameSample(folder,id+".adapter",actual);
		NewgameNeed(reference.tiles==actual.tiles,id+" original tile bytes differ");NewgameNeed(reference.metadata==actual.metadata,id+" original economy/pool/settings/RNG metadata differ");NewgameNeed(_game_mode==GameMode::Normal && Town::GetNumItems()>0 && Industry::GetNumItems()>0 && Company::GetNumItems()==1 && Company::IsValidID(_local_company),id+" full native population/company not created");
		const auto bytes=std::string_view(reinterpret_cast<const char *>(actual.tiles.data()),actual.tiles.size());const auto metadata=actual.metadata.dump();const auto tile_hash=SampleHash(bytes),economy_hash=SampleHash(metadata);auto changed=actual.tiles;changed[0]^=1;NewgameNeed(SampleHash({reinterpret_cast<const char *>(changed.data()),changed.size()})!=tile_hash,"native byte hash misses changed content");auto changed_metadata=actual.metadata;changed_metadata["economy"][0]=0;NewgameNeed(SampleHash(changed_metadata.dump())!=economy_hash,"native economy hash misses changed loan");
		std::ofstream receipt(folder/(id+".parity.json"));receipt<<json{{"case",id},{"equal_tile_bytes",true},{"equal_economy_metadata",true},{"tile_hash",tile_hash},{"economy_hash",economy_hash},{"towns",Town::GetNumItems()},{"industries",Industry::GetNumItems()},{"companies",Company::GetNumItems()},{"native_progress_percent",p.percent}}.dump(2)<<'\n';NewgameNeed(bool(receipt),"newgame parity receipt missing");std::printf("W44-001 native %s tileHash=%llu economyHash=%llu towns=%zu industries=%zu companies=%zu equalTiles=1 equalEconomy=1 progress=%u physicalFocusTest=0\n",id.c_str(),static_cast<unsigned long long>(tile_hash),static_cast<unsigned long long>(economy_hash),size_t(Town::GetNumItems()),size_t(Industry::GetNumItems()),size_t(Company::GetNumItems()),unsigned(p.percent));std::fflush(stdout);
	}
	_settings_newgame=baseline;
}
}
TEST_CASE("native W44-001 eight full games match original startup without physical focus", "[.world3d-native]") {
	const char *scratch=std::getenv("TMPDIR");REQUIRE(scratch);std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/newgame.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic"};std::vector<std::string_view> args;for(const auto &v:values)args.push_back(v);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(360);while(!done){auto *video=VideoDriver::GetInstance();if(video && Frontend::ProcessRenderGuard().Trace().native_presents>=3 && !queued.exchange(true))video->QueueOnMainThread([&]{try{CompareFullNewgameMatrix();complete=true;}catch(const std::exception &e){error=e.what();}_exit_game=true;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="full newgame native timeout";_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
TEST_CASE("native W44-001 full cancellation returns menu and permits next game without physical focus", "[.world3d-native]") {
	const char *scratch=std::getenv("TMPDIR");REQUIRE(scratch);std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/cancel.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic"};std::vector<std::string_view> args;for(const auto &v:values)args.push_back(v);
	std::atomic<bool> done{false},queued{false},complete{false};std::string error;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(120);while(!done){auto *video=VideoDriver::GetInstance();if(video && Frontend::ProcessRenderGuard().Trace().native_presents>=3 && !queued.exchange(true)){video->QueueOnMainThread([&]{try{
		NativeSimulationPort port;NewgameNeed(bool(port.RequestLandscape(1,{SeedMode::Exact,202512,8,8,0,false,GenerationProfile::FullGame})),"cancel request rejected");
		std::atomic<bool> returned{false},cancelled{false},cancel_ok{false};
		std::thread cancel([&]{while(!returned){const auto p=port.ReadProgress();if(!cancelled && p.total>0 && p.stage>=to_underlying(GenWorldProgress::Rivers) && p.stage<=to_underlying(GenWorldProgress::Towns)){cancel_ok=bool(port.CancelGeneration(1));cancelled=true;}
			// Private diagnostic guard: fail RED before repeated native menu recursion.
			if(cancelled && !p.aborted && p.stage<to_underlying(GenWorldProgress::Landscape)){std::fprintf(stderr,"W44-001 FAIL: unacknowledged abort reentered menu generation\n");std::fflush(stderr);std::_Exit(3);}
			if(std::chrono::steady_clock::now()>deadline){std::fprintf(stderr,"W44-001 FAIL: cancellation did not return within deadline\n");std::fflush(stderr);std::_Exit(3);}std::this_thread::sleep_for(std::chrono::microseconds(100));}});
		const auto status=port.PumpGameOwner();returned=true;cancel.join();const auto p=port.ReadProgress();NewgameNeed(bool(status) && cancelled && cancel_ok,"mid-generation cancellation did not execute");NewgameNeed(p.aborted && !p.finished && !p.error && !port.TakeCompletedWorld(),"aborted generation published a completed world");NewgameNeed(!HasModalProgress() && _game_mode==GameMode::Menu && _switch_mode==SwitchMode::None && Map::SizeX()==64 && Map::SizeY()==64,"original menu/modal state did not recover");
		NewgameNeed(bool(port.RequestLandscape(2,{SeedMode::Exact,1,8,8,0,false,GenerationProfile::FullGame})),"next generation rejected after cancellation");NewgameNeed(bool(port.PumpGameOwner()),"next generation owner failed");const auto world=port.TakeCompletedWorld();const auto next=port.ReadProgress();NewgameNeed(world && world->snapshot && world->ticket==2 && world->resolved_seed==1 && next.finished && !next.aborted && !next.error && _game_mode==GameMode::Normal && Company::GetNumItems()==1,"next full generation did not complete after abort");
		std::printf("W44-001 cancellation=mid-generation aborted=1 completed=0 menu=64 modal=0 nextTicket=2 nextCompany=1 physicalFocusTest=0\n");std::fflush(stdout);complete=true;
	}catch(const std::exception &e){error=e.what();}_exit_game=true;});}if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="cancel native startup timeout";_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
#endif
