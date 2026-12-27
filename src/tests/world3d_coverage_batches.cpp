/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/landscape_build.h"
#include "../world3d/landscape/terrain_semantics.h"
#include <set>
#include <bit>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
namespace {
class BatchSource final : public Snapshot::WorldSource {
public:
	uint32_t Width() const override {return 32;} uint32_t Height() const override {return 32;} uint64_t Revision() const override {return 1;}
	Snapshot::EntitySnapshot ReadEntities() const override {return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress key) const override {
		Snapshot::ChunkSnapshot out; const auto bounds=BuildChunkBounds(key,32,32);
		for(int64_t y=std::max(int64_t{0},bounds->apron.y0);y<std::min(int64_t{32},bounds->apron.y1);++y)for(int64_t x=std::max(int64_t{0},bounds->apron.x0);x<std::min(int64_t{32},bounds->apron.x1);++x) {
			Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,uint32_t(y*32+x),0x123456789ULL},uint32_t(x),uint32_t(y)}; t.tile_class=Snapshot::TileClass::Clear;t.ground=Snapshot::GroundClass::Grass;t.density=3;
			Snapshot::InfrastructureRecord f{t.key,t.x,t.y};
			if(x==15 && y==15) {t.tile_class=Snapshot::TileClass::Water;t.water=Snapshot::WaterClass::Sea;}
			if(x==16 && y==15) {t.tile_class=Snapshot::TileClass::Road;f.road_bits=10;f.road_type=0;}
			if(x==15 && y==16) {t.tile_class=Snapshot::TileClass::Trees;t.tree_ground=Snapshot::TreeGroundClass::Grass;t.tree_density=3;out.vegetation.push_back({t.key,t.x,t.y,4,0,3});}
			if(x==16 && y==16) {t.slope=1;t.base_height=1;f.surface_slope=1;f.surface_base_height=1;}
			out.terrain.push_back(t);out.infrastructure.push_back(f);out.devices.push_back({t.key,t.x,t.y});
		}
		return out;
	}
};
}
TEST_CASE("W09-034 full-map and partial mandatory coverage fit bounded deterministic hierarchy")
{
	for(const auto [width,height]:{std::pair{512u,512u},{1024u,1024u},{97u,65u},{16u,16u},{1u,33u}})for(bool partial:{false,true}) {
		const uint32_t columns=(width+15)/16,rows=(height+15)/16;std::vector<VisibleChunk> wanted;
		for(uint32_t y=0;y<rows;++y)for(uint32_t x=0;x<columns;++x)if(!partial || (x+y)%3==0)wanted.push_back({{x,y},true,double(x*x+y*y)});
		for(size_t budget:{64u,256u}) {
			const auto batches=SelectCoverageBatches(wanted,width,height,budget);REQUIRE(batches);CHECK(batches->size()<=budget);std::vector<size_t> cover(columns*rows);
			for(const auto &b:*batches) {CHECK(b.span>0);CHECK(std::has_single_bit(b.span));CHECK(b.origin.x<columns);CHECK(b.origin.y<rows);for(uint32_t y=b.origin.y;y<std::min(b.origin.y+b.span,rows);++y)for(uint32_t x=b.origin.x;x<std::min(b.origin.x+b.span,columns);++x)++cover[y*columns+x];}
			for(const auto &v:wanted)CHECK(cover[v.key.y*columns+v.key.x]==1);for(auto n:cover)CHECK(n<=1);
			if(!wanted.empty()) {const auto &first=wanted.front();const auto leaf=std::find_if(batches->begin(),batches->end(),[&](const auto &b){return Contains(b,first.key);});REQUIRE(leaf!=batches->end());CHECK(leaf->span==1);}
			auto reversed=wanted;std::reverse(reversed.begin(),reversed.end());CHECK(SelectCoverageBatches(reversed,width,height,budget)==batches);
		}
	}
	const std::vector<VisibleChunk> empty;const auto none=SelectCoverageBatches(empty,512,512);REQUIRE(none);CHECK(none->empty());
	CHECK_FALSE(SelectCoverageBatches(empty,0,512));CHECK_FALSE(SelectCoverageBatches(empty,4097,512));CHECK_FALSE(SelectCoverageBatches(empty,512,512,63));
	std::vector<VisibleChunk> bad{{{32,0},true,0}};CHECK_FALSE(SelectCoverageBatches(bad,512,512));bad={{{0,0},true,0},{{0,0},true,1}};CHECK_FALSE(SelectCoverageBatches(bad,512,512));bad={{{0,0},true,NAN}};CHECK_FALSE(SelectCoverageBatches(bad,512,512));
}
TEST_CASE("W09-034 owned exact batch retains every component and actual full face identity")
{
	BatchSource source;auto root=[&] {Snapshot::SnapshotBuilder builder;return builder.BuildAfterTick(source,{},{},{},9);}();std::atomic<uint64_t> epoch{9};Scene::WorkCancellation cancel{{},epoch,9};std::weak_ptr<const Snapshot::WorldSnapshot> owner=root;
	const auto batch=BuildLandscapeBatch(root,{{0,0},2},cancel);REQUIRE(batch);REQUIRE(batch->chunks.size()==4);CHECK(batch->world_epoch==9);CHECK(batch->revision==root->revision);root.reset();CHECK_FALSE(owner.expired());
	size_t water_faces=0,road_faces=0,trees=0;std::set<RenderObjectKey> terrain_owners;
	for(const auto &chunk:batch->chunks) {
		REQUIRE(chunk.terrain.state==TerrainBuildState::Ready);REQUIRE(chunk.terrain.geometry);REQUIRE(chunk.terrain.descriptor);CHECK(Scene::ValidateMeshDescriptor(*chunk.terrain.descriptor));const auto input=AssembleLandscapeChunk(batch->source,chunk.terrain.key);REQUIRE(input);
		const auto top=BuildTerrain(input->Terrain(),input->Key(),32,32,input->Foundations()),skirts=BuildTerrainSkirts(input->Terrain(),input->Key(),32,32,input->Foundations());REQUIRE(top);REQUIRE(skirts);CHECK(chunk.terrain.geometry->faces.size()==top->faces.size()+skirts->faces.size());
		size_t triangle=0;for(const auto *mesh:{&*top,&*skirts})for(size_t i=0;i<mesh->faces.size();++i,++triangle)for(size_t j=0;j<3;++j) {const auto expected=mesh->vertices[mesh->indices[i*3+j]].position,actual=chunk.terrain.geometry->vertices[chunk.terrain.geometry->indices[triangle*3+j]].position;CHECK(actual.x==expected.x);CHECK(actual.y==expected.y);CHECK(actual.z==expected.z);}
		for(const auto &face:chunk.terrain.geometry->faces) {CHECK(face.owner==RenderObjectKey{RenderObjectCategory::Tile,face.y*32+face.x,0x123456789ULL});CHECK(face.x/16==chunk.terrain.key.x);CHECK(face.y/16==chunk.terrain.key.y);terrain_owners.insert(face.owner);}
		for(size_t f=0;f<chunk.terrain.geometry->faces.size();++f)for(size_t j=0;j<3;++j)CHECK(bool(chunk.terrain.geometry->vertices[chunk.terrain.geometry->indices[f*3+j]].material&TerrainWallRegion)==chunk.terrain.geometry->faces[f].wall);
		const auto semantics=TerrainSemantics(*chunk.terrain.geometry,*chunk.terrain.descriptor,Scene::MaterialDescriptor{});REQUIRE(semantics);
		water_faces+=chunk.water.faces.size();road_faces+=chunk.roads.faces.size();trees+=chunk.trees.Count();CHECK(chunk.unsupported_roads.empty());
		const auto colour=chunk.terrain.descriptor->colours.front();CHECK(colour[1]>colour[0]);CHECK(colour[1]>colour[2]);
	}
	CHECK(terrain_owners.size()==1023);CHECK(water_faces==2);CHECK(road_faces==6);CHECK(trees==4);
	for(int component=0;component<3;++component) {const auto merged=MergeLandscapeTerrain(batch->chunks,component);size_t face=0;for(const auto &c:batch->chunks) {const auto &part=component==0?*c.terrain.geometry:component==1?c.water:c.roads;for(size_t f=0;f<part.faces.size();++f,++face) {REQUIRE(face<merged.faces.size());CHECK(merged.faces[face]==part.faces[f]);for(size_t j=0;j<3;++j) {REQUIRE(face*3+j<merged.indices.size());REQUIRE(merged.indices[face*3+j]<merged.vertices.size());const auto &actual=merged.vertices[merged.indices[face*3+j]],&expected=part.vertices[part.indices[f*3+j]];CHECK(std::bit_cast<std::array<uint32_t,8>>(actual)==std::bit_cast<std::array<uint32_t,8>>(expected));}}}CHECK(merged.faces.size()==face);CHECK(merged.indices.size()==face*3);const auto descriptor=TerrainDescriptor(merged);REQUIRE(descriptor);CHECK(Scene::ValidateMeshDescriptor(*descriptor));}
	epoch=10;CHECK_FALSE(BuildLandscapeBatch(batch->source,{{0,0},2},cancel));epoch=9;CHECK_FALSE(BuildLandscapeBatch(batch->source,{{1,0},2},cancel));CHECK_FALSE(BuildLandscapeBatch({},{{0,0},2},cancel));
}
TEST_CASE("W09-034 worker source admission rejects mixed foundation payload and epoch")
{
	BatchSource source;Snapshot::SnapshotBuilder builder;const auto root=builder.BuildAfterTick(source,{},{},{},9);const auto input=AssembleLandscapeChunk(root,{0,0});REQUIRE(input);TerrainBuildTicket ticket;ticket.key={0,0};ticket.width=ticket.height=32;ticket.world_epoch=9;ticket.revision=1;ticket.build_id=1;ticket.input=root->chunks->at({0,0});std::atomic<uint64_t> epoch{9};Scene::WorkCancellation cancel{{},epoch,9};
	const auto valid=BuildLandscapeChunk(*input,ticket,cancel);REQUIRE(valid);
	ticket.input.infrastructure=std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(*ticket.input.infrastructure);CHECK_FALSE(BuildLandscapeChunk(*input,ticket,cancel));
	ticket.input=root->chunks->at({0,0});epoch=10;Scene::WorkCancellation other{{},epoch,10};CHECK_FALSE(BuildLandscapeChunk(*input,ticket,other));
}
