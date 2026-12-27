/* OpenTTD-3D, GNU GPL version 2. Owner terrain lookup and authored geometry controls. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/town_presenter.h"
#include "../world3d/frontend/industry_presenter.h"
#include "../world3d/frontend/object_presenter.h"
#include "../world3d/snapshot/content_hash.h"
#include "../world3d/picking/ray_geometry.h"
#include <bit>
#include <filesystem>
#include <fstream>
#include "../safeguards.h"
using namespace World3D;
namespace {
enum class LookupFamily {Town,Industry,Object};
class LookupSource final : public Snapshot::WorldSource {
public:
	LookupFamily family;bool apron;
	LookupSource(LookupFamily family,bool apron):family(family),apron(apron){}
	uint32_t Width() const override{return 64;}
	uint32_t Height() const override{return 64;}
	uint64_t Revision() const override{return 1;}
	Snapshot::EntitySnapshot ReadEntities() const override{return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress address) const override{
		Snapshot::ChunkSnapshot out;const int pad=this->apron?1:0;
		for(int y=std::max(0,int(address.y*16)-pad);y<std::min(64,int(address.y*16+16)+pad);++y)for(int x=std::max(0,int(address.x*16)-pad);x<std::min(64,int(address.x*16+16)+pad);++x){
			Snapshot::TerrainRecord tile{{RenderObjectCategory::Tile,uint32_t(y*64+x),1},uint32_t(x),uint32_t(y)};tile.base_height=4;tile.slope=1;tile.tile_class=Snapshot::TileClass::Clear;
			const bool industry=this->family==LookupFamily::Industry,object=this->family==LookupFamily::Object;
			const bool occupied=industry?y==15 && (x==15 || x==17):x>=15 && x<15+(object?2:1) && y>=15 && y<17;
			if(occupied)tile.tile_class=industry?Snapshot::TileClass::Industry:object?Snapshot::TileClass::Object:Snapshot::TileClass::House;
			if(occupied && uint32_t(x)/16==address.x && uint32_t(y)/16==address.y && (industry || (x==15 && y==15))){
				Snapshot::StructureRecord s{{industry?RenderObjectCategory::Industry:object?RenderObjectCategory::Object:RenderObjectCategory::House,7,9},uint32_t(x),uint32_t(y)};
				s.kind=industry?Snapshot::StructureClass::Industry:object?Snapshot::StructureClass::Object:Snapshot::StructureClass::House;s.type_id=industry?2:object?4:7;s.orientation=0;s.construction_state=3;s.owner=16;
				if(industry)s.industry_gfx=11;else{s.footprint_x=object?2:1;s.footprint_y=2;if(object)s.animation_frame=4;}out.structures.push_back(s);
			}out.terrain.push_back(tile);
		}
		return out;
	}
};
auto LookupRoot(LookupFamily family,bool apron=true){LookupSource source(family,apron);Snapshot::SnapshotBuilder builder;return builder.BuildAfterTick(source,{},{},{},1);}
template <typename Reader> auto LookupArt(const char *name,Reader reader){std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/structures"/name);REQUIRE(file);const auto art=reader(std::string{std::istreambuf_iterator<char>(file),{}});REQUIRE(art);return art.Value();}
struct LookupArtwork {
	Frontend::TownAppearance town=LookupArt("towns.vox.json",Frontend::ReadTownAppearance);
	Frontend::IndustryAppearance industry=LookupArt("industries.vox.json",Frontend::ReadIndustryAppearance);
	Frontend::ObjectAppearance object=LookupArt("objects.vox.json",Frontend::ReadObjectAppearance);
	std::optional<std::vector<Frontend::FacilityModel>> Build(const Snapshot::WorldSnapshot &root,LookupFamily family) const{
		Frontend::GeometryView view;view.forced_lod=1;
		if(family==LookupFamily::Town)return Frontend::BuildVoxelTowns(root,this->town,view);
		if(family==LookupFamily::Industry)return Frontend::BuildVoxelIndustries(root,this->industry,view);
		Frontend::ObjectPalette palette;palette.fill({1,1,1,1});return Frontend::BuildVoxelObjects(root,this->object,palette,view);
	}
};
template <typename T> void LookupBits(const T &a,const T &b){CHECK(std::bit_cast<std::array<std::byte,sizeof(T)>>(a)==std::bit_cast<std::array<std::byte,sizeof(T)>>(b));}
template <typename T> void LookupStream(const std::vector<T> &a,const std::vector<T> &b){REQUIRE(a.size()==b.size());for(size_t i=0;i<a.size();++i)LookupBits(a[i],b[i]);}
void LookupSame(const Frontend::FacilityModel &a,const Frontend::FacilityModel &b){
	CHECK(a.key==b.key);CHECK(a.inspection_key==b.inspection_key);CHECK(a.x==b.x);CHECK(a.y==b.y);CHECK(a.signature==b.signature);
	LookupStream(a.mesh.positions,b.mesh.positions);LookupStream(a.mesh.normals,b.mesh.normals);LookupStream(a.mesh.tangents,b.mesh.tangents);LookupStream(a.mesh.uv0,b.mesh.uv0);LookupStream(a.mesh.colours,b.mesh.colours);LookupStream(a.mesh.company_mask,b.mesh.company_mask);CHECK(a.mesh.indices==b.mesh.indices);LookupBits(a.mesh.bounds,b.mesh.bounds);
}
}

TEST_CASE("W44-010 authored terrain lookup preserves canonical cross chunk shapes and joined industry"){
	const LookupArtwork art;
	for(const auto family:{LookupFamily::Town,LookupFamily::Industry,LookupFamily::Object}){
		CAPTURE(family);const auto owner=LookupRoot(family,false),apron=LookupRoot(family);REQUIRE(owner);REQUIRE(apron);const auto hash=Snapshot::HashContent(*apron);
		const auto expected=art.Build(*owner,family),actual=art.Build(*apron,family);REQUIRE(expected);REQUIRE(actual);REQUIRE(expected->size()==(family==LookupFamily::Object?5u:3u));REQUIRE(actual->size()==expected->size());
		for(size_t i=0;i<actual->size();++i){LookupSame((*actual)[i],(*expected)[i]);REQUIRE(Scene::ValidateMeshDescriptor((*actual)[i].mesh));}
		if(family==LookupFamily::Industry){const auto upper=std::ranges::find_if(*actual,[](const auto &model){return model.key.category==RenderObjectCategory::Industry;});REQUIRE(upper!=actual->end());CHECK(upper->x==15);CHECK(upper->y==15);CHECK(upper->mesh.bounds.min.x<16);CHECK(upper->mesh.bounds.max.x>17);for(size_t i=0;i<upper->mesh.indices.size();i+=3)CHECK_FALSE(Picking::RayTriangle({{16.5f,10,15.5f},{0,-1,0}},upper->mesh.positions[upper->mesh.indices[i]],upper->mesh.positions[upper->mesh.indices[i+1]],upper->mesh.positions[upper->mesh.indices[i+2]]));}
		CHECK(Snapshot::HashContent(*apron)==hash);
	}
}

TEST_CASE("W44-010 authored terrain lookup rejects missing owner despite retained apron copy"){
	const LookupArtwork art;
	for(const auto family:{LookupFamily::Town,LookupFamily::Industry,LookupFamily::Object}){
		CAPTURE(family);const auto root=LookupRoot(family);REQUIRE(root);REQUIRE(art.Build(*root,family));auto changed=*root;auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*root->chunks);
		const uint32_t x=15,y=family==LookupFamily::Industry?15:16;const Snapshot::ChunkAddress owner{x/16,y/16};bool apron_copy=false;for(const auto &[address,chunk]:*chunks)if(address!=owner)for(const auto &tile:*chunk.terrain)apron_copy|=tile.x==x && tile.y==y;REQUIRE(apron_copy);
		auto terrain=std::make_shared<std::vector<Snapshot::TerrainRecord>>(*chunks->at(owner).terrain);std::erase_if(*terrain,[&](const auto &tile){return tile.x==x && tile.y==y;});chunks->at(owner).terrain=terrain;changed.chunks=chunks;CHECK_FALSE(art.Build(changed,family));
	}
}

TEST_CASE("W44-010 authored terrain lookup keeps distant domain and invalid structure rejection"){
	const LookupArtwork art;
	for(const auto family:{LookupFamily::Town,LookupFamily::Industry,LookupFamily::Object})for(unsigned failure=0;failure<3;++failure){
		CAPTURE(family,failure);const auto root=LookupRoot(family);REQUIRE(root);auto changed=*root;auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*root->chunks);auto &distant=chunks->at({3,3});
		if(failure==0)distant.terrain.reset();else if(failure==1)distant.structures.reset();else{auto rows=std::make_shared<std::vector<Snapshot::StructureRecord>>(*distant.structures);auto invalid=root->chunks->at({0,0}).structures->front();invalid.x=invalid.y=55;invalid.key.authoritative_id=999;invalid.type_id=UINT32_MAX;rows->push_back(invalid);distant.structures=rows;}
		changed.chunks=chunks;CHECK_FALSE(art.Build(changed,family));
	}
	const auto root=LookupRoot(LookupFamily::Industry);REQUIRE(root);auto mixed=*root;auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*root->chunks);auto rows=std::make_shared<std::vector<Snapshot::StructureRecord>>(*chunks->at({1,0}).structures);REQUIRE(rows->size()==1);rows->front().type_id=3;chunks->at({1,0}).structures=rows;mixed.chunks=chunks;CHECK_FALSE(art.Build(mixed,LookupFamily::Industry));
}
