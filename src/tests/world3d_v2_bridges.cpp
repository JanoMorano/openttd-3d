/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/bridge_presenter.h"
#include "../world3d/snapshot/snapshot_builder.h"
#include "../world3d/snapshot/content_hash.h"
#include "../world3d/picking/ray_geometry.h"
#include "../world3d/landscape/terrain_mesher.h"
#include "../bridge.h"
#include "../bridge_map.h"
#include "../tunnelbridge_map.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../landscape.h"
#include "../rail.h"
#include "../world3d/snapshot/openttd_world_source.h"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../settings_type.h"
#include "../core/backup_type.hpp"
#include <filesystem>
#include <fstream>
#include <thread>
#include "world3d_v2_info_fixture.h"
#include "world3d_v2_bridge_fixture.h"
#include "../core/pool_type.hpp"
using namespace World3D;
namespace {
class SpanSource final:public Snapshot::WorldSource {
public:
	unsigned length=3,type=0,axis=0,transport=0,family=0;bool tram=false,tunnel=false,enabled=true;uint8_t ground=4;
	uint32_t Width() const override{return 128;}uint32_t Height() const override{return 128;}uint64_t Revision() const override{return 1;}
	Snapshot::EntitySnapshot ReadEntities() const override{return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress address) const override {
		Snapshot::ChunkSnapshot out;
		const unsigned ex=4+(axis?0:length+1),ey=4+(axis?length+1:0);const auto key=[](unsigned x,unsigned y){return RenderObjectKey{RenderObjectCategory::Tile,y*128+x,1};};
		Snapshot::RouteSpan span;span.start=4*128+4;span.end=ey*128+ex;span.height=tunnel?4:5;span.type=type;span.transport=transport;span.direction=axis?1:2;span.rail_type=transport?255:family;span.road_type=transport && !tram?0:63;span.tram_type=tram?1:63;span.pillars=15;span.tunnel=tunnel;
		for(unsigned y=address.y*16?address.y*16-1:0;y<std::min(128u,address.y*16+17);++y)for(unsigned x=address.x*16?address.x*16-1:0;x<std::min(128u,address.x*16+17);++x) {
			Snapshot::TerrainRecord tile{key(x,y),x,y};tile.tile_class=Snapshot::TileClass::Clear;tile.base_height=ground;tile.ground=Snapshot::GroundClass::Grass;tile.density=3;
			Snapshot::InfrastructureRecord f{tile.key,x,y};
			if(enabled && ((x==4 && y==4) || (x==ex && y==ey))) {tile.tile_class=Snapshot::TileClass::TunnelBridge;f.portal=span;if(x==ex && y==ey){std::swap(f.portal.start,f.portal.end);f.portal.direction=axis?3:0;}f.rail_type=span.rail_type;f.road_type=span.road_type;f.tram_type=span.tram_type;}
			else if(enabled && !tunnel && (axis?x==4 && y>4 && y<ey:y==4 && x>4 && x<ex))f.overhead=span;
			if(f.portal.start!=UINT32_MAX && tunnel)out.structures.push_back({tile.key,x,y,Snapshot::StructureClass::TunnelPortal,0,f.portal.direction});
			out.terrain.push_back(tile);out.infrastructure.push_back(f);out.devices.push_back({tile.key,x,y});
		}
		return out;
	}
};
Frontend::BridgeAppearance BridgeArt()
{
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/bridges/base.vox.json");REQUIRE(file);
	const auto art=Frontend::ReadBridgeAppearance(std::string{std::istreambuf_iterator<char>(file),{}});REQUIRE(art);return art.Value();
}
bool SurfaceAt(const Landscape::TerrainMesh &mesh,float x,float z,float height)
{
	for(size_t face=0;face<mesh.faces.size();++face)if(!mesh.faces[face].wall) {
		const auto hit=Picking::RayTriangle({{x,100,z},{0,-1,0}},mesh.vertices[mesh.indices[face*3]].position,mesh.vertices[mesh.indices[face*3+1]].position,mesh.vertices[mesh.indices[face*3+2]].position);
		if(hit && std::abs(hit->point.y-height)<=1.f/32)return true;
	}
	return false;
}
}
TEST_CASE("W42-004 base bridge appearance is explicit for13 native styles")
{
	const auto art=BridgeArt();const std::array<Frontend::BridgeForm,13> expected{Frontend::BridgeForm::Wood,Frontend::BridgeForm::Slab,Frontend::BridgeForm::Truss,Frontend::BridgeForm::Suspension,Frontend::BridgeForm::Suspension,Frontend::BridgeForm::Suspension,Frontend::BridgeForm::Cantilever,Frontend::BridgeForm::Cantilever,Frontend::BridgeForm::Cantilever,Frontend::BridgeForm::Girder,Frontend::BridgeForm::Tube,Frontend::BridgeForm::Tube,Frontend::BridgeForm::Tube};
	CHECK(art.forms==expected);CHECK_FALSE(Frontend::ReadBridgeAppearance("{}"));
}
TEST_CASE("W42-004 authored tunnel openings are not covered by diagnostic actor cubes")
{
	SpanSource source;source.tunnel=true;source.ground=5;Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},1);REQUIRE(root);
	const auto legacy=Picking::BuildInspectionProxyActors(*root),authored=Picking::BuildInspectionProxyActors(*root,true);REQUIRE(legacy);REQUIRE(authored);CHECK(legacy->size()==2);CHECK(authored->empty());
}
TEST_CASE("W42-004 all base bridge styles join native road tram and four rail route levels")
{
	const auto art=BridgeArt();Frontend::RoadAppearance roads;for(auto &c:roads.colours)c={100,100,100,255};roads.extended=true;Frontend::RailAppearance rails;for(auto &f:rails.colours)for(auto &c:f)c={150,150,150,255};
	for(unsigned type=0;type<13;++type)for(unsigned axis=0;axis<2;++axis)for(unsigned mode=0;mode<6;++mode) {
		SpanSource source;source.type=type;source.length=type==1 || type==9?2:3;source.axis=axis;source.transport=mode>=4;source.family=mode%4;source.tram=mode==5;
		Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},1);REQUIRE(root);const auto input=Landscape::AssembleLandscapeChunk(root,{0,0});REQUIRE(input);
		const auto mesh=Frontend::BuildVoxelStructures(*input,art,roads,rails);REQUIRE(mesh);REQUIRE_FALSE(mesh->indices.empty());REQUIRE(Landscape::TerrainDescriptor(*mesh));
		const float lift=mode==4?.0625f:mode==5?.109375f:mode==2?.25f:mode==3?.125f:.171875f;
		for(unsigned i=0;i<16;++i) {
			const float along=4+(i+.5f)/16,across=4+(mode==5?.3125f:mode<2?.5f+2.5f/32:.5f);const float height=1+(i+.5f)/64+lift;
			CAPTURE(type,axis,mode,i);CHECK(SurfaceAt(*mesh,axis?across:along,axis?along:across,height));
		}
		for(float along:{5.0001f,5.5f,5+source.length-.0001f}){const float across=4+(mode==5?.3125f:mode<2?.5f+2.5f/32:.5f);CHECK(SurfaceAt(*mesh,axis?across:along,axis?along:across,1.25f+lift));}
	}
}
TEST_CASE("W42-004 original bridge bounds remain authoritative")
{
	ResetBridges();AutoRestoreBackup year(TimerGameCalendar::year,TimerGameCalendar::Year{2050});AutoRestoreBackup limit(_settings_game.construction.max_bridge_length,uint16_t(64));
	const std::array<unsigned,13> minimum{0,0,0,2,3,3,3,3,3,0,2,2,2},maximum{64,2,5,10,64,64,7,8,9,2,64,64,64};
	for(unsigned type=0;type<13;++type){CAPTURE(type);CHECK(CheckBridgeAvailability(type,minimum[type]).Succeeded());CHECK(CheckBridgeAvailability(type,maximum[type]).Succeeded());CHECK(CheckBridgeAvailability(type,maximum[type]+1).Failed());if(minimum[type])CHECK(CheckBridgeAvailability(type,minimum[type]-1).Failed());}
}
TEST_CASE("W42-004 portal and overhead route metadata independently contribute to snapshot hash")
{
	Snapshot::InfrastructureRecord base;const auto before=Snapshot::HashRecords(std::vector{base});auto portal=base;portal.portal.start=7;auto overhead=base;overhead.overhead.start=7;
	CHECK(Snapshot::HashRecords(std::vector{portal})!=before);CHECK(Snapshot::HashRecords(std::vector{overhead})!=before);
}
TEST_CASE("W42-004 tunnel floors continue between both native portals while terrain has real openings")
{
	const auto art=BridgeArt();Frontend::RoadAppearance roads;Frontend::RailAppearance rails;
	for(unsigned axis=0;axis<2;++axis) {
		SpanSource source;source.tunnel=true;source.ground=5;source.axis=axis;Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},1);const auto input=Landscape::AssembleLandscapeChunk(root,{0,0});REQUIRE(input);
		const auto mesh=Frontend::BuildVoxelStructures(*input,art,roads,rails);REQUIRE(mesh);CHECK(SurfaceAt(*mesh,axis?4.578125f:6.5f,axis?6.5f:4.578125f,1.171875f));
		const auto raw=Landscape::BuildTerrain(input->Terrain(),input->Key(),input->Width(),input->Height(),input->Foundations());REQUIRE(raw);REQUIRE(SurfaceAt(*raw,4.5f,4.5f,1.25f));
		const auto masked=Frontend::MaskVoxelTunnelPortals(*input,*raw);REQUIRE(masked);CHECK_FALSE(SurfaceAt(*masked,4.5f,4.5f,1.25f));
		CHECK(SurfaceAt(*masked,axis?4.0625f:4.5f,axis?4.5f:4.0625f,1.25f));CHECK(SurfaceAt(*masked,6.5f,6.5f,1.25f));REQUIRE(Landscape::TerrainDescriptor(*masked));
	}
}
TEST_CASE("W42-004 owned bridge ramps agree with original vehicle height for19 slopes two axes and both ends")
{
	Map::Allocate(64,64);ResetBridges();ResetRailTypes();const auto art=BridgeArt();Frontend::RailAppearance rails;
	Snapshot::SourceCaptureContext context;context.revision=1;for(auto tile:Map::Iterate())context.generations[{RenderObjectCategory::Tile,static_cast<TileIndex>(tile).base()}]=1;
	for(uint8_t slope:{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30})for(unsigned axis=0;axis<2;++axis) {
		for(auto tile:Map::Iterate()){ClearBridgeMiddle(tile);if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,8);}
		const auto start=TileXY(8,8),end=TileXY(axis?8:12,axis?12:8);
		for(auto head:{start,end}){const std::array corners{head+TileDiffXY(1,0),head+TileDiffXY(1,1),head+TileDiffXY(0,1),head};for(unsigned c=0;c<4;++c)SetTileHeight(corners[c],8+GetSlopeZInCorner(static_cast<Slope>(slope),static_cast<Corner>(c)));}
		MakeRailBridgeRamp(start,OWNER_NONE,0,axis?DiagDirection::SE:DiagDirection::SW,RAILTYPE_RAIL);MakeRailBridgeRamp(end,OWNER_NONE,0,axis?DiagDirection::NW:DiagDirection::NE,RAILTYPE_RAIL);
		for(unsigned i=1;i<4;++i)SetBridgeMiddle(TileXY(axis?8:8+i,axis?8+i:8),axis?Axis::Y:Axis::X);
		Snapshot::SnapshotBuilder builder;Snapshot::OpenTTDWorldSource source(context);const auto root=builder.BuildAfterTick(source,{},{},{},1);const auto input=Landscape::AssembleLandscapeChunk(root,{0,0});REQUIRE(input);
		const auto mesh=Frontend::BuildVoxelStructures(*input,art,Frontend::RoadAppearance{},rails);REQUIRE(mesh);
		for(auto head:{start,end})for(unsigned step=0;step<16;++step) {
			const unsigned px=TileX(head)*16+(axis?9:step),py=TileY(head)*16+(axis?step:9);
			const float native=GetSlopePixelZ(px,py,true)/32.f+.171875f;CAPTURE(slope,axis,head,step);
			CHECK(SurfaceAt(*mesh,px/16.f,py/16.f,native));
		}
		const auto &middle=*std::ranges::find(input->Foundations(),uint32_t((axis?10:8)*64+(axis?8:10)),[](const auto &f){return f.key.authoritative_id;});
		CHECK(middle.overhead.start==start.base());CHECK(middle.overhead.end==end.base());CHECK(middle.overhead.height==GetBridgeHeight(start));CHECK(middle.overhead.pillars==15);
	}
}
TEST_CASE("W42-004 native command prepared bridge and tunnel fixture", "[.world3d-ni]")
{
	AutoRestoreBackup settings(_settings_game);InfoFixture fixture;
	struct Cleanup{~Cleanup(){Snapshot::StopTickSnapshotSource();PoolBase::Clean(PoolType::Normal);}}cleanup;
	const auto sites=PrepareBridgeSites([](bool value,const std::string &why){INFO(why);REQUIRE(value);});REQUIRE(sites.size()==14);
	const auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);const auto art=BridgeArt();
	const auto before=InfoMapBytes();
	for(unsigned i=0;i<sites.size();++i) {
		const auto tile=sites[i];const auto input=Landscape::AssembleLandscapeChunk(root,{TileX(tile)/16,TileY(tile)/16});REQUIRE(input);
		const auto &f=*std::ranges::find(input->Foundations(),tile.base(),[](const auto &f){return f.key.authoritative_id;});
		CHECK(f.portal.start==tile.base());CHECK(f.portal.end==GetOtherTunnelBridgeEnd(tile).base());CHECK(f.portal.tunnel==(i==13));
		const auto mesh=Frontend::BuildVoxelStructures(*input,art,Frontend::RoadAppearance{},Frontend::RailAppearance{});REQUIRE(mesh);REQUIRE(Landscape::TerrainDescriptor(*mesh));
	}
	CHECK(InfoMapBytes()==before);
}
TEST_CASE("W42-004 native minimum and maximum bridge lengths have no core or chunk seam gaps")
{
	const auto art=BridgeArt();const std::array<unsigned,13> minimum{0,0,0,2,3,3,3,3,3,0,2,2,2},maximum{64,2,5,10,64,64,7,8,9,2,64,64,64};
	for(unsigned type=0;type<13;++type)for(unsigned axis=0;axis<2;++axis)for(unsigned length:{minimum[type],maximum[type]}) {
		SpanSource source;source.type=type;source.axis=axis;source.length=length;Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},1);REQUIRE(root);
		for(unsigned chunk=0;chunk<=(length+5)/16;++chunk) {
			const auto input=Landscape::AssembleLandscapeChunk(root,{axis?0:chunk,axis?chunk:0});REQUIRE(input);const auto mesh=Frontend::BuildVoxelStructures(*input,art,Frontend::RoadAppearance{},Frontend::RailAppearance{});REQUIRE(mesh);
			for(unsigned tile=std::max(5u,chunk*16);tile<std::min(5+length,chunk*16+16);++tile)for(float offset:{.0001f,.5f,.9999f}){CAPTURE(type,axis,length,tile,offset);CHECK(SurfaceAt(*mesh,axis?4.578125f:tile+offset,axis?tile+offset:4.578125f,1.421875f));}
		}
	}
}
TEST_CASE("W42-004 actual cached terrain heals a removed tunnel aperture and bridge art changes only infrastructure")
{
	SpanSource source;source.tunnel=true;source.ground=5;Snapshot::SnapshotBuilder builder;auto root=builder.BuildAfterTick(source,{},{},{},1);REQUIRE(root);const auto art=BridgeArt();
	const CameraDomain domain{{{0,0,0},{128,8,128}},1};auto state=InitialCameraState(domain);REQUIRE(state);state->target={6,1,4};state->distance=8;const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));
	Landscape::RoadPainter structures{[art](const auto &input)->std::optional<Landscape::RoadProxy>{const auto mesh=Frontend::BuildVoxelStructures(input,art,Frontend::RoadAppearance{},Frontend::RailAppearance{});if(!mesh)return {};return Landscape::RoadProxy{*mesh,{}};},Landscape::RoadProxyMaterial()};
	Landscape::LandscapeScene scene(backend,root,256,[](const auto &input,const auto &raw,uint8_t){return Frontend::MaskVoxelTunnelPortals(input,raw);},{},{},structures);
	for(unsigned i=0;i<30000;++i){REQUIRE(scene.Update(root,*camera));const auto s=scene.Statistics();if(s.render_batches && s.ready_batches==s.render_batches && !s.pending_jobs)break;std::this_thread::sleep_for(std::chrono::milliseconds(1));}
	REQUIRE(scene.Statistics().ready_batches==scene.Statistics().render_batches);
	const std::array<Snapshot::WorldDirtyEvent,1> dirty{{{Snapshot::DirtyCategory::Terrain,Snapshot::TileDirtyRectangle{4,4,5,1}}}};
	for(unsigned edit=0;edit<3;++edit) {
		const auto before=scene.Statistics();if(edit==0)source.tunnel=false;if(edit==1)source.type=2;if(edit==2)source.enabled=false;
		root=builder.BuildAfterTick(source,dirty,{},{},1);REQUIRE(root);REQUIRE(scene.UpdateEdits(root,*camera));const auto after=scene.Statistics();CHECK(after.component_builds[2]==before.component_builds[2]+1);
		if(edit==1){CHECK(after.component_builds[0]==before.component_builds[0]);CHECK(after.component_uploads[0]==before.component_uploads[0]);}
		for(unsigned part:{1u,3u})CHECK(after.component_builds[part]==before.component_builds[part]);
		bool found=false;for(const auto &batch:scene.View())if(Landscape::Contains(batch.batch,{0,0})){found=true;CHECK(SurfaceAt(*batch.geometry[0],4.5f,4.5f,1.25f));if(edit==2)CHECK(batch.geometry[2]->indices.empty());else CHECK_FALSE(batch.geometry[2]->indices.empty());}CHECK(found);
	}
	REQUIRE(scene.Clear());REQUIRE(backend.Shutdown());
}
