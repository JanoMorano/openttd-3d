/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/town_presenter.h"
#include "../world3d/frontend/object_presenter.h"
#include "../world3d/frontend/industry_presenter.h"
#include "../world3d/frontend/scenery_presenter.h"
#include <filesystem>
#include <fstream>
using namespace World3D;
using namespace World3D::Frontend;
using namespace World3D::Snapshot;
namespace {
std::string DetailArt(const char *path){std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2"/path);REQUIRE(file);return {std::istreambuf_iterator<char>(file),{}};}
WorldSnapshot DetailRoot(StructureRecord s,TileClass kind,TerrainRecord extra={}){
	WorldSnapshot r;r.width=r.height=32;r.world_epoch=r.revision=1;auto p=std::make_shared<PresentationState>();p->companies.push_back({0,1,{}});r.presentation=p;
	std::vector<TerrainRecord> terrain;for(unsigned y=s.y;y<s.y+s.footprint_y;++y)for(unsigned x=s.x;x<s.x+s.footprint_x;++x){auto t=extra;t.key={RenderObjectCategory::Tile,y*32+x,1};t.x=x;t.y=y;t.base_height=4;t.tile_class=kind;terrain.push_back(t);}
	ChunkDomains c;c.terrain=std::make_shared<const std::vector<TerrainRecord>>(terrain);c.structures=std::make_shared<const std::vector<StructureRecord>>(std::vector<StructureRecord>{s});c.infrastructure=std::make_shared<const std::vector<InfrastructureRecord>>();r.chunks=std::make_shared<const ChunkDomainsMap>(ChunkDomainsMap{{{0,0},c}});return r;
}
size_t DetailTriangles(const std::optional<std::vector<FacilityModel>> &models){REQUIRE(models);size_t total=0;for(const auto &model:*models){REQUIRE(Scene::ValidateMeshDescriptor(model.mesh));CHECK(model.mesh.bounds.max.y>model.mesh.bounds.min.y);total+=model.mesh.indices.size()/3;}return total;}
}
TEST_CASE("Geometry detail reduced whole house and object budgets", "[world3d][geometry-detail]"){
	const auto towns=ReadTownAppearance(DetailArt("structures/towns.vox.json")).Value();
	for(unsigned id=0;id<110;++id){const auto &h=towns.houses[id];if(h.root!=id)continue;for(unsigned stage=0;stage<4;++stage){CAPTURE(id,stage);StructureRecord s{{RenderObjectCategory::House,66,1},2,2,StructureClass::House,id};s.orientation=0;s.construction_state=stage;s.footprint_x=h.width;s.footprint_y=h.length;CHECK(DetailTriangles(BuildVoxelTowns(DetailRoot(s,TileClass::House),towns))<=300);}}
	const auto objects=ReadObjectAppearance(DetailArt("structures/objects.vox.json")).Value();ObjectPalette palette;for(auto &c:palette)c={.2,.4,.6,1};
	for(unsigned id=0;id<5;++id)for(unsigned stage=0;stage<(id==4?5:1);++stage){CAPTURE(id,stage);StructureRecord s{{RenderObjectCategory::Object,7,1},2,2,StructureClass::Object,id};s.orientation=0;s.owner=0;s.footprint_x=s.footprint_y=id==4?2:1;s.animation_frame=stage;CHECK(DetailTriangles(BuildVoxelObjects(DetailRoot(s,TileClass::Object),objects,palette))<=300);}
}
TEST_CASE("Geometry detail scenery body and edge budgets", "[world3d][geometry-detail]"){
	const auto art=ReadSceneryAppearance(DetailArt("scenery/base.vox.json")).Value();StructureRecord s{{RenderObjectCategory::Object,7,1},2,2};
	for(unsigned field=1;field<=9;++field)for(unsigned fence=0;fence<=6;++fence){CAPTURE(field,fence);TerrainRecord t;t.ground=GroundClass::Fields;t.field_type=field;t.fence_styles=fence;auto models=BuildVoxelSceneryComponents(DetailRoot(s,TileClass::Clear,t),art);REQUIRE(models);REQUIRE(models->size()==1);for(const auto &part:models->front().parts)CHECK(part.index_count/3<=96);}
}
TEST_CASE("Geometry detail profiles and distance keep native models and invalidate signatures", "[world3d][geometry-detail]"){
	const auto towns=ReadTownAppearance(DetailArt("structures/towns.vox.json")).Value();
	const auto industries=ReadIndustryAppearance(DetailArt("structures/industries.vox.json")).Value();
	const auto objects=ReadObjectAppearance(DetailArt("structures/objects.vox.json")).Value();ObjectPalette palette;for(auto &c:palette)c={.2,.4,.6,1};
	const auto check=[&](WorldSnapshot root,const auto &build,unsigned cap){
		size_t previous_quality=0;for(uint8_t quality=0;quality<4;++quality){auto p=std::make_shared<PresentationState>(*root.presentation);p->voxel_detail=quality;root.presentation=p;size_t previous_lod=SIZE_MAX;std::vector<RenderObjectKey> keys;std::vector<uint64_t> signatures;
			for(uint8_t lod=0;lod<3;++lod){CAPTURE(quality,lod);const auto models=build(root,GeometryView{{},lod});const auto triangles=DetailTriangles(models);CHECK(triangles<=cap);CHECK(triangles<=previous_lod);previous_lod=triangles;if(lod==0){CHECK(triangles>=previous_quality);previous_quality=triangles;for(const auto &m:*models){keys.push_back(m.key);signatures.push_back(m.signature);}}else{REQUIRE(models->size()==keys.size());for(size_t i=0;i<keys.size();++i){CHECK((*models)[i].key==keys[i]);CHECK((*models)[i].signature!=signatures[i]);}}}
		}
	};
	for(unsigned id=0;id<110;++id){const auto &h=towns.houses[id];if(h.root!=id)continue;CAPTURE(id);StructureRecord s{{RenderObjectCategory::House,66,1},2,2,StructureClass::House,id};s.orientation=0;s.construction_state=3;s.footprint_x=h.width;s.footprint_y=h.length;check(DetailRoot(s,TileClass::House),[&](const auto &r,const auto &v){return BuildVoxelTowns(r,towns,v);},300);}
	for(unsigned gfx=0;gfx<175;++gfx){CAPTURE(gfx);StructureRecord s{{RenderObjectCategory::Industry,7,1},2,2,StructureClass::Industry,0};s.industry_gfx=gfx;s.construction_state=3;check(DetailRoot(s,TileClass::Industry),[&](const auto &r,const auto &v){return BuildVoxelIndustries(r,industries,v);},300);}
	for(unsigned id=0;id<5;++id)for(unsigned stage=0;stage<(id==4?5:1);++stage){CAPTURE(id,stage);StructureRecord s{{RenderObjectCategory::Object,7,1},2,2,StructureClass::Object,id};s.orientation=0;s.owner=0;s.footprint_x=s.footprint_y=id==4?2:1;s.animation_frame=stage;check(DetailRoot(s,TileClass::Object),[&](const auto &r,const auto &v){return BuildVoxelObjects(r,objects,palette,v);},300);}
	StructureRecord hq{{RenderObjectCategory::Object,7,1},2,2,StructureClass::Object,4};hq.orientation=0;hq.owner=0;hq.footprint_x=hq.footprint_y=2;hq.animation_frame=4;
	for(uint8_t climate:{0,3}){auto root=DetailRoot(hq,TileClass::Object);size_t high=0;for(uint8_t quality:{2,3}){auto p=std::make_shared<PresentationState>(*root.presentation);p->climate=climate;p->voxel_detail=quality;root.presentation=p;const auto triangles=DetailTriangles(BuildVoxelObjects(root,objects,palette));CHECK(triangles<=std::max(climate==3?228u:156u,GeometryBudget(300,quality)));if(quality==2)high=triangles;else CHECK(triangles>high);}}
}
