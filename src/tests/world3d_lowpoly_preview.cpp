/* OpenTTD-3D, GNU GPL version 2. */
/* Evidence tool: writes the real town geometry of selected houses so the low-poly
   presentation can be reviewed without a physical run. Hidden tag, never part of a gate. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/town_presenter.h"
#include "../world3d/frontend/industry_presenter.h"
#include "../world3d/frontend/station_presenter.h"
#include "../world3d/frontend/bridge_presenter.h"
#include "../world3d/frontend/object_presenter.h"
#include "../world3d/frontend/road_facility_presenter.h"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/snapshot/snapshot_builder.h"
#include <sstream>
#include <tuple>
#include <filesystem>
#include <fstream>
using namespace World3D;
using namespace World3D::Frontend;
using namespace World3D::Snapshot;
namespace {
std::filesystem::path PreviewRoot(){return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();}
std::string PreviewArt(){std::ifstream file(PreviewRoot()/"assets/world3d/v2/structures/towns.vox.json");REQUIRE(file);return {std::istreambuf_iterator<char>(file),{}};}
WorldSnapshot PreviewRootSnapshot(StructureRecord s){
	WorldSnapshot r;r.width=r.height=32;r.world_epoch=r.revision=1;auto p=std::make_shared<PresentationState>();p->companies.push_back({0,1,{}});r.presentation=p;
	std::vector<TerrainRecord> terrain;
	for(unsigned y=s.y;y<s.y+s.footprint_y;++y)for(unsigned x=s.x;x<s.x+s.footprint_x;++x){TerrainRecord t;t.key={RenderObjectCategory::Tile,y*32+x,1};t.x=x;t.y=y;t.base_height=4;t.tile_class=TileClass::House;terrain.push_back(t);}
	ChunkDomains c;c.terrain=std::make_shared<const std::vector<TerrainRecord>>(terrain);
	c.structures=std::make_shared<const std::vector<StructureRecord>>(std::vector<StructureRecord>{s});
	c.infrastructure=std::make_shared<const std::vector<InfrastructureRecord>>();
	auto chunks=std::make_shared<ChunkDomainsMap>();chunks->emplace(ChunkAddress{s.x/16,s.y/16},c);r.chunks=chunks;return r;
}
}
TEST_CASE("Low-poly town preview dump","[.world3d-lowpoly-preview]"){
	const auto art=ReadTownAppearance(PreviewArt()).Value();
	std::ostringstream out;out<<"{\"colours\":[";
	for(unsigned i=0;i<32;++i){out<<(i?",":"")<<"["<<unsigned(art.colours[i][0])<<","<<unsigned(art.colours[i][1])<<","<<unsigned(art.colours[i][2])<<"]";}
	out<<"],\"houses\":[";bool first=true;
	// The review page shows every root house, not a sample: this is where the models get judged.
	for(unsigned id=0;id<110;++id){
		const auto &house=art.houses[id];if(house.root!=id)continue;
		for(unsigned stage:{3u}){
			StructureRecord s{{RenderObjectCategory::House,66,1},2,2,StructureClass::House,id};
			s.orientation=0;s.construction_state=uint8_t(stage);s.footprint_x=house.width;s.footprint_y=house.length;
			const auto models=BuildVoxelTowns(PreviewRootSnapshot(s),art);REQUIRE(models);
			size_t triangles=0;for(const auto &m:*models)triangles+=m.mesh.indices.size()/3;
			out<<(first?"":",")<<"{\"id\":"<<id<<",\"stage\":"<<stage<<",\"family\":"<<unsigned(house.family)
			   <<",\"width\":"<<unsigned(house.width)<<",\"length\":"<<unsigned(house.length)<<",\"triangles\":"<<triangles<<",\"parts\":[";first=false;
			bool part_first=true;
			for(const auto &model:*models){
				out<<(part_first?"":",")<<"{\"positions\":[";part_first=false;
				for(size_t i=0;i<model.mesh.indices.size();++i){const auto &p=model.mesh.positions[model.mesh.indices[i]];out<<(i?",":"")<<p.x<<","<<p.y<<","<<p.z;}
				out<<"],\"normals\":[";
				for(size_t i=0;i<model.mesh.indices.size();++i){const auto &n=model.mesh.normals[model.mesh.indices[i]];out<<(i?",":"")<<n.x<<","<<n.y<<","<<n.z;}
				out<<"],\"colours\":[";
				for(size_t i=0;i<model.mesh.indices.size();++i){const auto &c=model.mesh.colours[model.mesh.indices[i]];out<<(i?",":"")<<c[0]<<","<<c[1]<<","<<c[2];}
				out<<"]}";
			}
			out<<"]}";
		}
	}
	out<<"]}";
	const auto folder=PreviewRoot()/"build/v2/LOWPOLY-PROTOTYPE-20261107";std::filesystem::create_directories(folder);
	std::ofstream file(folder/"town-preview.json");REQUIRE(file);file<<out.str();REQUIRE(file.good());
	WARN("wrote "<<(folder/"town-preview.json").string());
}
namespace {
std::string PreviewRead(const char *path){std::ifstream file(PreviewRoot()/"assets/world3d/v2"/path);REQUIRE(file);return {std::istreambuf_iterator<char>(file),{}};}
WorldSnapshot PreviewFacilityRoot(StructureRecord s,TileClass kind,bool rails){
	WorldSnapshot r;r.width=r.height=32;r.world_epoch=r.revision=1;auto p=std::make_shared<PresentationState>();p->companies.push_back({0,1,{}});r.presentation=p;
	std::vector<TerrainRecord> terrain;std::vector<InfrastructureRecord> rail;
	for(unsigned y=s.y;y<s.y+s.footprint_y;++y)for(unsigned x=s.x;x<s.x+s.footprint_x;++x){
		TerrainRecord t;t.key={RenderObjectCategory::Tile,y*32+x,1};t.x=x;t.y=y;t.base_height=4;t.tile_class=kind;terrain.push_back(t);
		InfrastructureRecord i;i.key={RenderObjectCategory::Tile,y*32+x,1};i.x=x;i.y=y;i.rail_type=0;rail.push_back(i);
	}
	ChunkDomains c;c.terrain=std::make_shared<const std::vector<TerrainRecord>>(terrain);
	c.structures=std::make_shared<const std::vector<StructureRecord>>(std::vector<StructureRecord>{s});
	c.infrastructure=std::make_shared<const std::vector<InfrastructureRecord>>(rails?rail:std::vector<InfrastructureRecord>{});
	auto chunks=std::make_shared<ChunkDomainsMap>();chunks->emplace(ChunkAddress{s.x/16,s.y/16},c);r.chunks=chunks;return r;
}
template<typename Models> void PreviewWriteModels(std::ostringstream &out,const Models &models){
	out<<"\"parts\":[";bool first=true;
	for(const auto &model:models){
		out<<(first?"":",")<<"{\"positions\":[";first=false;
		for(size_t i=0;i<model.mesh.indices.size();++i){const auto &p=model.mesh.positions[model.mesh.indices[i]];out<<(i?",":"")<<p.x<<","<<p.y<<","<<p.z;}
		out<<"],\"normals\":[";
		for(size_t i=0;i<model.mesh.indices.size();++i){const auto &n=model.mesh.normals[model.mesh.indices[i]];out<<(i?",":"")<<n.x<<","<<n.y<<","<<n.z;}
		out<<"],\"colours\":[";
		for(size_t i=0;i<model.mesh.indices.size();++i){const auto &c=model.mesh.colours[model.mesh.indices[i]];out<<(i?",":"")<<c[0]<<","<<c[1]<<","<<c[2];}
		out<<"]}";
	}
	out<<"]";
}
}
TEST_CASE("Low-poly facility preview dump","[.world3d-lowpoly-preview]"){
	const auto industries=ReadIndustryAppearance(PreviewRead("structures/industries.vox.json")).Value();
	const auto rails=ReadRailFacilityAppearance(PreviewRead("facilities/rail.vox.json")).Value();
	std::ostringstream out;out<<"{\"items\":[";bool first=true;
	const auto emit=[&](const std::string &label,const auto &models){
		size_t triangles=0;for(const auto &m:models)triangles+=m.mesh.indices.size()/3;
		out<<(first?"":",")<<"{\"label\":\""<<label<<"\",\"triangles\":"<<triangles<<",";first=false;
		PreviewWriteModels(out,models);out<<"}";
	};
	for(unsigned gfx:{0u,6u,16u,32u,46u,60u,80u,100u,118u,140u,160u,174u}){
		StructureRecord s{{RenderObjectCategory::Industry,7,1},2,2,StructureClass::Industry,0};
		s.industry_gfx=uint8_t(gfx);s.construction_state=3;s.footprint_x=s.footprint_y=1;
		const auto models=BuildVoxelIndustries(PreviewFacilityRoot(s,TileClass::Industry,false),industries,GeometryView{{},0});
		REQUIRE(models);emit("industry-"+std::to_string(gfx)+" · "+industries.tiles[gfx].family,*models);
	}
	for(const auto &[label,kind,type,orientation]:std::vector<std::tuple<std::string,StructureClass,uint16_t,uint8_t>>{
		{"rail depot",StructureClass::RailDepot,0,0},{"station platform",StructureClass::Station,0,2},{"waypoint",StructureClass::Station,7,0}}){
		StructureRecord s{{kind==StructureClass::RailDepot?RenderObjectCategory::Tile:RenderObjectCategory::Station,7,1},2,2,kind,type};
		s.orientation=orientation;s.footprint_x=s.footprint_y=1;
		const auto models=BuildVoxelRailFacilities(PreviewFacilityRoot(s,TileClass::Railway,true),rails,GeometryView{{},0});
		REQUIRE(models);emit(label,*models);
	}
	out<<"]}";
	const auto folder=PreviewRoot()/"build/v2/LOWPOLY-PROTOTYPE-20261107";std::filesystem::create_directories(folder);
	std::ofstream file(folder/"facility-preview.json");REQUIRE(file);file<<out.str();REQUIRE(file.good());
	WARN("wrote "<<(folder/"facility-preview.json").string());
}
namespace {
class PreviewSpanSource final:public Snapshot::WorldSource {
public:
	unsigned length=5,type=0,axis=0;uint8_t ground=4;
	uint32_t Width() const override{return 128;}uint32_t Height() const override{return 128;}uint64_t Revision() const override{return 1;}
	Snapshot::EntitySnapshot ReadEntities() const override{return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress address) const override {
		Snapshot::ChunkSnapshot out;
		const unsigned ex=4+(axis?0:length+1),ey=4+(axis?length+1:0);
		const auto key=[](unsigned x,unsigned y){return RenderObjectKey{RenderObjectCategory::Tile,y*128+x,1};};
		Snapshot::RouteSpan span;span.start=4*128+4;span.end=ey*128+ex;span.height=5;span.type=type;span.transport=0;
		span.direction=axis?1:2;span.rail_type=0;span.road_type=63;span.tram_type=63;span.pillars=15;span.tunnel=false;
		for(unsigned y=address.y*16?address.y*16-1:0;y<std::min(128u,address.y*16+17);++y)for(unsigned x=address.x*16?address.x*16-1:0;x<std::min(128u,address.x*16+17);++x) {
			Snapshot::TerrainRecord tile{key(x,y),x,y};tile.tile_class=Snapshot::TileClass::Clear;tile.base_height=ground;tile.ground=Snapshot::GroundClass::Grass;tile.density=3;
			Snapshot::InfrastructureRecord f{tile.key,x,y};
			if((x==4 && y==4) || (x==ex && y==ey)){tile.tile_class=Snapshot::TileClass::TunnelBridge;f.portal=span;if(x==ex && y==ey){std::swap(f.portal.start,f.portal.end);f.portal.direction=axis?3:0;}f.rail_type=span.rail_type;f.road_type=span.road_type;f.tram_type=span.tram_type;}
			else if(axis?x==4 && y>4 && y<ey:y==4 && x>4 && x<ex)f.overhead=span;
			out.terrain.push_back(tile);out.infrastructure.push_back(f);out.devices.push_back({tile.key,x,y});
		}
		return out;
	}
};
}
TEST_CASE("Low-poly bridge preview dump","[.world3d-lowpoly-preview]"){
	std::ifstream art_file(PreviewRoot()/"assets/world3d/v2/bridges/base.vox.json");REQUIRE(art_file);
	const auto art=Frontend::ReadBridgeAppearance(std::string{std::istreambuf_iterator<char>(art_file),{}}).Value();
	Frontend::RoadAppearance roads;for(auto &c:roads.colours)c={100,100,100,255};roads.extended=true;
	Frontend::RailAppearance rails;for(auto &f:rails.colours)for(auto &c:f)c={150,150,150,255};
	const std::array<std::pair<unsigned,const char *>,7> families{{{0,"wood"},{1,"concrete"},{2,"truss"},{3,"suspension"},{6,"cantilever"},{9,"girder"},{10,"tube"}}};
	std::ostringstream out;out<<"{\"items\":[";bool first=true;
	for(const auto &[type,label]:families){
		PreviewSpanSource source;source.type=type;
		Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},1);REQUIRE(root);
		std::vector<Landscape::TerrainMesh> pieces;
		for(unsigned cx=0;cx<2;++cx){const auto input=Landscape::AssembleLandscapeChunk(root,{cx,0});REQUIRE(input);
			const auto mesh=Frontend::BuildVoxelStructures(*input,art,roads,rails);REQUIRE(mesh);pieces.push_back(*mesh);}
		size_t triangles=0;for(const auto &m:pieces)triangles+=m.indices.size()/3;
		out<<(first?"":",")<<"{\"label\":\""<<label<<"\",\"triangles\":"<<triangles<<",\"parts\":[";first=false;
		bool part_first=true;
		for(const auto &mesh:pieces){
			out<<(part_first?"":",")<<"{\"positions\":[";part_first=false;
			for(size_t i=0;i<mesh.indices.size();++i){const auto &p=mesh.vertices[mesh.indices[i]].position;out<<(i?",":"")<<p.x<<","<<p.y<<","<<p.z;}
			out<<"],\"colours\":[";
			for(size_t i=0;i<mesh.indices.size();++i){const auto &c=mesh.vertices[mesh.indices[i]].tint;out<<(i?",":"")<<unsigned(c[0])<<","<<unsigned(c[1])<<","<<unsigned(c[2]);}
			out<<"]}";
		}
		out<<"]}";
	}
	out<<"]}";
	const auto folder=PreviewRoot()/"build/v2/LOWPOLY-PROTOTYPE-20261107";std::filesystem::create_directories(folder);
	std::ofstream file(folder/"bridge-preview.json");REQUIRE(file);file<<out.str();REQUIRE(file.good());
	WARN("wrote "<<(folder/"bridge-preview.json").string());
}
namespace {
class PreviewRoadSource final:public Snapshot::WorldSource {
public:
	uint8_t gfx=0,mode=0;uint32_t type=3;bool depot=false;
	uint32_t Width()const override{return 64;}uint32_t Height()const override{return 64;}uint64_t Revision()const override{return 1;}
	Snapshot::EntitySnapshot ReadEntities()const override{return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress address)const override {
		Snapshot::ChunkSnapshot out;constexpr uint8_t connections[]{8,4,2,1,10,5};
		for(uint32_t y=address.y*16;y<address.y*16+16;++y)for(uint32_t x=address.x*16;x<address.x*16+16;++x) {
			Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,y*64+x,1},x,y};t.tile_class=TileClass::Clear;t.base_height=4;
			Snapshot::InfrastructureRecord road{};road.key=t.key;road.x=x;road.y=y;
			if(x==14 && y==14) {
				t.tile_class=depot?TileClass::Road:TileClass::Station;road.road_type=mode==1?63:0;road.tram_type=mode==0?63:1;
				road.road_connections=mode==1?0:gfx<6?connections[gfx]:0;road.tram_connections=mode==0?0:gfx<6?connections[gfx]:0;
				StructureRecord s{depot?t.key:RenderObjectKey{RenderObjectCategory::Station,9,17},x,y};
				s.kind=depot?StructureClass::RoadDepot:StructureClass::Station;s.type_id=uint16_t(type);s.orientation=gfx;out.structures.push_back(s);
			}
			out.terrain.push_back(t);out.infrastructure.push_back(road);
		}
		return out;
	}
};
}
TEST_CASE("Low-poly object and road stop preview dump","[.world3d-lowpoly-preview]"){
	const auto objects=ReadObjectAppearance(PreviewRead("structures/objects.vox.json")).Value();
	ObjectPalette palette;for(auto &c:palette)c={.24f,.42f,.66f,1};
	std::ifstream road_file(PreviewRoot()/"assets/world3d/v2/facilities/road.vox.json");REQUIRE(road_file);
	const auto roads=ReadRoadFacilityAppearance(std::string{std::istreambuf_iterator<char>(road_file),{}}).Value();
	std::ostringstream out;out<<"{\"items\":[";bool first=true;
	const auto emit=[&](const std::string &label,const auto &models){
		size_t triangles=0;for(const auto &m:models)triangles+=m.mesh.indices.size()/3;
		out<<(first?"":",")<<"{\"label\":\""<<label<<"\",\"triangles\":"<<triangles<<",";first=false;
		PreviewWriteModels(out,models);out<<"}";
	};
	const std::array<const char *,5> names{"vysílač","maják","socha společnosti","koupený pozemek","firemní ústředí"};
	for(unsigned id=0;id<5;++id){
		const unsigned size=id==4?2:1;
		StructureRecord s{{RenderObjectCategory::Object,7,1},2,2,StructureClass::Object,uint16_t(id)};
		s.orientation=0;s.owner=0;s.footprint_x=s.footprint_y=uint8_t(size);s.animation_frame=id==4?4:0;
		const auto models=BuildVoxelObjects(PreviewFacilityRoot(s,TileClass::Object,false),objects,palette,GeometryView{{},0});
		REQUIRE(models);emit(names[id],*models);
	}
	for(const auto &[label,depot,type,gfx]:std::vector<std::tuple<std::string,bool,uint32_t,uint8_t>>{
		{"silniční depo",true,0,0},{"zastávka autobusu",false,3,0},{"průjezdná zastávka",false,3,4},{"nákladní zastávka",false,2,0}}){
		PreviewRoadSource source;source.depot=depot;source.type=type;source.gfx=gfx;
		Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},1);REQUIRE(root);
		const auto models=BuildVoxelRoadFacilities(*root,roads,GeometryView{{},0});
		REQUIRE(models);emit(label,*models);
	}
	out<<"]}";
	const auto folder=PreviewRoot()/"build/v2/LOWPOLY-PROTOTYPE-20261107";std::filesystem::create_directories(folder);
	std::ofstream file(folder/"object-preview.json");REQUIRE(file);file<<out.str();REQUIRE(file.good());
	WARN("wrote "<<(folder/"object-preview.json").string());
}
