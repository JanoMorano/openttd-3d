/* OpenTTD-3D, GNU GPL version 2. Native minimum-height coexistence fixtures. */
#ifndef WORLD3D_V2_FACILITY_BRIDGE_SITES_H
#define WORLD3D_V2_FACILITY_BRIDGE_SITES_H
#include "world3d_v2_depot_bridge_sites.h"
#include "../tunnelbridge_map.h"
#include "../station_cmd.h"
#include "../station_map.h"
#include "../newgrf_station.h"
#include "../newgrf_roadstop.h"
#include "../road_cmd.h"
#include "../water_cmd.h"
#include "../waypoint_cmd.h"
#include "../vehicle_func.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
namespace World3D::TestFixture {
enum class BridgeFacility { SmallRail, CoveredRail, RailWaypoint, Bus, Truck, RoadWaypoint, RoadDepot, TramDepot, ShipDepot, Buoy };
struct FacilityBridgeSite { TileIndex tile,head;BridgeFacility kind;uint8_t orientation,mode,axis,levels;RenderObjectKey key; };
template<typename Need> std::vector<FacilityBridgeSite> CreateFacilityBridgeSites(Need need) {
	need(Map::SizeX()==512 && Map::SizeY()==512,"facility bridge fixture needs native512map");
	need(Company::IsValidID(_current_company),"facility bridge company missing");auto *owner=Company::Get(_current_company);
	AutoRestoreBackup funds(owner->money,Money{1'000'000'000});AutoRestoreBackup types(owner->avail_roadtypes,RoadTypes{ROADTYPE_ROAD,ROADTYPE_TRAM});
	std::vector<FacilityBridgeSite> sites;
	for(auto kind:{BridgeFacility::SmallRail,BridgeFacility::CoveredRail,BridgeFacility::RailWaypoint,BridgeFacility::Bus,BridgeFacility::Truck,BridgeFacility::RoadWaypoint,BridgeFacility::RoadDepot,BridgeFacility::TramDepot,BridgeFacility::ShipDepot,BridgeFacility::Buoy}) {
		const unsigned orientations=kind==BridgeFacility::Bus || kind==BridgeFacility::Truck?6:kind==BridgeFacility::RoadDepot || kind==BridgeFacility::TramDepot?4:kind==BridgeFacility::Buoy?1:2;
		for(uint8_t direction=0;direction<orientations;++direction)for(uint8_t mode=0;mode<3;++mode) {
			const bool road_stop=kind==BridgeFacility::Bus || kind==BridgeFacility::Truck || kind==BridgeFacility::RoadWaypoint;
			if(mode && (!road_stop || ((kind==BridgeFacility::Bus || kind==BridgeFacility::Truck) && direction<4)))continue;
			for(uint8_t axis=0;axis<2;++axis)sites.push_back({INVALID_TILE,INVALID_TILE,kind,direction,mode,axis,uint8_t(kind==BridgeFacility::Buoy?1:kind==BridgeFacility::CoveredRail?5:kind==BridgeFacility::RoadDepot || kind==BridgeFacility::TramDepot || kind==BridgeFacility::ShipDepot?3:2),{}});
		}
	}
	need(sites.size()==86,"facility bridge inventory differs");
	unsigned candidate=0,empty_candidates=0,cleared_candidates=0,levelled_candidates=0;std::string last_rejection;
	for(size_t index=0;index<sites.size();++index) {
		auto &s=sites[index];
		// ClearArea/LevelLand may succeed partially. Select an actually empty
		// native cell; never assume their aggregate success removed live roads.
		for(;candidate<17*17;++candidate){const unsigned x=28+28*(candidate%17),y=28+28*(candidate/17);bool empty=true;
			for(int dy=-15;dy<=15 && empty;++dy)for(int dx=-15;dx<=15;++dx){const auto tile=TileXY(x+dx,y+dy);if(EnsureNoVehicleOnGround(tile).Failed()){empty=false;break;}}
			if(!empty)continue;++empty_candidates;AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup actor(_current_company,CompanyID{OWNER_NONE});const auto first=TileXY(x-14,y-14),last=TileXY(x+14,y+14);
			if(ExtractCommandCost(Command<Commands::ClearArea>::Do(DoCommandFlag::Execute,last,first,false)).Failed())continue;
			++cleared_candidates;
			const auto level=ExtractCommandCost(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute,last,first,false,LevelMode::Level));if(level.Failed() && level.GetErrorMessage()!=STR_ERROR_ALREADY_LEVELLED)continue;
			if(TileHeight(first)==0 && ExtractCommandCost(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute,last,first,false,LevelMode::Raise)).Failed())continue;
			++levelled_candidates;const auto height=TileHeight(first);for(int dy=-13;dy<=13 && empty;++dy)for(int dx=-13;dx<=13;++dx){const auto tile=TileXY(x+dx,y+dy);if(!IsTileType(tile,TileType::Clear) || IsBridgeAbove(tile) || !IsTileFlat(tile) || TileHeight(tile)!=height){last_rejection="tile"+std::to_string(TileX(tile))+","+std::to_string(TileY(tile))+" type"+std::to_string(to_underlying(GetTileType(tile)))+" slope"+std::to_string(GetTileSlope(tile))+" height"+std::to_string(TileHeight(tile))+" expected"+std::to_string(height);empty=false;break;}}
			if(empty){s.tile=TileXY(x,y);++candidate;break;}
		}
		need(s.tile!=INVALID_TILE,("no command-flattened empty native facility bridge cell index"+std::to_string(index)+" empty"+std::to_string(empty_candidates)+" cleared"+std::to_string(cleared_candidates)+" levelled"+std::to_string(levelled_candidates)+" last="+last_rejection).c_str());
		const auto axis=static_cast<Axis>(s.orientation&1);const auto direction=static_cast<DiagDirection>(s.orientation&3);
		const auto execute=[&](auto command){const auto query=command(DoCommandFlags{});need(query.Succeeded(),("facility bridge query kind"+std::to_string(unsigned(s.kind))+" error"+std::to_string(query.GetErrorMessage().base())).c_str());need(command(DoCommandFlag::Execute).Succeeded(),"facility bridge execution differs from query");};
		if(s.kind==BridgeFacility::Buoy || s.kind==BridgeFacility::ShipDepot)execute([&](auto flags){return Command<Commands::BuildCanal>::Do(flags,s.tile+(s.kind==BridgeFacility::ShipDepot?TileOffsByAxis(axis):TileIndexDiff{0}),s.tile,::WaterClass::Canal,false);});
		if(s.kind==BridgeFacility::SmallRail || s.kind==BridgeFacility::CoveredRail) {
			const bool covered=s.kind==BridgeFacility::CoveredRail;const auto origin=covered?s.tile+TileDiffXY(-3,-3):s.tile;
			execute([&](auto flags){return Command<Commands::BuildRailStation>::Do(flags,origin,RAILTYPE_RAIL,axis,covered?7:1,covered?7:1,STAT_CLASS_DFLT,0,NEW_STATION,true);});
			if(covered){TileIndex chosen=INVALID_TILE;unsigned distance=UINT_MAX;for(unsigned dy=0;dy<7;++dy)for(unsigned dx=0;dx<7;++dx){const auto tile=origin+TileDiffXY(dx,dy);const auto d=unsigned(std::abs(int(dx)-3)+std::abs(int(dy)-3));if(GetStationGfx(tile)>=4 && d<distance){chosen=tile;distance=d;}}need(chosen!=INVALID_TILE,"native covered station layout missing");s.tile=chosen;}
		} else if(s.kind==BridgeFacility::RailWaypoint) {
			execute([&](auto flags){return Command<Commands::BuildRail>::Do(flags,s.tile,RAILTYPE_RAIL,AxisToTrack(axis),false);});
			execute([&](auto flags){return Command<Commands::BuildRailWaypoint>::Do(flags,s.tile,axis,1,1,STAT_CLASS_WAYP,0,NEW_STATION,true);});
		} else if(s.kind==BridgeFacility::Bus || s.kind==BridgeFacility::Truck || s.kind==BridgeFacility::RoadWaypoint) {
			const bool through=s.kind==BridgeFacility::RoadWaypoint || s.orientation>=4;const auto a=s.kind==BridgeFacility::RoadWaypoint?s.orientation:s.orientation-4;
			if(through)for(auto type:{ROADTYPE_ROAD,ROADTYPE_TRAM})if(s.mode==2 || (s.mode==0 && type==ROADTYPE_ROAD) || (s.mode==1 && type==ROADTYPE_TRAM))execute([&](auto flags){return Command<Commands::BuildRoad>::Do(flags,s.tile,a?ROAD_Y:ROAD_X,type,DisallowedRoadDirections{},TownID::Invalid());});
			const auto type=s.mode==1?ROADTYPE_TRAM:ROADTYPE_ROAD;
			if(s.kind==BridgeFacility::RoadWaypoint)execute([&](auto flags){return Command<Commands::BuildRoadWaypoint>::Do(flags,s.tile,static_cast<Axis>(a),1,1,ROADSTOP_CLASS_WAYP,0,NEW_STATION,true);});
			else execute([&](auto flags){return Command<Commands::BuildRoadStop>::Do(flags,s.tile,1,1,s.kind==BridgeFacility::Bus?RoadStopType::Bus:RoadStopType::Truck,through,through?static_cast<DiagDirection>(a):direction,type,ROADSTOP_CLASS_DFLT,0,NEW_STATION,true);});
		} else if(s.kind==BridgeFacility::RoadDepot || s.kind==BridgeFacility::TramDepot)execute([&](auto flags){return Command<Commands::BuildRoadDepot>::Do(flags,s.tile,s.kind==BridgeFacility::TramDepot?ROADTYPE_TRAM:ROADTYPE_ROAD,direction);});
		else if(s.kind==BridgeFacility::ShipDepot)execute([&](auto flags){return Command<Commands::BuildShipDepot>::Do(flags,s.tile,axis);});
		else execute([&](auto flags){return Command<Commands::BuildBuoy>::Do(flags,s.tile);});
		s.key=IsTileType(s.tile,TileType::Station)?Snapshot::CurrentSourceKey(RenderObjectCategory::Station,GetStationIndex(s.tile).base()):Snapshot::CurrentSourceKey(RenderObjectCategory::Tile,(s.kind==BridgeFacility::ShipDepot?GetShipDepotNorthTile(s.tile):s.tile).base());need(s.key.IsValid(),"facility bridge identity missing");
		const auto delta=s.axis?TileDiffXY(0,9):TileDiffXY(9,0);s.head=s.tile-delta;const auto end=s.tile+delta;
		{
			AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup actor(_current_company,CompanyID{OWNER_NONE});
			for(unsigned height=1;height<s.levels;++height)for(auto head:{s.head,end})for(unsigned dy=0;dy<2;++dy)for(unsigned dx=0;dx<2;++dx){const auto corner=head+TileDiffXY(dx,dy);const auto raised=ExtractCommandCost(Command<Commands::TerraformLand>::Do(DoCommandFlag::Execute,corner,SLOPE_N,true));need(raised.Succeeded(),("facility bridge head corner raise index"+std::to_string(index)+" kind"+std::to_string(unsigned(s.kind))+" corner"+std::to_string(TileX(corner))+","+std::to_string(TileY(corner))+" height"+std::to_string(height)+" error"+std::to_string(raised.GetErrorMessage().base())).c_str());}
		}
		execute([&](auto flags){return Command<Commands::BuildBridge>::Do(flags,end,s.head,TransportType::Rail,BridgeType{0},RAILTYPE_RAIL,INVALID_ROADTYPE);});
		need(GetBridgeHeight(s.head)-GetTileMaxZ(s.tile)==s.levels,"facility bridge is not native minimum height");
	}
	UpdateSignalsInBuffer();return sites;
}
/** Flat wooden bridge primitives and authored facility boxes are closed cuboids. */
template<typename Need> size_t CheckFacilityBridgeSeparation(const Scene::MeshDescriptor &facility,const Landscape::TerrainMesh &bridge,TileIndex head,Need need) {
	need(facility.indices.size()%36==0,"facility is not closed voxel boxes");size_t checked=0;const auto owner=std::min(head.base(),GetOtherTunnelBridgeEnd(head).base());
	for(size_t face=0;face<bridge.faces.size();) {
		const auto &f=bridge.faces[face];if(f.role!=Landscape::SurfaceRole::Bridge || f.owner.authoritative_id!=owner){++face;continue;}
		need(face+12<=bridge.faces.size(),"bridge cuboid is truncated");auto low=bridge.vertices[bridge.indices[face*3]].position,high=low;
		for(size_t c=0;c<36;++c){need(bridge.faces[face+c/3].role==Landscape::SurfaceRole::Bridge && bridge.faces[face+c/3].owner==f.owner && bridge.faces[face+c/3].x==f.x && bridge.faces[face+c/3].y==f.y,"bridge cuboid ownership split");const auto p=bridge.vertices[bridge.indices[face*3+c]].position;low={std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};high={std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};}
		// Native heads may be sloped; only middle prisms overlap these facilities.
		if(TileXY(f.x,f.y)!=head && TileXY(f.x,f.y)!=GetOtherTunnelBridgeEnd(head)) {
			for(size_t c=0;c<36;++c){const auto p=bridge.vertices[bridge.indices[face*3+c]].position;need((p.x==low.x || p.x==high.x) && (p.y==low.y || p.y==high.y) && (p.z==low.z || p.z==high.z),"bridge primitive is not an axis-aligned cuboid");}++checked;
			for(size_t box=0;box<facility.indices.size();box+=36){auto minimum=facility.positions[facility.indices[box]],maximum=minimum;for(size_t c=1;c<36;++c){const auto p=facility.positions[facility.indices[box+c]];minimum={std::min(minimum.x,p.x),std::min(minimum.y,p.y),std::min(minimum.z,p.z)};maximum={std::max(maximum.x,p.x),std::max(maximum.y,p.y),std::max(maximum.z,p.z)};}
				const bool ground=minimum.y==facility.bounds.min.y && maximum.y-minimum.y<=2.f/32 && maximum.x-minimum.x==1 && maximum.z-minimum.z==1 && std::floor(minimum.x)==minimum.x && std::floor(minimum.z)==minimum.z;
				if(ground)continue; // Verified full-tile ground paving/plinth only.
				if(low.x<maximum.x && high.x>minimum.x && low.y<maximum.y && high.y>minimum.y && low.z<maximum.z && high.z>minimum.z)need(false,("bridge occupied cuboid crosses facility box"+std::to_string(box/36)+" tile"+std::to_string(f.x)+","+std::to_string(f.y)).c_str());
			}
		}
		face+=12;
	}
	return checked;
}
}
#endif
