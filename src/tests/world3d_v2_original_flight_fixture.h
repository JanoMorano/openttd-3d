/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/* A plane and a helicopter bought by the player fly between two airports and the 3D world keeps drawing them. No physical focus. */
#include "../aircraft.h"
#include "../order_base.h"
#include "../order_cmd.h"
#include "../station_cmd.h"
namespace {
struct OriginalFlightProbe {
	unsigned phase=0;
	uint64_t present=0,started=0;
	std::vector<StationID> airports;
	std::vector<VehicleID> bought;

	void Build() {
		CloseNonVitalWindows();ResetObjectToPlace();
		AutoRestoreBackup company(_current_company,_local_company);const auto run=DoCommandFlag::Execute;auto *own=Company::Get(_local_company);own->money=INT64_C(4000000000);
		for(uint32_t y=4;y+8<Map::SizeY() && this->airports.size()<2;++y)for(uint32_t x=4;x+8<Map::SizeX() && this->airports.size()<2;++x) {
			const auto tile=TileXY(x,y);if(TileHeight(tile)<1)continue; // The sea floods the lowest land and takes the hangar away.
			if(!this->airports.empty() && DistanceManhattan(tile,Station::Get(this->airports[0])->xy)<14)continue;
			if(Command<Commands::BuildAirport>::Do({},tile,AT_SMALL,0,NEW_STATION,true).Failed() || Command<Commands::BuildAirport>::Do(run,tile,AT_SMALL,0,NEW_STATION,true).Failed())continue;
			this->airports.push_back(GetStationIndex(tile));
		}
		OriginalNeed(this->airports.size()==2,"no room for two airports");
		for(const bool helicopter:{false,true}) {
			for(const auto *e:Engine::IterateType(VehicleType::Aircraft)) {
				if(((e->VehInfo<AircraftVehicleInfo>().subtype&AIR_CTOL)==0)!=helicopter || (e->VehInfo<AircraftVehicleInfo>().subtype&AIR_FAST))continue;
				Engine::Get(e->index)->company_avail.Set(_local_company);
				const auto built=Command<Commands::BuildVehicle>::Do(run,Station::Get(this->airports[0])->airport.GetHangarTile(0),e->index,false,INVALID_CARGO,ClientID::Invalid);if(std::get<0>(built).Failed())continue;
				const auto id=std::get<1>(built);
				for(unsigned stop=0;stop<2;++stop){Order order;order.MakeGoToStation(this->airports[1-stop]);order.SetStopLocation(OrderStopLocation::FarEnd);OriginalNeed(Command<Commands::InsertOrder>::Do(run,id,VehicleOrderID(stop),order).Succeeded(),"the aircraft takes no orders");}
				OriginalNeed(Command<Commands::StartStopVehicle>::Do(run,id,false).Succeeded(),"the aircraft does not start");
				this->bought.push_back(id);break;
			}
		}
		OriginalNeed(this->bought.size()==2,"no plane or no helicopter can be bought");
		Command<Commands::Pause>::Do(run,PauseMode::Normal,false);
	}
	bool Tick(VideoDriver_Cocoa &driver) {
		using namespace World3D;
		if(_game_mode!=GameMode::Normal || HasModalProgress() || !driver.world3d_landscape_runtime)return false;
		_cursor.in_window=false;_cursor.pos={0,0};
		World3DRuntimeFrameWitness witness{};std::string error;OriginalNeed(driver.world3d_runtime_owner->GetLastPresentWitness(witness,error),error);
		if(witness.present_sequence<=this->present+1)return false;
		if(this->phase==0){this->Build();this->phase=1;this->present=witness.present_sequence;return false;}
		OriginalNeed(Aircraft::IsValidID(this->bought[0]) && Aircraft::IsValidID(this->bought[1]),"an aircraft is gone");
		unsigned flying=0;for(const auto id:this->bought){const auto *v=Aircraft::Get(id);flying+=!v->vehstatus.Test(VehState::Hidden) && v->z_pos>GetSlopePixelZ(v->x_pos,v->y_pos)+40;}
		if(this->phase==1) {
			if(flying<2)return false;
			this->phase=2;this->started=witness.present_sequence;return false;
		}
		if(witness.present_sequence<this->started+30)return false;
		const auto viewport=GetNativeStrategyViewport();const auto &frame=driver.world3d_landscape_runtime->InspectionFrame();OriginalNeed(viewport.has_value(),"the 3D view is gone");
		std::set<RenderObjectKey> drawn;for(const auto &facet:frame.ObjectFacets())drawn.insert(facet.render_key);
		if(this->phase==2) {
			const auto *v=Aircraft::Get(this->bought[1]);const Vec3 at{v->x_pos/16.f,v->z_pos/8.f*Coordinate::HEIGHT_SCALE,v->y_pos/16.f};
			OriginalNeed(CenterOnSelectionBounds({{at.x-1,at.y-.5f,at.z-1},{at.x+1,at.y+.5f,at.z+1}},float(frame.extent.drawable_width)/frame.extent.drawable_height),"the aircraft cannot be framed");
			AutoRestoreBackup company(_current_company,_local_company);Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true);
			this->phase=3;this->started=witness.present_sequence;return false;
		}
		const auto *v=Aircraft::Get(this->bought[1]);OriginalCapture(driver,"flight.png");
		OriginalNeed(drawn.contains(Snapshot::CurrentSourceKey(RenderObjectCategory::Vehicle,v->index.base())),"the flying helicopter is not drawn"); // Its rotor takes no clicks, so it is only in the picture.
		return true;
	}
};
}
