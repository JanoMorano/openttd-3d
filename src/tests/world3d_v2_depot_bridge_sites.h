/* OpenTTD-3D, GNU GPL version 2. Native depot/low-bridge clearance fixture. */
#ifndef WORLD3D_V2_DEPOT_BRIDGE_SITES_H
#define WORLD3D_V2_DEPOT_BRIDGE_SITES_H
#include "../command_func.h"
#include "../company_base.h"
#include "../company_func.h"
#include "../rail_cmd.h"
#include "../landscape_cmd.h"
#include "../terraform_cmd.h"
#include "../tunnelbridge_cmd.h"
#include "../bridge_map.h"
#include "../signal_func.h"
#include "../world3d/scene/mesh_descriptor.h"
#include "../world3d/landscape/terrain_vertex.h"
#include "table/strings.h"
namespace World3D::TestFixture {
struct DepotBridgeSite {TileIndex depot,head;uint8_t family,direction;};
template<typename Need> std::vector<DepotBridgeSite> CreateDepotBridgeSites(Need need) {
	need(Company::IsValidID(_current_company),"low bridge fixture company missing");auto *owner=Company::Get(_current_company);AutoRestoreBackup funds(owner->money,Money{1'000'000'000});AutoRestoreBackup types(owner->avail_railtypes,RailTypes{RAILTYPE_RAIL,RAILTYPE_ELECTRIC,RAILTYPE_MONO,RAILTYPE_MAGLEV});
	{
		AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup actor(_current_company,CompanyID{OWNER_NONE});
		need(ExtractCommandCost(Command<Commands::ClearArea>::Do(DoCommandFlag::Execute,TileXY(110,173),TileXY(80,80),false)).Succeeded(),"low bridge clear failed");
		const auto level=ExtractCommandCost(Command<Commands::LevelLand>::Do(DoCommandFlag::Execute,TileXY(110,173),TileXY(80,80),false,LevelMode::Level));need(level.Succeeded() || level.GetErrorMessage()==STR_ERROR_ALREADY_LEVELLED,"low bridge level failed");
		for(unsigned row=0;row<16;++row)for(unsigned height=0;height<2;++height)for(unsigned head:{90u,102u})for(unsigned y=0;y<2;++y)for(unsigned x=0;x<2;++x)
			need(ExtractCommandCost(Command<Commands::TerraformLand>::Do(DoCommandFlag::Execute,TileXY(head+x,90+row*5+y),SLOPE_N,true)).Succeeded(),"low bridge corner raise failed");
	}
	std::vector<DepotBridgeSite> sites;
	for(uint8_t family=0;family<4;++family)for(uint8_t direction=0;direction<4;++direction) {
		const unsigned y=90+5*(family*4+direction);const auto depot=TileXY(96,y),head=TileXY(90,y),end=TileXY(102,y);
		need(IsTileFlat(depot),"low bridge depot is not flat");need(Command<Commands::BuildRailDepot>::Do(DoCommandFlag::Execute,depot,static_cast<RailType>(family),static_cast<DiagDirection>(direction)).Succeeded(),"low bridge native depot failed");
		need(Command<Commands::BuildBridge>::Do({},end,head,TransportType::Rail,BridgeType{0},RAILTYPE_RAIL,INVALID_ROADTYPE).Succeeded(),"low bridge native query denied");
		need(Command<Commands::BuildBridge>::Do(DoCommandFlag::Execute,end,head,TransportType::Rail,BridgeType{0},RAILTYPE_RAIL,INVALID_ROADTYPE).Succeeded(),"low bridge native execute denied");
		need(GetBridgeHeight(head)-GetTileMaxZ(depot)==3,"native bridge is not exactly three levels above depot");sites.push_back({depot,head,family,direction});
	}
	UpdateSignalsInBuffer();return sites;
}
template<typename Need> size_t CheckDepotBridgeSeparation(const Scene::MeshDescriptor &depot,const Landscape::TerrainMesh &bridge,uint32_t x,uint32_t y,Need need) {
	size_t checked=0;need(depot.indices.size()%36==0,"depot is not a sequence of closed voxel cuboids");
	const auto bounds=[&](size_t box){auto minimum=depot.positions[depot.indices[box]],maximum=minimum;for(size_t c=1;c<36;++c){const auto p=depot.positions[depot.indices[box+c]];minimum={std::min(minimum.x,p.x),std::min(minimum.y,p.y),std::min(minimum.z,p.z)};maximum={std::max(maximum.x,p.x),std::max(maximum.y,p.y),std::max(maximum.z,p.z)};}return std::pair{minimum,maximum};};
	const auto [floor_min,floor_max]=bounds(0);
	need(floor_min.x==x && floor_min.z==y && floor_max.x==x+1 && floor_max.z==y+1 && floor_min.y==depot.bounds.min.y && floor_max.y==floor_min.y+1.f/32,"first depot cuboid is not the native full-tile ground plinth");
	for(size_t face=0;face<bridge.faces.size();++face) {
		if(bridge.faces[face].role!=Landscape::SurfaceRole::Bridge || bridge.faces[face].x!=x || bridge.faces[face].y!=y)continue;++checked;
		auto low=bridge.vertices[bridge.indices[face*3]].position,high=low;
		for(unsigned c=1;c<3;++c){const auto p=bridge.vertices[bridge.indices[face*3+c]].position;low={std::min(low.x,p.x),std::min(low.y,p.y),std::min(low.z,p.z)};high={std::max(high.x,p.x),std::max(high.y,p.y),std::max(high.z,p.z)};}
		// Whole-model bounds include air above the full-tile ground plinth.
		// Test each occupied closed cuboid, never that empty bounding volume.
		// Original pillar flags allow the common ground/floor support joint.
		// Only that verified1unit plinth is excluded, never walls or roof.
		for(size_t box=36;box<depot.indices.size();box+=36) {
			const auto [minimum,maximum]=bounds(box);
			if(low.x<maximum.x && high.x>minimum.x && low.y<maximum.y && high.y>minimum.y && low.z<maximum.z && high.z>minimum.z) {
				const auto why="bridge triangle ["+std::to_string(low.x)+","+std::to_string(low.y)+","+std::to_string(low.z)+";"+std::to_string(high.x)+","+std::to_string(high.y)+","+std::to_string(high.z)+"] crosses occupied depot cuboid ["+std::to_string(minimum.x)+","+std::to_string(minimum.y)+","+std::to_string(minimum.z)+";"+std::to_string(maximum.x)+","+std::to_string(maximum.y)+","+std::to_string(maximum.z)+"]";need(false,why.c_str());
			}
		}
	}
	return checked;
}
}
#endif
