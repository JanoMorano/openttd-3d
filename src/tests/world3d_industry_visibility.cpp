/* OpenTTD-3D, GNU GPL version 2. Early complete-industry admission controls. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/industry_presenter.h"
#include "../world3d/snapshot/content_hash.h"
#include <bit>
#include <filesystem>
#include <fstream>
#include "../safeguards.h"
using namespace World3D;
namespace {
struct VisibleIndustrySite {uint32_t x,y,id,type=2;uint16_t gfx=11;uint8_t frame=0;};
class VisibleIndustrySource final : public Snapshot::WorldSource {
public:
	std::vector<VisibleIndustrySite> sites{{15,15,7},{17,15,7},{48,15,8}};bool missing_owner=false;
	uint32_t Width() const override{return 64;}
	uint32_t Height() const override{return 32;}
	uint64_t Revision() const override{return 1;}
	Snapshot::EntitySnapshot ReadEntities() const override{return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress address) const override{
		Snapshot::ChunkSnapshot out;
		for(uint32_t y=address.y*16;y<address.y*16+16;++y)for(uint32_t x=address.x*16;x<address.x*16+16;++x){
			Snapshot::TerrainRecord tile{{RenderObjectCategory::Tile,y*64+x,1},x,y};tile.base_height=4;tile.tile_class=Snapshot::TileClass::Clear;
			bool occupied=false;for(const auto &site:this->sites)if(site.x==x && site.y==y){
				occupied=true;tile.tile_class=Snapshot::TileClass::Industry;Snapshot::StructureRecord s{{RenderObjectCategory::Industry,site.id,9},x,y,Snapshot::StructureClass::Industry,site.type};s.industry_gfx=site.gfx;s.construction_state=3;s.animation_frame=site.frame;out.structures.push_back(s);
			}
			if(!occupied || !this->missing_owner)out.terrain.push_back(tile);
		}
		return out;
	}
};
auto VisibleIndustryRoot(const VisibleIndustrySource &source,bool transparent=false){Snapshot::SnapshotBuilder builder;Snapshot::PresentationState prefs;prefs.transparency=transparent?1u<<3:0;return builder.BuildAfterTick(source,{},{},prefs,1);}
Frontend::IndustryAppearance VisibleIndustryArt(){std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/structures/industries.vox.json");REQUIRE(file);const auto result=Frontend::ReadIndustryAppearance(std::string{std::istreambuf_iterator<char>(file),{}});REQUIRE(result);return result.Value();}
Mat4 IndustryVolume(float x0,float x1,float y0,float y1,float z0,float z1){Mat4 m;m.values={2/(x1-x0),0,0,0, 0,2/(y1-y0),0,0, 0,0,1/(z1-z0),0, -(x1+x0)/(x1-x0),-(y1+y0)/(y1-y0),-z0/(z1-z0),1};return m;}
template <typename T> void IndustryStream(const std::vector<T> &a,const std::vector<T> &b){REQUIRE(a.size()==b.size());const auto x=std::as_bytes(std::span(a)),y=std::as_bytes(std::span(b));CHECK(std::equal(x.begin(),x.end(),y.begin(),y.end()));}
void IndustrySame(const Frontend::FacilityModel &a,const Frontend::FacilityModel &b){
	CHECK(a.key==b.key);CHECK(a.inspection_key==b.inspection_key);CHECK(a.x==b.x);CHECK(a.y==b.y);CHECK(a.signature==b.signature);
	IndustryStream(a.mesh.positions,b.mesh.positions);IndustryStream(a.mesh.normals,b.mesh.normals);IndustryStream(a.mesh.tangents,b.mesh.tangents);IndustryStream(a.mesh.uv0,b.mesh.uv0);IndustryStream(a.mesh.colours,b.mesh.colours);IndustryStream(a.mesh.company_mask,b.mesh.company_mask);CHECK(a.mesh.indices==b.mesh.indices);CHECK(std::bit_cast<std::array<std::byte,sizeof(Bounds3)>>(a.mesh.bounds)==std::bit_cast<std::array<std::byte,sizeof(Bounds3)>>(b.mesh.bounds));
}
void IndustryGroup(const std::vector<Frontend::FacilityModel> &actual,const std::vector<Frontend::FacilityModel> &all,std::optional<RenderObjectKey> key={}){
	std::vector<const Frontend::FacilityModel *> expected;for(const auto &model:all)if(!key || (model.inspection_key.IsValid()?model.inspection_key:model.key)==*key)expected.push_back(&model);REQUIRE(actual.size()==expected.size());for(size_t i=0;i<actual.size();++i){IndustrySame(actual[i],*expected[i]);CHECK(Scene::ValidateMeshDescriptor(actual[i].mesh));}
}
float IndustryTop(const std::vector<Frontend::FacilityModel> &models){float top=-INFINITY;for(const auto &model:models)top=std::max(top,model.mesh.bounds.max.y);return top;}
}

TEST_CASE("W44-010 early industry visibility preserves complete joined groups and rejects disjoint volumes"){
	const auto art=VisibleIndustryArt();VisibleIndustrySource source;
	for(uint8_t lod=0;lod<3;++lod)for(bool transparent:{false,true}){
		CAPTURE(lod,transparent);const auto root=VisibleIndustryRoot(source,transparent);REQUIRE(root);const auto hash=Snapshot::HashContent(*root);Frontend::GeometryView view;view.forced_lod=lod;
		const auto all=Frontend::BuildVoxelIndustries(*root,art,view);REQUIRE(all);REQUIRE(all->size()==5);
		view.object_view_projection=IndustryVolume(80,90,0,8,0,32);const auto none=Frontend::BuildVoxelIndustries(*root,art,view);REQUIRE(none);CHECK(none->empty());
		// The middle volume intersects the joined bounds' empty gap, not either tile.
		for(const auto &matrix:{IndustryVolume(15,15.5f,0,8,15,16),IndustryVolume(16.2f,16.8f,1.1f,1.2f,15.4f,15.6f),IndustryVolume(18,19,0,8,15,16)}){
			view.object_view_projection=matrix;const auto actual=Frontend::BuildVoxelIndustries(*root,art,view);REQUIRE(actual);IndustryGroup(*actual,*all,RenderObjectKey{RenderObjectCategory::Industry,7,9});
		}
		view.object_view_projection.reset();const auto restored=Frontend::BuildVoxelIndustries(*root,art,view);REQUIRE(restored);IndustryGroup(*restored,*all);CHECK(Snapshot::HashContent(*root)==hash);
	}
}

TEST_CASE("W44-010 early industry visibility includes actual procedural overhang and tall oilrig geometry"){
	const auto art=VisibleIndustryArt();VisibleIndustrySource source;source.sites={{15,15,7,0,10,0}};const auto resting_root=VisibleIndustryRoot(source);REQUIRE(resting_root);const auto resting=Frontend::BuildVoxelIndustries(*resting_root,art);REQUIRE(resting);source.sites[0].frame=1;const auto moving_root=VisibleIndustryRoot(source);REQUIRE(moving_root);const auto moving=Frontend::BuildVoxelIndustries(*moving_root,art);REQUIRE(moving);const float low=IndustryTop(*resting),high=IndustryTop(*moving);REQUIRE(high>low+.01f);
	Frontend::GeometryView view;view.object_view_projection=IndustryVolume(15,16,low+(high-low)*.25f,low+(high-low)*.75f,15,16);
	const auto visible=Frontend::BuildVoxelIndustries(*moving_root,art,view);REQUIRE(visible);IndustryGroup(*visible,*moving);
	const auto below=Frontend::BuildVoxelIndustries(*resting_root,art,view);REQUIRE(below);CHECK(below->empty());
	source.sites={{15,15,7,5,28,0}};const auto rig_root=VisibleIndustryRoot(source);REQUIRE(rig_root);const auto rig=Frontend::BuildVoxelIndustries(*rig_root,art);REQUIRE(rig);REQUIRE(IndustryTop(*rig)==Approx(1+117.f/32));view.object_view_projection=IndustryVolume(15,16,4.6f,4.65f,15,16);const auto tall=Frontend::BuildVoxelIndustries(*rig_root,art,view);REQUIRE(tall);IndustryGroup(*tall,*rig);
}

TEST_CASE("W44-010 early industry visibility still rejects invalid offscreen source and malformed frusta"){
	const auto original=VisibleIndustryArt();Frontend::GeometryView view;view.object_view_projection=IndustryVolume(80,90,0,8,0,32);
	for(unsigned failure=0;failure<5;++failure){
		CAPTURE(failure);VisibleIndustrySource source;auto art=original;
		if(failure==0)source.sites.back().type=37;
		if(failure==1)source.missing_owner=true;
		if(failure==2)source.sites[1].type=3;
		if(failure>=3){source.sites={{15,15,7,2,174,uint8_t(failure==3?96:0)}};if(failure==4)art.sugar[0][3]=6;}
		const auto root=VisibleIndustryRoot(source);REQUIRE(root);CHECK_FALSE(Frontend::BuildVoxelIndustries(*root,art));CHECK_FALSE(Frontend::BuildVoxelIndustries(*root,art,view));
	}
	VisibleIndustrySource source;const auto root=VisibleIndustryRoot(source);REQUIRE(root);REQUIRE(Frontend::BuildVoxelIndustries(*root,original));
	for(unsigned failure=0;failure<2;++failure){auto invalid=view;if(failure==0)invalid.object_view_projection->values[0]=NAN;else invalid.object_view_projection=Mat4{};CHECK_FALSE(Frontend::BuildVoxelIndustries(*root,original,invalid));}
}

TEST_CASE("W44-010 industry bounds reuse preserves exact groups LOD and invalidation"){
	const auto art=VisibleIndustryArt();VisibleIndustrySource source;
	for(bool transparent:{false,true}){
		const auto root=VisibleIndustryRoot(source,transparent);REQUIRE(root);const auto hash=Snapshot::HashContent(*root);Frontend::IndustryComponentCache cache(art);
		for(uint8_t lod=0;lod<3;++lod)for(unsigned cycle=0;cycle<2;++cycle)for(const auto &matrix:{IndustryVolume(80,90,0,8,0,32),IndustryVolume(16.2f,16.8f,1.1f,1.2f,15.4f,15.6f),IndustryVolume(48,49,0,8,15,16)}){
			Frontend::GeometryView view;view.forced_lod=lod;view.object_view_projection=matrix;
			const auto expected=Frontend::BuildVoxelIndustries(*root,art,view),actual=cache.Prepare(root,view);REQUIRE(expected);REQUIRE(actual);IndustryGroup(*actual,*expected);
		}
		CHECK(Snapshot::HashContent(*root)==hash);
		Frontend::GeometryView view;view.object_view_projection=IndustryVolume(15,19,0,8,15,16);
		for(const auto camera:{Vec3{0,5,0},Vec3{64,20,64},Vec3{200,20,0},Vec3{0,5,0}}){auto mixed=view;mixed.camera=camera;const auto expected=Frontend::BuildVoxelIndustries(*root,art,mixed);REQUIRE(expected);for(unsigned repeat=0;repeat<2;++repeat){const auto actual=cache.Prepare(root,mixed);REQUIRE(actual);IndustryGroup(*actual,*expected);}}
		const auto compare=[&](const auto &current){const auto expected=Frontend::BuildVoxelIndustries(*current,art,view),actual=cache.Prepare(current,view);REQUIRE(expected);REQUIRE(actual);IndustryGroup(*actual,*expected);};
		compare(root);source.sites.back().type=37;const auto invalid=VisibleIndustryRoot(source,transparent);REQUIRE(invalid);CHECK_FALSE(cache.Prepare(invalid,view));source.sites.back().type=2;compare(root);
		source.sites.front().frame=1;const auto changed=VisibleIndustryRoot(source,transparent);REQUIRE(changed);compare(changed);compare(changed);compare(root);source.sites.front().frame=0;
		cache.Clear();compare(root);Frontend::GeometryView unrestricted;const auto full=Frontend::BuildVoxelIndustries(*root,art,unrestricted),actual=cache.Prepare(root,unrestricted);REQUIRE(full);REQUIRE(actual);IndustryGroup(*actual,*full);compare(root);
		auto malformed=view;malformed.object_view_projection->values[0]=NAN;CHECK_FALSE(cache.Prepare(root,malformed));compare(root);
	}
	// Procedural animation can extend the logical group's admitted bounds.
	source.sites={{15,15,7,0,10,0}};Frontend::IndustryComponentCache cache(art);const auto resting=VisibleIndustryRoot(source);REQUIRE(resting);
	Frontend::GeometryView view;view.object_view_projection=IndustryVolume(15,16,0,10,15,16);REQUIRE(cache.Prepare(resting,view));source.sites.front().frame=1;const auto moving=VisibleIndustryRoot(source);REQUIRE(moving);
	const auto expected=Frontend::BuildVoxelIndustries(*moving,art,view);REQUIRE(expected);const auto actual=cache.Prepare(moving,view);REQUIRE(actual);IndustryGroup(*actual,*expected);const auto repeated=cache.Prepare(moving,view);REQUIRE(repeated);IndustryGroup(*repeated,*expected);
}
