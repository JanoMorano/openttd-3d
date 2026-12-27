/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/frontend/rail_presenter.h"
#include "../world3d/snapshot/openttd_world_source.h"
#include "../world3d/picking/ray_geometry.h"
#include "../rail_map.h"
#include "../rail.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../landscape.h"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/frontend/road_presenter.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include "../world3d/world3d.h"
#include "../viewport_func.h"
#include "../openttd.h"
#include "../core/backup_type.hpp"
#include <filesystem>
#include <fstream>
#include <thread>
using namespace World3D;
namespace {
Frontend::RailAppearance RailArt()
{
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/rail/base.vox.json");REQUIRE(file);
	const auto art=Frontend::ReadRailAppearance(std::string{std::istreambuf_iterator<char>(file),{}});REQUIRE(art);return art.Value();
}
class RailSource final:public Snapshot::WorldSource {
public:
	uint8_t bits=1,type=0;
	uint32_t Width() const override{return 1;} uint32_t Height() const override{return 1;} uint64_t Revision() const override{return 1;}
	Snapshot::EntitySnapshot ReadEntities() const override{return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress) const override {
		Snapshot::ChunkSnapshot out;Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,0,1},0,0};t.tile_class=Snapshot::TileClass::Railway;t.base_height=4;
		Snapshot::InfrastructureRecord f{t.key,0,0};f.rail_bits=this->bits;f.rail_type=this->type;
		out.terrain.push_back(t);out.infrastructure.push_back(f);out.devices.push_back({t.key,0,0});return out;
	}
};
auto Rails(const RailSource &source,const Frontend::RailAppearance &art)
{
	Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},1);
	const auto input=Landscape::AssembleLandscapeChunk(root,{0,0});REQUIRE(input);return Frontend::BuildVoxelRails(*input,art);
}
bool TopHit(const Landscape::TerrainMesh &mesh,float x,float z)
{
	for(size_t i=0;i<mesh.faces.size();++i)if(!mesh.faces[i].wall && Picking::RayTriangle({{x,3,z},{0,-1,0}},mesh.vertices[mesh.indices[3*i]].position,mesh.vertices[mesh.indices[3*i+1]].position,mesh.vertices[mesh.indices[3*i+2]].position))return true;
	return false;
}
}
TEST_CASE("W42-001 all64 native track masks preserve exact four edge connections in four families")
{
	const auto art=RailArt();
	// Native X/Y and N/S/W/E corner paths, in tile x/z, independent of camera.
	const std::array<uint8_t,6> edges{10,5,9,6,3,12};
	const std::array<std::pair<float,float>,4> points{{{.5f,.0001f},{.9999f,.5f},{.5f,.9999f},{.0001f,.5f}}};
	for(uint8_t family=0;family<4;++family)for(uint8_t mask=0;mask<64;++mask) {
		RailSource source;source.bits=mask;source.type=family;const auto mesh=Rails(source,art);REQUIRE(mesh);
		uint8_t expected=0;for(unsigned bit=0;bit<6;++bit)if(mask&(1<<bit))expected|=edges[bit];
		for(unsigned edge=0;edge<4;++edge){CAPTURE(family,mask,edge);CHECK(TopHit(*mesh,points[edge].first,points[edge].second)==bool(expected&(1<<edge)));}
		if(mask) {REQUIRE(Landscape::TerrainDescriptor(*mesh));bool bottom=false,side=false;
			for(const auto &v:mesh->vertices){CHECK(v.tint[3]==255);const auto n=Landscape::UnpackTerrainNormal(v.normal);REQUIRE(n);bottom|=n->y<-.9f;side|=std::abs(n->y)<.1f;}
			CHECK(bottom);CHECK(side);
		}else CHECK(mesh->indices.empty());
	}
}
TEST_CASE("W42-001 individual native tracks do not invent a connection through tile centre")
{
	const auto art=RailArt();
	for(uint8_t bit=0;bit<6;++bit) {RailSource source;source.bits=1<<bit;const auto mesh=Rails(source,art);REQUIRE(mesh);CAPTURE(bit);CHECK(TopHit(*mesh,.5f,.5f)==(bit<2));}
}
TEST_CASE("W42-001 electric monorail and maglev remain distinct volumes")
{
	const auto art=RailArt();const std::array<float,4> expected{.171875f,.875f,.25f,.1875f};
	for(uint8_t type=0;type<4;++type) {RailSource source;source.type=type;const auto mesh=Rails(source,art);REQUIRE(mesh);
		float high=0;for(const auto &v:mesh->vertices)high=std::max(high,v.position.y);CAPTURE(type);CHECK(high==Approx(1+expected[type]));
	}
}
TEST_CASE("W42-001 malformed rail appearance and invalid native topology fail closed")
{
	const auto art=RailArt();RailSource source;source.bits=64;CHECK_FALSE(Rails(source,art));source.bits=1;source.type=255;CHECK_FALSE(Rails(source,art));
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/rail/base.vox.json");REQUIRE(file);const auto valid=nlohmann::json::parse(file);
	for(unsigned mutation=0;mutation<4;++mutation){auto bad=valid;if(mutation==0)bad["colours"][1][2][3]=0;if(mutation==1)bad["voxel_size"]=.5;if(mutation==2)bad["colours"].erase(bad["colours"].begin());if(mutation==3)bad["colours"][0][0][0]=-1;CHECK_FALSE(Frontend::ReadRailAppearance(bad.dump()));}
	CHECK_FALSE(Frontend::ReadRailAppearance("{}"));CHECK_FALSE(Frontend::ReadRailAppearance("not json"));
}
TEST_CASE("W42-001 electric overhead supports actually reach each native running wire")
{
	const auto art=RailArt();const std::array<std::pair<float,float>,6> attachment{{{.5f,.5f},{.5f,.5f},{.25f,.25f},{.75f,.75f},{.75f,.25f},{.25f,.75f}}};
	for(unsigned bit=0;bit<6;++bit){RailSource source;source.type=1;source.bits=1<<bit;const auto mesh=Rails(source,art);REQUIRE(mesh);const auto [x,z]=attachment[bit];
		for(const auto [px,pz]:std::array<std::pair<float,float>,3>{{{.859375f,(.109375f+z)/2},{(.859375f+x)/2,z},{x,z}}}) {
			bool supported=false;for(size_t face=0;face<mesh->faces.size();++face)if(!mesh->faces[face].wall){const auto hit=Picking::RayTriangle({{px,1.8f,pz},{0,-1,0}},mesh->vertices[mesh->indices[face*3]].position,mesh->vertices[mesh->indices[face*3+1]].position,mesh->vertices[mesh->indices[face*3+2]].position);supported|=hit && hit->distance<.07f;}
			CAPTURE(bit,px,pz);CHECK(supported);
		}
	}
}
TEST_CASE("W42-001 legal native track slope foundations support every emitted vertex")
{
	Map::Allocate(64,64);ResetRailTypes();for(auto tile:Map::Iterate()){if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,8);}
	Snapshot::SourceCaptureContext context;context.revision=1;for(auto tile:Map::Iterate())context.generations[{RenderObjectCategory::Tile,static_cast<TileIndex>(tile).base()}]=1;
	const auto art=RailArt();const auto tile=TileXY(8,8);unsigned count=0,halves=0;
	for(uint8_t slope:{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30}) {
		const std::array corners{TileXY(9,8),TileXY(9,9),TileXY(8,9),TileXY(8,8)};
		for(unsigned c=0;c<4;++c)SetTileHeight(corners[c],8+GetSlopeZInCorner(static_cast<Slope>(slope),static_cast<Corner>(c)));
		CHECK(GetTileSlope(tile)==static_cast<Slope>(slope));
		for(uint8_t bits=1;bits<64;++bits) {
			if(GetRailFoundation(static_cast<Slope>(slope),static_cast<TrackBits>(bits))==Foundation::Invalid)continue;
			for(uint8_t type=0;type<4;++type) {
				CAPTURE(slope,bits,type);MakeRailNormal(tile,OWNER_NONE,static_cast<TrackBits>(bits),static_cast<RailType>(type));
				Snapshot::OpenTTDWorldSource source(context);Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},1);const auto input=Landscape::AssembleLandscapeChunk(root,{0,0});REQUIRE(input);
				const auto mesh=Frontend::BuildVoxelRails(*input,art);REQUIRE(mesh);REQUIRE_FALSE(mesh->indices.empty());
				const auto [surface,height]=GetFoundationSlope(tile);halves+=bool(surface&SLOPE_HALFTILE);
				// Bottom vertices are literal support samples. Native pixel heights quantize to1/32world.
				for(size_t face=0;face<mesh->faces.size();++face) {
					const auto normal=Landscape::UnpackTerrainNormal(mesh->vertices[mesh->indices[face*3]].normal);REQUIRE(normal);if(normal->y>=-.1f)continue;
					Vec3 v{};for(unsigned c=0;c<3;++c){const auto p=mesh->vertices[mesh->indices[face*3+c]].position;v.x+=p.x/3;v.y+=p.y/3;v.z+=p.z/3;}
					const float x=v.x-8,z=v.z-8;
					const auto upper=[&](float px,float pz){switch((unsigned(surface)>>6)&3){case 0:return px>pz;case 1:return px+pz>=1;case 2:return px<=pz;default:return px+pz<1;}};
					float error=INFINITY;
					// Do not floor a centroid across the discontinuity into the other half.
					for(int px:{int(std::floor(x*16)),int(std::ceil(x*16))})for(int pz:{int(std::floor(z*16)),int(std::ceil(z*16))}) {
						if(IsHalftileSlope(surface) && upper(x,z)!=upper(px/16.f,pz/16.f))continue;
						const float offset=v.y-height*.25f-GetPartialPixelZ(px,pz,surface)/32.f;
						error=std::min(error,std::abs(offset));if(type==RAILTYPE_ELECTRIC)error=std::min(error,std::abs(offset-.75f));
					}
					CHECK(error<=.0625f+1e-5f);
				}
				++count;
			}
		}
	}
	CHECK(count>1000);CHECK(halves>0);
}
TEST_CASE("W42-001 rail conversion topology and removal invalidate the actual cached infrastructure only")
{
	AutoRestoreBackup mode(_game_mode,GameMode::Editor);struct Cleanup{~Cleanup(){Snapshot::StopTickSnapshotSource();Invalidate();}}cleanup;
	Snapshot::StopTickSnapshotSource();Map::Allocate(64,64);ResetRailTypes();
	for(auto tile:Map::Iterate()){if(IsInnerTile(tile))MakeClear(tile,ClearGround::Grass,3);else MakeVoid(tile);SetTileHeight(tile,4);}
	const auto tile=TileXY(16,24);MakeRailNormal(tile,OWNER_NONE,Track::X,RAILTYPE_RAIL);Invalidate();auto root=Snapshot::PublishAfterGameTick();REQUIRE(root);
	const auto art=RailArt();const CameraDomain domain{{{0,0,0},{64,4,64}},1};auto state=InitialCameraState(domain);REQUIRE(state);state->target={16,1,24};state->distance=8;
	const auto camera=BuildCameraMatrices(*state,domain);REQUIRE(camera);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));
	Landscape::RoadPainter painter{[art](const auto &input){return Frontend::BuildVoxelInfrastructure(input,Frontend::RoadAppearance{},art);},Landscape::RoadProxyMaterial()};
	const auto apron=Landscape::AssembleLandscapeChunk(root,{0,1});REQUIRE(apron);const auto neighbour=Frontend::BuildVoxelRails(*apron,art);REQUIRE(neighbour);CHECK(neighbour->indices.empty());
	Landscape::LandscapeScene scene(backend,root,256,{},{},{},painter);
	for(unsigned frame=0;frame<30000;++frame){REQUIRE(scene.Update(root,*camera));const auto s=scene.Statistics();if(s.render_batches && s.ready_batches==s.render_batches && !s.pending_jobs)break;std::this_thread::sleep_for(std::chrono::milliseconds(1));}
	REQUIRE(scene.Statistics().ready_batches==scene.Statistics().render_batches);
	for(unsigned edit=0;edit<3;++edit) {
		const auto before=scene.View();const auto counts=scene.Statistics();
		if(edit==0)SetRailType(tile,RAILTYPE_MONO);
		if(edit==1)SetTrackBits(tile,Track::Y);
		if(edit==2)MakeClear(tile,ClearGround::Grass,3);
		MarkTileDirtyByTile(tile);const auto next=Snapshot::PublishAfterGameTick();REQUIRE(next);REQUIRE(next->revision>root->revision);REQUIRE(scene.UpdateEdits(next,*camera));
		const auto after=scene.View();const auto updated=scene.Statistics();CAPTURE(edit);
		CHECK(updated.component_builds[2]==counts.component_builds[2]+1);CHECK(updated.component_uploads[2]==counts.component_uploads[2]+1);
		for(unsigned part:{0u,1u,3u}){CHECK(updated.component_builds[part]==counts.component_builds[part]);CHECK(updated.component_uploads[part]==counts.component_uploads[part]);}
		REQUIRE(after.size()==before.size());bool changed=false;
		for(size_t i=0;i<after.size();++i)if(Landscape::Contains(after[i].batch,{1,1})) {
			changed=true;CHECK(after[i].geometry[2]!=before[i].geometry[2]);
			const auto &mesh=*after[i].geometry[2];
			if(edit==2)CHECK(mesh.indices.empty());else {CHECK_FALSE(mesh.indices.empty());CHECK(TopHit(mesh,16.0001f,24.5f)==(edit==0));CHECK(TopHit(mesh,16.5f,24.0001f)==(edit==1));}
		}else CHECK(after[i].geometry[2]==before[i].geometry[2]);
		CHECK(changed);root=next;
	}
	const auto quiet=scene.Statistics();REQUIRE(scene.UpdateEdits(root,*camera));CHECK(scene.Statistics().component_uploads==quiet.component_uploads);
	REQUIRE(scene.Clear());REQUIRE(backend.Shutdown());
}
