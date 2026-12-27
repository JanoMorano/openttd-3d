/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/* Builds one of everything with native commands and photographs it for a human to judge. No physical focus. */
#include "../station_cmd.h"
#include "../station_base.h"
#include "../road_cmd.h"
#include "../water_cmd.h"
#include "../tunnelbridge_cmd.h"
#include "../object_cmd.h"
#include "../tree_cmd.h"
#include "../tree_map.h"
#include "../waypoint_cmd.h"
#include "../terraform_cmd.h"
#include "../landscape_cmd.h"
#include "../bridge_map.h"
#include "../airport.h"
#include "../bridge.h"
#include "../newgrf_roadstop.h"
#include "../newgrf_station.h"
#include "../town.h"
#include "../effectvehicle_func.h"
#include "../effectvehicle_base.h"
#include "../train.h"
#include "../train_cmd.h"
namespace {
struct OriginalGalleryProbe {
	struct Target {std::string name;TileIndex tile;float w,h;float extra;VehicleID vehicle=VehicleID::Invalid();};
	unsigned phase=0;size_t shot=0;bool drained=false;uint64_t present=0;uint64_t started=0;
	bool effects=false; ///< Smoke and fire instead of everything that can be built.
	std::vector<Target> targets;std::vector<VehicleID> vehicles;std::vector<std::string> missing;
	static bool Free(TileIndex tile) {return IsValidTile(tile) && IsTileType(tile,TileType::Clear);}
	/** First free rectangle, levelled by the native command. */
	std::optional<TileIndex> Site(unsigned w,unsigned h,uint32_t from=3) {
		for(uint32_t y=from;y+h+4<Map::SizeY();++y)for(uint32_t x=from;x+w+4<Map::SizeX();++x) {
			bool free=true;for(uint32_t j=0;j<=h && free;++j)for(uint32_t i=0;i<=w && free;++i){const auto tile=TileXY(x+i,y+j);free=Free(tile) && GetTileSlope(tile)==SLOPE_FLAT && TileHeight(tile)==TileHeight(TileXY(x,y));}
			if(free)return TileXY(x,y);
		}
		// Large airports: make room where only grass and trees are in the way.
		AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup neutral(_current_company,OWNER_NONE);
		for(uint32_t y=from+1;y+h+4<Map::SizeY();y+=3)for(uint32_t x=from+1;x+w+4<Map::SizeX();x+=3) {
			const auto land=[&](auto &&okay){for(uint32_t j=0;j<=h;++j)for(uint32_t i=0;i<=w;++i)if(!okay(TileXY(x+i,y+j)))return false;return true;};
			if(!land([](TileIndex tile){return (IsTileType(tile,TileType::Clear) || IsTileType(tile,TileType::Trees)) && !IsBridgeAbove(tile);}))continue;
			const auto first=TileXY(x,y),last=TileXY(x+w,y+h);Command<Commands::ClearArea>::Do(DoCommandFlag::Execute,last,first,false);Command<Commands::LevelLand>::Do(DoCommandFlag::Execute,last,first,false,LevelMode::Level);
			if(land([&](TileIndex tile){return Free(tile) && GetTileSlope(tile)==SLOPE_FLAT && TileHeight(tile)==TileHeight(first);}))return first;
		}
		return {};
	}
	void Add(std::string name,bool built,TileIndex tile,float w,float h,float extra=0) {if(built)this->targets.push_back({std::move(name),tile,w,h,extra});else this->missing.push_back(std::move(name));}
	template <typename F> void Scan(std::string name,float w,float h,F &&command) {
		for(uint32_t y=3;y+12<Map::SizeY();++y)for(uint32_t x=3;x+12<Map::SizeX();++x)if(command(DoCommandFlags{DoCommandFlag::Auto},TileXY(x,y)).Succeeded() && command(DoCommandFlags{DoCommandFlag::Auto,DoCommandFlag::Execute},TileXY(x,y)).Succeeded()){this->Add(name,true,TileXY(x,y),w,h);return;}
		this->missing.push_back(name);
	}
	void Start(TileIndex depot,uint16_t engine,std::string name) {
		// Every climate has its own vehicles, so the wanted one gives way to the first of its kind that can be bought here.
		std::vector<EngineID> choice{EngineID{engine}};for(const auto *e:Engine::IterateType(Engine::Get(EngineID{engine})->type))choice.push_back(e->index);
		std::optional<VehicleID> bought;
		for(const auto id:choice) {
			Engine::Get(id)->company_avail.Set(_local_company);
			const auto built=Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute,depot,id,false,INVALID_CARGO,ClientID::Invalid);if(std::get<0>(built).Failed())continue;
			if(auto *train=Train::GetIfValid(std::get<1>(built))) { // Two wagons show how the train looks as a whole.
				unsigned wagons=0;
				for(const auto *e:Engine::IterateType(VehicleType::Train))if(wagons<2 && e->VehInfo<RailVehicleInfo>().railveh_type==RailVehicleType::Wagon && HasPowerOnRail(e->VehInfo<RailVehicleInfo>().railtypes,GetRailType(depot))) {
					Engine::Get(e->index)->company_avail.Set(_local_company);
					const auto wagon=Command<Commands::BuildVehicle>::Do(DoCommandFlag::Execute,depot,e->index,false,INVALID_CARGO,ClientID::Invalid);if(std::get<0>(wagon).Failed())continue;
					wagons+=Command<Commands::MoveRailVehicle>::Do(DoCommandFlag::Execute,std::get<1>(wagon),train->Last()->index,false).Succeeded();
				}
			}
			if(Command<Commands::StartStopVehicle>::Do(DoCommandFlag::Execute,std::get<1>(built),false).Succeeded()){bought=std::get<1>(built);break;}
			Command<Commands::SellVehicle>::Do(DoCommandFlag::Execute,std::get<1>(built),false,false,ClientID::Invalid);
		}
		if(!bought){this->missing.push_back(name);return;}
		this->targets.push_back({name,depot,1,1,0,*bought});
	}
	/** Every effect at six moments of its life, side by side. */
	void ShowEffects() {
		struct Row {EffectVehicleType type;SpriteID first;unsigned frames,ticks;const char *name;};
		constexpr std::array rows{Row{EV_STEAM_SMOKE,3079,5,16,"steam"},Row{EV_DIESEL_SMOKE,3073,6,8,"diesel"},Row{EV_ELECTRIC_SPARK,3084,6,3,"spark"},Row{EV_CRASH_SMOKE,2040,5,16,"crash"},Row{EV_EXPLOSION_LARGE,3709,16,4,"explosion"},Row{EV_EXPLOSION_SMALL,3725,12,4,"explosion-small"},Row{EV_CHIMNEY_SMOKE,3701,8,8,"chimney"},Row{EV_BREAKDOWN_SMOKE,3737,4,8,"breakdown"},Row{EV_COPPER_MINE_SMOKE,2040,5,16,"copper"}};
		const auto site=this->Site(12,2*rows.size()+6);OriginalNeed(bool(site),"no room for the effects");unsigned line=0;
		for(const auto &row:rows) {
			const auto at=std::optional(TileXY(TileX(*site)+3,TileY(*site)+3+2*line++));
			for(unsigned i=0;i<6;++i) {
				const unsigned tick=row.frames*row.ticks*(2*i+1)/12,frame=tick/row.ticks,rest=tick%row.ticks;
				auto *v=CreateEffectVehicle(TileX(*at)*16+8+i*16,TileY(*at)*16+16,TileHeight(*at)*8+(row.type==EV_CHIMNEY_SMOKE?6:3),row.type);OriginalNeed(v,"no room for an effect");
				v->sprite_cache.sprite_seq.Set(SpriteID(row.first+frame));v->progress=row.ticks==16?uint8_t(rest+4):row.type==EV_CHIMNEY_SMOKE?uint8_t(7-rest):row.type==EV_DIESEL_SMOKE?uint8_t(rest+1):uint8_t(rest);v->UpdatePositionAndViewport();
			}
			this->Add(std::string("effect-")+row.name,true,*at,6,2,.2f);
		}
	}
	/** Smoke where the game itself makes it. */
	void BuildEffects() {
		{
			AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup neutral(_current_company,OWNER_NONE);
			for(const IndustryType type:{IndustryType{1},IndustryType{10}})for(uint32_t y=4;y+12<Map::SizeY();++y)for(uint32_t x=4;x+12<Map::SizeX();++x) {
				if(Command<Commands::BuildIndustry>::Do(DoCommandFlag::Execute,TileXY(x,y),type,0,true,1).Failed())continue;
				const Industry *made=nullptr;for(const auto *industry:Industry::Iterate())if(industry->type==type)made=industry;
				for(const auto tile:made->location)if(IsTileType(tile,TileType::Industry) && GetIndustryIndex(tile)==made->index)SetIndustryCompleted(tile);
				for(const auto tile:made->location)if(IsTileType(tile,TileType::Industry) && GetIndustryIndex(tile)==made->index && GetIndustryGfx(tile)==8)CreateEffectVehicle(TileX(tile)*16+15,TileY(tile)*16+14,GetTileMaxPixelZ(tile)+59,EV_CHIMNEY_SMOKE); // As the game does.
				this->Add("effect-industry-"+std::to_string(type),true,made->location.tile,made->location.w,made->location.h,.8f);y=Map::SizeY();break;
			}
		}
		AutoRestoreBackup owner(_current_company,_local_company);const auto run=DoCommandFlag::Execute;
		for(const auto &[engine,name]:{std::pair<uint16_t,const char *>{0,"effect-train-steam"},{8,"effect-train-diesel"}})if(const auto at=this->Site(26,2)) {
			const uint32_t x=TileX(*at),y=TileY(*at);for(uint32_t i=0;i<25;++i)Command<Commands::BuildRail>::Do(run,TileXY(x+i,y),RAILTYPE_RAIL,Track::X,false);
			Command<Commands::BuildRailDepot>::Do(run,TileXY(x+25,y),RAILTYPE_RAIL,DiagDirection::NE);UpdateSignalsInBuffer();this->Start(TileXY(x+25,y),engine,name);
		}
	}
	void Build() {
		const auto note=[](const char *step){std::printf("Gallery step %s\n",step);std::fflush(stdout);UpdateSignalsInBuffer();};
		CloseNonVitalWindows();ResetObjectToPlace();
		_settings_client.gui.world3d_clouds=std::getenv("WORLD3D_TEST_CLOUDS")!=nullptr; // They would hide what the pictures are for.
		if(const char *quality=std::getenv("WORLD3D_TEST_TEXTURE_QUALITY"))_settings_client.gui.world3d_texture_quality=uint8_t(std::atoi(quality));
		const char *shadows=std::getenv("WORLD3D_TEST_SHADOWS");_settings_client.gui.world3d_shadows=shadows?uint8_t(std::atoi(shadows)):0; // The world tests compare with the colours of the catalog.
		auto *company=Company::Get(_local_company);company->money=INT64_C(4000000000);
		for(unsigned i=0;i<4;++i)company->avail_railtypes.Set(RailType(i));
		if(this->effects)return this->BuildEffects();
		company->avail_roadtypes.Set(ROADTYPE_ROAD);company->avail_roadtypes.Set(ROADTYPE_TRAM);
		const auto run=DoCommandFlag::Execute;
		{
			AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup neutral(_current_company,OWNER_NONE);
			AutoRestoreBackup finished(_settings_game.economy.place_houses,PlaceHouses::AllowedConstructed);
			for(unsigned row=0;row<3;++row)if(const auto at=this->Site(11,3)) {
				unsigned count=0;static unsigned house=0;for(unsigned i=0;i<10 && house<110;++house) {
					const auto &spec=*HouseSpec::Get(house);if(!spec.building_flags.Any({BuildingFlag::Size1x1,BuildingFlag::Size2x1,BuildingFlag::Size1x2,BuildingFlag::Size2x2}))continue; // Only a part of a larger house.
					const auto tile=TileXY(TileX(*at)+i,TileY(*at));
					if(Command<Commands::PlaceHouse>::Do(run,tile,HouseID{uint16_t(house)},true,false).Failed())continue;
					++count;i+=spec.building_flags.Any({BuildingFlag::Size2x1,BuildingFlag::Size2x2})?2:1;
				}
				this->Add("houses-"+std::to_string(row),count,*at,10,2);
			}
			for(uint8_t type=0;type<NEW_INDUSTRYOFFSET;++type) {
				const auto before=Industry::GetNumItems();std::string name="industry-"+std::to_string(type);
				if(!GetIndustrySpec(type)->climate_availability.Test(_settings_game.game_creation.landscape))continue;
				for(uint32_t y=4;y+12<Map::SizeY() && Industry::GetNumItems()==before;++y)for(uint32_t x=4;x+12<Map::SizeX();++x)if(Command<Commands::BuildIndustry>::Do({},TileXY(x,y),IndustryType{type},0,true,1).Succeeded() && Command<Commands::BuildIndustry>::Do(run,TileXY(x,y),IndustryType{type},0,true,1).Succeeded())break;
				if(Industry::GetNumItems()==before){this->missing.push_back(name);continue;}
				const Industry *made=nullptr;for(const auto *industry:Industry::Iterate())if(industry->type==type)made=industry;
				for(const auto tile:made->location)if(IsTileType(tile,TileType::Industry) && GetIndustryIndex(tile)==made->index)SetIndustryCompleted(tile);
				this->Add(name,true,made->location.tile,made->location.w,made->location.h,.5f);
			}
			for(const ObjectType type:{OBJECT_TRANSMITTER,OBJECT_LIGHTHOUSE})this->Scan("object-"+std::to_string(type),2,2,[&](DoCommandFlags flags,TileIndex tile){return Command<Commands::BuildObject>::Do(flags,tile,type,0);});
		}
		note("world");
		AutoRestoreBackup owner(_current_company,_local_company);
		for(unsigned type=0;type<4;++type)if(const auto at=this->Site(12,4)) {
			const RailType rail=RailType(type);const uint32_t x=TileX(*at),y=TileY(*at);bool okay=true;
			okay&=Command<Commands::BuildRailStation>::Do(run,TileXY(x,y),rail,Axis::X,2,3,STAT_CLASS_DFLT,0,StationID::Invalid(),false).Succeeded();
			for(uint32_t i=3;i<11;++i)okay&=Command<Commands::BuildRail>::Do(run,TileXY(x+i,y),rail,Track::X,false).Succeeded();
			UpdateSignalsInBuffer();
			for(uint32_t i=0;i<3;++i)Command<Commands::BuildSignal>::Do(run,TileXY(x+4+i,y),Track::X,SignalType(i*2),i%2?SignalVariant::Semaphore:SignalVariant::Electric,false,false,false,SignalType::Block,SignalType::Block,0,0);
			UpdateSignalsInBuffer();for(const auto track:{Track::Upper,Track::Lower,Track::Left,Track::Right,Track::Y})Command<Commands::BuildRail>::Do(run,TileXY(x+5+unsigned(track),y+2),rail,track,false);
			okay&=Command<Commands::BuildRoad>::Do(run,TileXY(x+8,y),ROAD_Y,ROADTYPE_ROAD,{},TownID::Invalid()).Succeeded();
			okay&=Command<Commands::BuildRailDepot>::Do(run,TileXY(x+11,y),rail,DiagDirection::NE).Succeeded();
			Command<Commands::BuildRailWaypoint>::Do(run,TileXY(x+9,y),Axis::X,1,1,STAT_CLASS_WAYP,0,StationID::Invalid(),false);
			UpdateSignalsInBuffer();
			this->Add("rail-"+std::to_string(type),okay,*at,12,3);
			if(okay)this->Start(TileXY(x+11,y),std::array<uint16_t,4>{0,24,54,84}[type],"train-"+std::to_string(type));
		}
		note("rails");
		if(const auto at=this->Site(12,6)) {
			const uint32_t x=TileX(*at),y=TileY(*at);bool okay=true;
			for(uint32_t i=0;i<11;++i)okay&=Command<Commands::BuildRoad>::Do(run,TileXY(x+i,y+2),i==0?RoadBits{RoadBit::SW}:ROAD_X,ROADTYPE_ROAD,{},TownID::Invalid()).Succeeded();
			for(uint32_t i=4;i<9;++i)Command<Commands::BuildRoad>::Do(run,TileXY(x+i,y+2),ROAD_X,ROADTYPE_TRAM,{},TownID::Invalid());
			const auto stop=[&](uint32_t dx,uint32_t dy,RoadStopType type,bool through,DiagDirection way){okay&=Command<Commands::BuildRoadStop>::Do(run,TileXY(x+dx,y+dy),1,1,type,through,way,ROADTYPE_ROAD,ROADSTOP_CLASS_DFLT,0,StationID::Invalid(),true).Succeeded();};
			stop(1,1,RoadStopType::Bus,false,DiagDirection::SE);stop(2,1,RoadStopType::Truck,false,DiagDirection::SE);stop(3,2,RoadStopType::Bus,true,DiagDirection::NE);stop(5,2,RoadStopType::Truck,true,DiagDirection::NE);
			okay&=Command<Commands::BuildRoadDepot>::Do(run,TileXY(x+11,y+2),ROADTYPE_ROAD,DiagDirection::NE).Succeeded();
			this->Add("road",okay,*at,12,4);this->Start(TileXY(x+11,y+2),116,"bus");this->Start(TileXY(x+11,y+2),123,"truck");
		}
		note("roads");
		for(uint8_t type=0;type<13;++type) {
			const uint32_t span=std::clamp<uint32_t>(4,GetBridgeSpec(type)->min_length,GetBridgeSpec(type)->max_length);const auto at=this->Site(span+4,2);if(!at){this->missing.push_back("bridge-"+std::to_string(type));continue;}
			const uint32_t x=TileX(*at),y=TileY(*at);const bool rail=type%2==0;
			this->Add("bridge-"+std::to_string(type),Command<Commands::BuildBridge>::Do(run,TileXY(x+span+2,y+1),TileXY(x+1,y+1),rail?TransportType::Rail:TransportType::Road,type,RAILTYPE_RAIL,ROADTYPE_ROAD).Succeeded(),*at,span+4,2,.8f);UpdateSignalsInBuffer();
		}
		note("bridges");
		this->Scan("tunnel-rail",3,3,[](DoCommandFlags flags,TileIndex tile){return Command<Commands::BuildTunnel>::Do(flags,tile,TransportType::Rail,RAILTYPE_RAIL,INVALID_ROADTYPE);});
		UpdateSignalsInBuffer();
		this->Scan("tunnel-road",3,3,[](DoCommandFlags flags,TileIndex tile){return Command<Commands::BuildTunnel>::Do(flags,tile,TransportType::Road,INVALID_RAILTYPE,ROADTYPE_ROAD);});
		note("tunnels");
		for(uint8_t type=0;type<9;++type){const auto *spec=AirportSpec::Get(type);if(!spec)continue;const auto at=this->Site(spec->size_x+1,spec->size_y+1);if(!at){this->missing.push_back("airport-"+std::to_string(type));continue;}
			const bool built=Command<Commands::BuildAirport>::Do(run,*at,type,0,StationID::Invalid(),true).Succeeded();this->Add("airport-"+std::to_string(type),built,*at,spec->size_x,spec->size_y,.4f);
			if(built && type==0)for(const auto tile:TileArea(*at,spec->size_x,spec->size_y))if(IsHangarTile(tile))this->Start(tile,215,"plane");
			if(built && type==5)for(const auto tile:TileArea(*at,spec->size_x,spec->size_y))if(IsHangarTile(tile))this->Start(tile,253,"helicopter");
		}
		note("airports");
		this->Scan("dock",3,3,[](DoCommandFlags flags,TileIndex tile){return Command<Commands::BuildDock>::Do(flags,tile,StationID::Invalid(),true);});
		note("dock");
		this->Scan("ship-depot",3,3,[](DoCommandFlags flags,TileIndex tile){return Command<Commands::BuildShipDepot>::Do(flags,tile,Axis::X);});
		if(!this->targets.empty() && this->targets.back().name=="ship-depot")this->Start(this->targets.back().tile,204,"ship");
		note("ship");
		this->Scan("buoy",2,2,[](DoCommandFlags flags,TileIndex tile){return Command<Commands::BuildBuoy>::Do(flags,tile);});
		note("buoy");
		this->Scan("lock",3,3,[](DoCommandFlags flags,TileIndex tile){return Command<Commands::BuildLock>::Do(flags,tile);});
		note("lock");
		if(const auto at=this->Site(5,3)){Command<Commands::BuildCanal>::Do(run,TileXY(TileX(*at)+3,TileY(*at)+2),TileXY(TileX(*at)+1,TileY(*at)+1),WaterClass::Canal,false);this->Add("canal",IsWaterTile(TileXY(TileX(*at)+1,TileY(*at)+1)),*at,5,4);}
		note("canal");
		if(const auto at=this->Site(4,4))this->Add("headquarters",Command<Commands::BuildObject>::Do(run,TileXY(TileX(*at)+1,TileY(*at)+1),OBJECT_HQ,0).Succeeded(),*at,4,4);
		note("headquarters");
		if(const auto at=this->Site(6,6)){Command<Commands::PlantTree>::Do(run,TileXY(TileX(*at)+5,TileY(*at)+5),*at,TREE_INVALID,false);this->Add("trees",true,*at,6,6);}
		note("trees");
		if(_settings_client.gui.world3d_clouds)for(const uint32_t size:{24,60})this->Add("sky-"+std::to_string(size),true,TileXY(Map::SizeX()/2-size/2,Map::SizeY()/2-size/2),size,size);
		for(auto *town:Town::Iterate()){this->Add("town",true,TileXY(TileX(town->xy)-5,TileY(town->xy)-5),10,10);break;}
		for(uint32_t t=0;t<Map::Size();++t)if(IsTileType(TileIndex{t},TileType::Clear) && IsClearGround(TileIndex{t},ClearGround::Fields)){this->Add("fields",true,TileIndex{t},6,6);break;}
		for(uint32_t t=0;t<Map::Size();++t)if(IsTileType(TileIndex{t},TileType::Clear) && IsClearGround(TileIndex{t},ClearGround::Rocks)){this->Add("rocks",true,TileIndex{t},5,5);break;}
		for(uint32_t t=0;t<Map::Size();++t)if(IsTileType(TileIndex{t},TileType::Water) && IsCoast(TileIndex{t})){this->Add("coast",true,TileIndex{t},8,8);break;}
		UpdateSignalsInBuffer();
		std::printf("Gallery built %zu, missing:",this->targets.size());for(const auto &name:this->missing)std::printf(" %s",name.c_str());std::printf("\n");std::fflush(stdout);
		Command<Commands::Pause>::Do(run,PauseMode::Normal,false);
	}
	void ShowParked() {
		/* Without orders these stay inside; bring them out for the picture. */
		for(const auto &target:this->targets)if(target.name=="ship" || target.name=="plane" || target.name=="helicopter") {
			const bool ship=target.name=="ship";for(Vehicle *v=Vehicle::Get(target.vehicle);v!=nullptr;v=v->Next()){v->vehstatus.Reset(VehState::Hidden);v->x_pos+=ship?56:40;if(!ship){v->y_pos+=48;v->z_pos+=4;}v->direction=Direction::SW;}
		}
	}
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;
		if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		_cursor.in_window=false;_cursor.pos={0,0};
		if(const auto viewport=GetNativeStrategyViewport()) {
			AutoRestoreBackup smoothing(_settings_client.gui.world3d_camera_smoothing,false);
			auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;AdvanceStrategyNavigation(.05,false,focus,*viewport);MarkWholeScreenDirty();
		}
		auto &runtime=*driver.world3d_landscape_runtime;World3DRuntimeFrameWitness witness{};std::string error;
		OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);
		if(witness.present_sequence<=this->present+1)return false;
		if(this->phase==0){this->Build();this->phase=1;this->started=TimerGameTick::counter;this->present=witness.present_sequence;return false;}
		if(this->phase==1) {
			if(TimerGameTick::counter<this->started+(this->effects?330:90))return false;
			AutoRestoreBackup company(_current_company,_local_company);Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true);CloseNonVitalWindows();
			this->ShowParked();if(this->effects)this->ShowEffects();
			World3D::Invalidate();OriginalNeed(bool(Snapshot::PublishAfterGameTick()),"gallery snapshot missing");this->phase=2;this->present=witness.present_sequence;return false;
		}
		const auto &target=this->targets.at(this->shot);const auto &frame=runtime.InspectionFrame();const auto latest=Snapshot::LatestTickSnapshot();const auto stats=runtime.Statistics();
		if(!latest || frame.source!=latest || !runtime.ReadyForPresent() || stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
		if(this->phase==2) {
			const auto viewport=GetNativeStrategyViewport();const float aspect=float(frame.extent.drawable_width)/frame.extent.drawable_height;const auto camera=GetStrategyCameraState(aspect);OriginalNeed(viewport && camera,"gallery camera missing");
			const Backend::LogicalPoint anchor{viewport->logical.left+viewport->logical.width*.5,viewport->logical.top+viewport->logical.height*.5};
			HandleStrategyPointer(StrategyPointerAction::RotateBegin,anchor,*viewport,{Backend::PointerConsumer::World});
			HandleStrategyPointer(StrategyPointerAction::Drag,{anchor.x-4*(225.-camera->yaw),anchor.y-4*(35-camera->pitch)},*viewport,{Backend::PointerConsumer::World});HandleStrategyPointer(StrategyPointerAction::End,anchor,*viewport,{Backend::PointerConsumer::World});
			Vec3 at{TileX(target.tile)+target.w/2,TileHeight(target.tile)*World3D::Coordinate::HEIGHT_SCALE,TileY(target.tile)+target.h/2};float size=std::max(target.w,target.h)*.75f;
			if(target.name.starts_with("effect-") && target.h==2)size=3.2f;
			if(target.vehicle!=VehicleID::Invalid()){const auto *v=Vehicle::Get(target.vehicle);at={v->x_pos/16.f,v->z_pos/8.f*World3D::Coordinate::HEIGHT_SCALE,v->y_pos/16.f};size=1.6f;}
			OriginalNeed(CenterOnSelectionBounds(Bounds3{{at.x-size/2,at.y,at.z-size/2},{at.x+size/2,at.y+.3f+target.extra,at.z+size/2}},aspect),"gallery framing rejected");this->phase=3;this->drained=false;this->present=witness.present_sequence;return false;
		}
		const auto viewport=GetNativeStrategyViewport();const auto camera=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;
		if(!camera || camera->matrices.view_projection.values!=frame.camera.view_projection.values)return false;
		if(!this->drained){OriginalNeed(bool(driver.world3d_runtime_owner->WaitIdle()),"gallery fence drain failed");this->drained=true;this->present=witness.present_sequence;return false;}
		OriginalCapture(driver,("gallery-"+target.name+".png").c_str());
		this->phase=2;this->present=witness.present_sequence;return ++this->shot==this->targets.size();
	}
};
}
