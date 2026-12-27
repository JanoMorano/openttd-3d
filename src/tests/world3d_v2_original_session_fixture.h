/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/* Plays: builds, digs, tears down and moves the camera in a seeded random order while every step asks for the building preview. No physical focus. */
namespace {
struct OriginalSessionProbe {
	unsigned step=0,built=0,previews=0,limit=600;uint32_t state=1;uint64_t present=0;Point centre{64,64};
	std::set<std::string> problems;World3D::UI::NativeConstructionPresenter presenter;
	uint32_t Next(uint32_t range) {this->state^=this->state<<13;this->state^=this->state>>17;this->state^=this->state<<5;return this->state%range;}
	TileIndex Near(unsigned reach) {
		const auto at=[&](int c,uint32_t size){return uint32_t(std::clamp<int>(c+int(this->Next(2*reach+1))-int(reach),1,int(size)-3));};
		const uint32_t x=at(this->centre.x,Map::SizeX()),y=at(this->centre.y,Map::SizeY());return TileXY(x,y);
	}
	void Do() {
		/* As the native tools: only the demolition tools may clear what stands in the way. */
		const DoCommandFlags run{DoCommandFlag::Execute,DoCommandFlag::Auto},clear{DoCommandFlag::Execute};const auto tile=this->Near(7);const auto to=TileXY(std::min<uint32_t>(TileX(tile)+this->Next(6),Map::SizeX()-3),std::min<uint32_t>(TileY(tile)+this->Next(6),Map::SizeY()-3));
		const Axis axis=Axis(this->Next(2));const DiagDirection way=DiagDirection(this->Next(4));const RailType rail=RailType(this->Next(4));const auto wide=uint8_t(1+this->Next(7)),longer=uint8_t(1+this->Next(7));
		const auto done=[&](const CommandCost &cost){this->built+=cost.Succeeded();};
		switch(this->Next(22)) {
			case 0:case 1:done(Command<Commands::BuildRailStation>::Do(run,tile,rail,axis,wide,longer,STAT_CLASS_DFLT,uint16_t(this->Next(2)),StationID::Invalid(),true));break;
			case 2:done(Command<Commands::RemoveFromRailStation>::Do(run,to,tile,this->Next(2)));break;
			case 3:for(unsigned i=0;i<8;++i)done(Command<Commands::BuildRail>::Do(run,this->Near(5),rail,Track(this->Next(6)),false));break;
			case 4:for(unsigned i=0;i<8;++i){const auto at=TileXY(std::min<uint32_t>(TileX(tile)+i,Map::SizeX()-3),TileY(tile));done(Command<Commands::BuildRail>::Do(run,at,rail,Track::X,false));if(i%2)done(Command<Commands::BuildSignal>::Do(run,at,Track::X,SignalType(this->Next(6)),SignalVariant(this->Next(2)),false,false,false,SignalType::Block,SignalType::Block,0,0));}break;
			case 5:done(Command<Commands::BuildRailDepot>::Do(run,tile,rail,way));break;
			case 6:for(unsigned i=0;i<8;++i)done(Command<Commands::BuildRoad>::Do(run,TileXY(TileX(tile),std::min<uint32_t>(TileY(tile)+i,Map::SizeY()-3)),ROAD_Y,this->Next(4)?ROADTYPE_ROAD:ROADTYPE_TRAM,{},TownID::Invalid()));break;
			case 7:done(Command<Commands::BuildRoadStop>::Do(run,tile,1,1,RoadStopType(this->Next(2)),this->Next(2),way,ROADTYPE_ROAD,ROADSTOP_CLASS_DFLT,0,StationID::Invalid(),true));break;
			case 8:done(Command<Commands::BuildRoadDepot>::Do(run,tile,ROADTYPE_ROAD,way));break;
			case 9:case 10:case 11:done(std::get<0>(Command<Commands::LevelLand>::Do(run,to,tile,this->Next(2),LevelMode(this->Next(3)))));break;
			case 12:done(Command<Commands::PlantTree>::Do(run,to,tile,TREE_INVALID,false));break;
			case 13:done(std::get<0>(Command<Commands::ClearArea>::Do(clear,to,tile,false)));break;
			case 14:done(Command<Commands::BuildCanal>::Do(run,to,tile,WaterClass::Canal,false));break;
			case 15:done(Command<Commands::BuildLock>::Do(run,tile));break;
			case 16:done(Command<Commands::BuildDock>::Do(run,tile,StationID::Invalid(),true));break;
			case 17:done(Command<Commands::BuildShipDepot>::Do(run,tile,axis));break;
			case 18:done(Command<Commands::BuildAirport>::Do(run,tile,uint8_t(this->Next(9)),0,StationID::Invalid(),true));break;
			case 19:{const bool on_rail=this->Next(2);const auto end=axis==Axis::X?TileXY(TileX(to),TileY(tile)):TileXY(TileX(tile),TileY(to));done(Command<Commands::BuildBridge>::Do(run,end,tile,on_rail?TransportType::Rail:TransportType::Road,uint8_t(this->Next(13)),on_rail?rail:INVALID_RAILTYPE,on_rail?INVALID_ROADTYPE:ROADTYPE_ROAD));break;}
			case 20:{const bool on_rail=this->Next(2);for(unsigned i=0;i<60;++i){const auto cost=Command<Commands::BuildTunnel>::Do(run,this->Near(12),on_rail?TransportType::Rail:TransportType::Road,on_rail?rail:INVALID_RAILTYPE,on_rail?INVALID_ROADTYPE:ROADTYPE_ROAD);done(cost);if(cost.Succeeded())break;}break;}
			default:done(Command<Commands::LandscapeClear>::Do(clear,tile));break;
		}
		UpdateSignalsInBuffer();
	}
	void Preview(VideoDriver_Cocoa &driver) {
		using namespace World3D;using namespace World3D::Frontend;const auto &frame=driver.world3d_landscape_runtime->InspectionFrame();if(!frame.source || frame.source->world_epoch!=driver.world3d_landscape_runtime->Epoch())return;
		std::vector<PresentedPickTriangle> facets;auto meshes=frame.meshes;for(const auto &part:frame.indexed_terrain)meshes.push_back(part.mesh);
		for(const auto &mesh:meshes)for(size_t face=0;face<mesh->faces.size();++face)if(!mesh->faces[face].wall) {
			const auto &source=mesh->faces[face];PresentedPickTriangle triangle;triangle.key=source.owner;triangle.tile={source.x,source.y};triangle.layer=Picking::PickLayer::Terrain;
			for(unsigned c=0;c<3;++c)triangle.positions[c]=mesh->vertices[mesh->indices[face*3+c]].position;facets.push_back(triangle);
		}
		const auto a=this->Near(7),b=this->Near(7);const Picking::PickTile p{TileX(a),TileY(a)},q{TileX(b),TileY(b)};
		FacilityIntent station;station.start=station.end=p;station.axis=uint8_t(this->Next(2));station.width=uint8_t(1+this->Next(7));station.height=uint8_t(1+this->Next(7));station.type=uint8_t(this->Next(4));station.coverage=FacilityCoverage{-4,-4,8,8};
		auto remove=station;remove.operation=FacilityOperation::RemoveRailStation;remove.end=q;
		const std::array<ConstructionAction,5> actions{LevelIntent{p,q,bool(this->Next(2)),LevelAction(this->Next(3))},ClearIntent{p,q},station,remove,WaterIntent{p,q}};
		for(const auto &action:actions) {
			const auto result=this->presenter.Query({frame.source->world_epoch,_local_company.base(),action},{frame.generation,frame.source->revision,frame.source->world_epoch},facets);++this->previews;
			if(!result && this->problems.insert(std::string(result.GetError().DebugMessage())+" kind "+std::to_string(action.index())).second){std::printf("Session preview problem step %u kind %zu: %s\n",this->step,action.index(),std::string(result.GetError().DebugMessage()).c_str());std::fflush(stdout);}
		}
	}
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		_cursor.in_window=false;_cursor.pos={0,0};
		if(const auto viewport=GetNativeStrategyViewport()){AutoRestoreBackup smoothing(_settings_client.gui.world3d_camera_smoothing,false);auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;AdvanceStrategyNavigation(.05,false,focus,*viewport);MarkWholeScreenDirty();}
		World3DRuntimeFrameWitness witness{};std::string error;OriginalNeed(driver.world3d_runtime_owner && driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);
		if(witness.present_sequence<=this->present)return false;
		this->present=witness.present_sequence;AutoRestoreBackup company(_current_company,_local_company);
		if(this->step==0) {
			CloseNonVitalWindows();ResetObjectToPlace();if(const char *seed=std::getenv("WORLD3D_SESSION_SEED"))this->state=uint32_t(std::atoi(seed));if(const char *steps=std::getenv("WORLD3D_SESSION_STEPS"))this->limit=unsigned(std::atoi(steps));
			for(unsigned i=0;i<4;++i)Company::Get(_local_company)->avail_railtypes.Set(RailType(i));Company::Get(_local_company)->avail_roadtypes.Set(ROADTYPE_ROAD);Company::Get(_local_company)->avail_roadtypes.Set(ROADTYPE_TRAM);
			std::printf("Session seed %u map %ux%u\n",this->state,Map::SizeX(),Map::SizeY());std::fflush(stdout);
		}
		Company::Get(_local_company)->money=INT64_C(4000000000);
		if(this->step%12==0) {
			this->centre={int(4+this->Next(Map::SizeX()-8)),int(4+this->Next(Map::SizeY()-8))};const auto &frame=driver.world3d_landscape_runtime->InspectionFrame();
			const float x=float(this->centre.x),z=float(this->centre.y),h=TileHeight(TileXY(this->centre.x,this->centre.y))*Coordinate::HEIGHT_SCALE,r=float(3+this->Next(20));
			if(frame.extent.drawable_height)CenterOnSelectionBounds({{x-r,h,z-r},{x+r,h+1,z+r}},float(frame.extent.drawable_width)/frame.extent.drawable_height);
		}
		this->Do();this->Preview(driver);
		if(this->step%250==0) {
			World3DResourceCounts counts{};OriginalNeed(driver.world3d_runtime_owner->GetResourceCounts(counts,error),error);const auto stats=driver.world3d_landscape_runtime->Statistics();
			std::printf("Session step %u meshes %zu materials %zu objects %zu batches %zu\n",this->step,size_t(counts.meshes),size_t(counts.materials),size_t(counts.objects),size_t(stats.render_batches));std::fflush(stdout);
		}
		if(++this->step<this->limit)return false;
		std::printf("Session steps %u built %u previews %u problems %zu\n",this->step,this->built,this->previews,this->problems.size());std::fflush(stdout);
		OriginalNeed(this->problems.empty(),"building preview would stop the 3D view: "+(this->problems.empty()?std::string{}:*this->problems.begin()));OriginalNeed(this->built>this->limit/4,"session built too little");return true;
	}
};
}
