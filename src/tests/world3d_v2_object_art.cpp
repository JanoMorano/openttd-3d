/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/frontend/object_presenter.h"
#include "../world3d/snapshot/content_hash.h"
#include "../world3d/picking/ray_geometry.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/backend/null_backend.h"
#include "../object_base.h"
#include "../object_map.h"
#include "../newgrf_object.h"
#include "../table/sprites.h"
#include "../tile_map.h"
#include "../object_cmd.h"
#include "../object.h"
#include "../command_func.h"
#include "../company_base.h"
#include "world3d_v2_info_fixture.h"
#include <filesystem>
#include <fstream>
#define _objects _w44_object_oracle
#define _original_objects _w44_object_specs_oracle
#include "../table/object_land.h"
#undef _original_objects
#undef _objects
using namespace World3D;
namespace {
std::string ObjectBytes(){std::ifstream f(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/structures/objects.vox.json");REQUIRE(f);return {std::istreambuf_iterator<char>(f),{}};}
Frontend::ObjectAppearance ObjectArt(){auto a=Frontend::ReadObjectAppearance(ObjectBytes());REQUIRE(a);return a.Value();}
Frontend::ObjectPalette ObjectColours(){Frontend::ObjectPalette p;for(unsigned i=0;i<16;++i)p[i]={float(i)/15,.25f,1-float(i)/15,1};return p;}
class ObjectSource final:public Snapshot::WorldSource {
public:
	Snapshot::StructureRecord row{{RenderObjectCategory::Object,7,9},15,15,Snapshot::StructureClass::Object,4,0,2,2};uint8_t slope=0;bool absent=false;
	ObjectSource(){this->row.owner=0;}
	uint32_t Width()const override{return 32;}uint32_t Height()const override{return 32;}uint64_t Revision()const override{return 1;}Snapshot::EntitySnapshot ReadEntities()const override{return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress a)const override{Snapshot::ChunkSnapshot c;for(unsigned y=a.y*16;y<a.y*16+16;++y)for(unsigned x=a.x*16;x<a.x*16+16;++x){Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,y*32+x,1},x,y};t.base_height=4;t.slope=this->slope;t.tile_class=!this->absent && x>=this->row.x && y>=this->row.y && x<this->row.x+this->row.footprint_x && y<this->row.y+this->row.footprint_y?Snapshot::TileClass::Object:Snapshot::TileClass::Clear;c.terrain.push_back(t);}if(!this->absent && this->row.x/16==a.x && this->row.y/16==a.y)c.structures.push_back(this->row);return c;}
};
auto ObjectRoot(const ObjectSource &s,uint8_t climate=0){Snapshot::SnapshotBuilder b;Snapshot::PresentationState p;p.climate=climate;p.companies.push_back({0,1,{}});return b.BuildAfterTick(s,{},{},p,1);}
std::vector<float> ObjectPositions(const Scene::MeshDescriptor &m){std::vector<float> p;for(const auto &v:m.positions){p.push_back(v.x);p.push_back(v.y);p.push_back(v.z);}return p;}
}
TEST_CASE("W44-004 owned literal object art matches compiled original four objects and twenty HQ tile draws") {
	const auto a=ObjectArt();CHECK(std::size(_w44_object_specs_oracle)==5);const auto check=[](const Frontend::ObjectDraw &actual,const DrawTileSpriteSpan &native){CHECK(actual.ground==(native.ground.sprite&SPRITE_MASK));CHECK(actual.ground_recolour==bool(native.ground.sprite&(1u<<PALETTE_MODIFIER_COLOUR)));const auto seq=native.GetSequence();CHECK(seq.size()<=1);CHECK(actual.upper==(seq.empty()?0:seq.front().image.sprite&SPRITE_MASK));CHECK(actual.upper_recolour==(!seq.empty() && bool(seq.front().image.sprite&(1u<<PALETTE_MODIFIER_COLOUR))));};
	for(unsigned i=0;i<4;++i)check(a.objects[i],_w44_object_oracle[i]);for(unsigned size=0;size<5;++size)for(unsigned part=0;part<4;++part)check(a.headquarters[size][part],_object_hq[size*4+part]);
}
TEST_CASE("W44-004 malformed or missing base object recipes fail closed") {
	const auto original=nlohmann::json::parse(ObjectBytes());REQUIRE(Frontend::ReadObjectAppearance(original.dump()));for(unsigned error=0;error<6;++error){auto j=original;if(error==0)j["objects"].erase(3);if(error==1)j["headquarters"].erase(4);if(error==2)j["headquarters"][0][0][0]=70000;if(error==3)j["colours"][0][3]=0;if(error==4)j["objects"][0][2]=2;if(error==5)j["unknown"]=true;CHECK_FALSE(Frontend::ReadObjectAppearance(j.dump()));}
}
TEST_CASE("W44-009 object recipes admit explicit native face bindings and reject malformed claims") {
	using Json=nlohmann::json;auto original=Json::parse(ObjectBytes());original.erase("surface_bindings");REQUIRE(Frontend::ReadObjectAppearance(original.dump()));
	const Json faces={"object-shared-lighthouse-stone-wall","object-shared-lighthouse-stone-wall-shaded","object-shared-lighthouse-stone-wall-shaded","object-shared-lighthouse-stone-wall","object-shared-lighthouse-stone-wall","object-shared-lighthouse-stone-wall-shaded"};
	auto declared=original;declared["surface_bindings"]=Json::array({{{"sprite",2602},{"slot",29},{"faces",faces}}});
	CHECK(Frontend::ReadObjectAppearance(declared.dump()));
	for(unsigned failure=0;failure<8;++failure){auto j=declared;CAPTURE(failure);
		if(failure==0)j["surface_bindings"]=false;
		if(failure==1)j["surface_bindings"][0]["sprite"]=65535;
		if(failure==2)j["surface_bindings"].push_back(j["surface_bindings"][0]);
		if(failure==3)j["surface_bindings"][0]["slot"]=33;
		if(failure==4)j["surface_bindings"][0]["faces"].erase(5);
		if(failure==5)j["surface_bindings"][0]["faces"][2]="";
		if(failure==6)j["surface_bindings"][0]["faces"][2]="../unattributed";
		if(failure==7)j["objects"][1][3]=true; // This slice admits only Normal/identity upper draws.
		CHECK_FALSE(Frontend::ReadObjectAppearance(j.dump()));
	}
}
TEST_CASE("W44-004 every base object and five HQ sizes remains spatial across four climates") {
	const auto art=ObjectArt();const auto palette=ObjectColours();unsigned cases=0;for(uint8_t climate=0;climate<4;++climate)for(unsigned type=0;type<5;++type)for(uint8_t size=0;size<(type==4?5:1);++size){ObjectSource s;s.row.type_id=type;s.row.footprint_x=s.row.footprint_y=type==4?2:1;s.row.animation_frame=size;const auto models=Frontend::BuildVoxelObjects(*ObjectRoot(s,climate),art,palette);CAPTURE(climate,type,size);REQUIRE(models);CHECK_FALSE(models->empty());size_t vertices=0;bool sides=false,bottom=false;for(const auto &m:*models){CHECK(Scene::ValidateMeshDescriptor(m.mesh));CHECK(m.mesh.bounds.min.x>=15);CHECK(m.mesh.bounds.max.x<=15+s.row.footprint_x);CHECK(m.mesh.bounds.min.z>=15);CHECK(m.mesh.bounds.max.z<=15+s.row.footprint_y);vertices+=m.mesh.positions.size();for(const auto &n:m.mesh.normals){sides|=std::abs(n.y)<.1;bottom|=n.y<-.9;}}CHECK(vertices>72);CHECK(sides);CHECK(bottom);++cases;}CHECK(cases==36);
}
TEST_CASE("W44-009 declared lighthouse surfaces reach actual scene UV and indexed material") {
	auto art=ObjectArt();for(uint8_t slot:{4,15,21,23,29})art.surfaces[2602][slot].fill("lighthouse-test");
	ObjectSource source;source.row.type_id=1;source.row.footprint_x=source.row.footprint_y=1;const auto root=ObjectRoot(source);REQUIRE(root);const auto palette=ObjectColours();
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({64,64,64,64}));
	const auto indices=backend.Textures()->Create({8,8,Scene::TextureFormat::R8_UNorm,std::vector<uint8_t>(64,1)},false);REQUIRE(indices);
	auto rgba=std::vector<uint8_t>(1024,255);rgba[3]=0;const auto colours=backend.Textures()->Create({256,1,Scene::TextureFormat::RGBA8_sRGB,std::move(rgba)},true);REQUIRE(colours);
	auto atlas=std::make_shared<Frontend::FacilitySurfaceAtlas>();atlas->manifest_sha256=std::string(64,'a');atlas->material.texture=indices.Value();atlas->material.palette_texture=colours.Value();atlas->material.roughness=1;atlas->patches.emplace("lighthouse-test",Frontend::FacilitySurfacePatch{{.25f,.25f,.75f,.75f},2602,15,true});
	Picking::InspectionProxyScene scene(backend,false,{},{},{},{},{},art,{},atlas);REQUIRE(scene.Update(root,false,{},&palette));
	const auto views=scene.View();REQUIRE(views.size()==2);const auto body=std::ranges::find_if(views,[&](const auto &view){return view.actor.key==source.row.key;});REQUIRE(body!=views.end());REQUIRE(body->actor.geometry);
	const auto object=backend.Objects()->Info(body->object);REQUIRE(object);const auto material=backend.Materials()->Info(object.Value().material);REQUIRE(material);
	CHECK(material.Value().descriptor.texture==indices.Value());CHECK(material.Value().descriptor.palette_texture==colours.Value());
	CHECK(std::ranges::all_of(body->actor.geometry->uv0,[](const auto &uv){return uv[0]>=.25f && uv[0]<=.75f && uv[1]>=.25f && uv[1]<=.75f;}));
	CHECK(std::ranges::all_of(body->actor.geometry->colours,[](const auto &colour){return colour==std::array<float,4>{1,1,1,1};}));
	REQUIRE(scene.Update(root,false,{},&palette));CHECK(scene.View()[1].actor.geometry==views[1].actor.geometry);CHECK(scene.IndexedMaterials().size()==1);CHECK_FALSE(scene.Capture());
	auto coverage=std::make_shared<Scene::IndexedCoverage>();coverage->indices={8,8,Scene::TextureFormat::R8_UNorm,std::vector<uint8_t>(64,1)};coverage->lut.source_epoch=1;coverage->lut.rgba.fill(255);
	std::map<uint64_t,std::shared_ptr<const Scene::IndexedCoverage>> receipts{{object.Value().material.Value(),coverage}};
	const auto captured=scene.Capture(receipts);REQUIRE(captured);CHECK(scene.Capture(receipts).Value()==captured.Value());receipts[UINT64_MAX]=std::make_shared<Scene::IndexedCoverage>(*coverage);CHECK(scene.Capture(receipts).Value()==captured.Value());
	for(const auto &facet:captured.Value()->facets)CHECK(bool(facet.coverage)==(facet.render_key==source.row.key));
	receipts[object.Value().material.Value()]=std::make_shared<Scene::IndexedCoverage>(*coverage);const auto recoloured=scene.Capture(receipts);REQUIRE(recoloured);CHECK(recoloured.Value()!=captured.Value());
	Picking::HoverRenderItem hover{source.row.key,Scene::RenderLayer::Selection,{.65f,1.f,.25f}};
	REQUIRE(scene.Update(root,false,hover,&palette));CHECK(scene.IndexedMaterials().size()==2);
	for(const auto &[handle,key]:scene.IndexedMaterials()){CHECK(key==source.row.key);const auto info=backend.Materials()->Info(handle);REQUIRE(info);CHECK(info.Value().descriptor.texture==indices.Value());CHECK(info.Value().descriptor.palette_texture==colours.Value());}
	auto transparent=std::make_shared<Snapshot::WorldSnapshot>(*root);auto prefs=std::make_shared<Snapshot::PresentationState>(*root->presentation);prefs->transparency=1u<<6;transparent->presentation=prefs;transparent->revision=2;
	REQUIRE(scene.Update(transparent,false,hover,&palette));CHECK(scene.IndexedMaterials().size()==3);
	const auto retired=scene.IndexedMaterials();
	ObjectSource changed=source;changed.row.type_id=0;auto replacement=std::make_shared<Snapshot::WorldSnapshot>(*ObjectRoot(changed));replacement->revision=3;
	REQUIRE(scene.Update(replacement,false,{},&palette));CHECK(scene.IndexedMaterials().empty());CHECK(backend.Materials()->LiveCount()==3);CHECK(backend.Objects()->LiveCount()==2);for(const auto &[handle,key]:retired)CHECK_FALSE(backend.Materials()->Info(handle));
	REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);
	REQUIRE(backend.Textures()->Destroy(indices.Value()));REQUIRE(backend.Textures()->Destroy(colours.Value()));REQUIRE(backend.Shutdown());
}
TEST_CASE("W44-009 surface binder preserves ordered solid geometry and rejects incomplete claims") {
	ObjectSource source;source.row.type_id=1;source.row.footprint_x=source.row.footprint_y=1;
	const auto models=Frontend::BuildVoxelObjects(*ObjectRoot(source),ObjectArt(),ObjectColours());REQUIRE(models);
	const auto body=std::ranges::find(*models,source.row.key,&Frontend::FacilityModel::key);REQUIRE(body!=models->end());const auto original=ObjectPositions(body->mesh);
	Frontend::FacilitySurfaceAtlas atlas;atlas.manifest_sha256=std::string(64,'b');atlas.material.texture=Backend::TextureHandle::FromValue(1);atlas.material.palette_texture=Backend::TextureHandle::FromValue(2);
	Frontend::FacilitySurfaceSlots slots;for(const auto &group:body->groups)for(unsigned face=0;face<6;++face){const auto name="face-"+std::to_string(face);slots[group.material][face]=name;const float u=float(face)/8;atlas.patches[name]={{u,.25f,u+.0625f,.75f},2602,15,true};}
	const auto bound=Frontend::BindFacilitySurfaces(*body,slots,atlas,0);REQUIRE(bound);CHECK(Scene::ValidateMeshDescriptor(*bound));CHECK(bound->indices.size()==body->mesh.indices.size());CHECK(ObjectPositions(body->mesh)==original);
	for(size_t i=0;i<body->mesh.indices.size();++i){const auto from=body->mesh.indices[i],to=bound->indices[i];const auto a=body->mesh.positions[from],b=bound->positions[to],n=body->mesh.normals[from],m=bound->normals[to];CHECK(a.x==b.x);CHECK(a.y==b.y);CHECK(a.z==b.z);CHECK(n.x==m.x);CHECK(n.y==m.y);CHECK(n.z==m.z);const unsigned face=n.y==1?0:n.y==-1?1:n.x==-1?2:n.z==1?3:n.x==1?4:5;CHECK(bound->uv0[to][0]==float(face)/8+body->mesh.uv0[from][0]*.0625f);CHECK(bound->uv0[to][1]==.25f+body->mesh.uv0[from][1]*.5f);if(!body->mesh.tangents.empty())CHECK(bound->tangents[to]==body->mesh.tangents[from]);CHECK(bound->company_mask[to]==body->mesh.company_mask[from]);}
	for(unsigned failure=0;failure<13;++failure){auto broken=*body;auto declarations=slots;auto patches=atlas;CAPTURE(failure);
		if(failure==0)broken.groups[0].first_index=3;
		if(failure==1)broken.groups.pop_back();
		if(failure==2)broken.groups[0].index_count=UINT32_MAX;
		if(failure==3)declarations.erase(broken.groups[0].material);
		if(failure==4)patches.patches.clear();
		if(failure==5)for(auto &[id,p]:patches.patches)p.source_sprite=2601;
		if(failure==6)for(auto &[id,p]:patches.patches)p.opaque=false;
		if(failure==7)for(auto &[id,p]:patches.patches)p.climates=2;
		if(failure==8)for(auto &[id,p]:patches.patches)p.uv_rect[2]=p.uv_rect[0];
		if(failure==9)broken.mesh.uv0[broken.mesh.indices[0]][0]=2;
		if(failure==10)broken.mesh.company_mask[broken.mesh.indices[0]]=1;
		if(failure==11)broken.mesh.normals[broken.mesh.indices[0]]={.5f,.5f,0};
		if(failure==12)std::swap(broken.mesh.indices[0],broken.mesh.indices[1]);
		CHECK_FALSE(Frontend::BindFacilitySurfaces(broken,declarations,patches,0));
	}
}
TEST_CASE("W44-004 HQ small ground-drawn bodies remain opaque and cross-chunk roots have four grounds") {
	const auto art=ObjectArt();for(uint8_t size=0;size<5;++size){ObjectSource s;s.row.animation_frame=size;const auto root=ObjectRoot(s);const auto models=Frontend::BuildVoxelObjects(*root,art,ObjectColours());REQUIRE(models);unsigned floors=0,upper=0;for(const auto &m:*models){if(m.key.category==RenderObjectCategory::Tile){++floors;CHECK(m.inspection_key==s.row.key);if(size<3)CHECK(m.mesh.positions.size()>36);}else{++upper;CHECK(m.key==s.row.key);}}CHECK(floors==4);CHECK(upper==unsigned(size>=2));}
}
TEST_CASE("W44-004 company source colours recolour only authored surfaces and retain geometry") {
	const auto art=ObjectArt();const auto palette=ObjectColours();ObjectSource s;s.row.animation_frame=4;const auto root=ObjectRoot(s);const auto a=Frontend::BuildVoxelObjects(*root,art,palette);REQUIRE(a);auto changed=std::make_shared<Snapshot::WorldSnapshot>(*root);auto p=std::make_shared<Snapshot::PresentationState>(*root->presentation);p->companies[0].colour=8;changed->presentation=p;const auto b=Frontend::BuildVoxelObjects(*changed,art,palette);REQUIRE(b);REQUIRE(a->size()==b->size());bool recoloured=false,neutral=false;for(size_t i=0;i<a->size();++i){CHECK(ObjectPositions((*a)[i].mesh)==ObjectPositions((*b)[i].mesh));for(size_t c=0;c<(*a)[i].mesh.colours.size();++c){recoloured|=(*a)[i].mesh.colours[c]!=(*b)[i].mesh.colours[c];neutral|=(*a)[i].mesh.colours[c]==(*b)[i].mesh.colours[c];}}CHECK(recoloured);CHECK(neutral);
}
TEST_CASE("W44-004 owner and HQ state contribute to hashes and exact snapshot reuse") {
	for(unsigned change=0;change<2;++change){ObjectSource s;Snapshot::SnapshotBuilder b;const auto first=b.BuildAfterTick(s,{},{},{},1);REQUIRE(first);const auto hash=Snapshot::HashRecords(*first->chunks->at({0,0}).structures);if(change==0)s.row.owner=3;else s.row.animation_frame=4;const Snapshot::WorldDirtyEvent event{Snapshot::DirtyCategory::Structure,Snapshot::TileDirtyRectangle{15,15,1,1}};const auto next=b.BuildAfterTick(s,{&event,1},{},{},1);REQUIRE(next);CHECK(next->chunks->at({0,0}).structures!=first->chunks->at({0,0}).structures);CHECK(Snapshot::HashRecords(*next->chunks->at({0,0}).structures)!=hash);}
}
TEST_CASE("W44-004 owned land retains all nineteen native sloped surfaces without a flat foundation") {
	const auto art=ObjectArt();for(uint8_t slope:{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30}){ObjectSource s;s.row.type_id=3;s.row.footprint_x=s.row.footprint_y=1;s.slope=slope;const auto models=Frontend::BuildVoxelObjects(*ObjectRoot(s),art,ObjectColours());CAPTURE(slope);REQUIRE(models);const auto ground=std::ranges::find_if(*models,[](const auto &m){return m.key.category==RenderObjectCategory::Tile;});REQUIRE(ground!=models->end());bool sloped=false;for(const auto &n:ground->mesh.normals)sloped|=n.y>.01f && n.y<.99f;CHECK(sloped==bool(slope));}
}
TEST_CASE("W44-004 original HQ command and score growth are copied without renderer map writes", "[.world3d-native-source]") {
	InfoFixture fixture;CompanyID owner=CompanyID::Invalid();for(const auto *c:Company::Iterate()){owner=c->index;break;}REQUIRE(Company::IsValidID(owner));AutoRestoreBackup actor(_current_company,owner);TileIndex placed=INVALID_TILE;
	for(uint32_t y=8;y+4<Map::SizeY() && placed==INVALID_TILE;y+=4)for(uint32_t x=8;x+4<Map::SizeX() && placed==INVALID_TILE;x+=4){const auto tile=TileXY(x,y);if(Command<Commands::BuildObject>::Do({},tile,OBJECT_HQ,0).Failed())continue;REQUIRE(Command<Commands::BuildObject>::Do(DoCommandFlag::Execute,tile,OBJECT_HQ,0).Succeeded());placed=tile;}REQUIRE(placed!=INVALID_TILE);UpdateCompanyHQ(placed,720);REQUIRE(GetAnimationFrame(placed)==4);const auto before=InfoMapBytes();World3D::Invalidate();REQUIRE(Snapshot::PublishAfterGameTick());const auto root=Snapshot::LatestTickSnapshot();REQUIRE(root);const auto &records=*root->chunks->at({TileX(placed)/16,TileY(placed)/16}).structures;const auto source=std::ranges::find_if(records,[&](const auto &s){return s.kind==Snapshot::StructureClass::Object && s.x==TileX(placed) && s.y==TileY(placed);});REQUIRE(source!=records.end());CHECK(source->owner==owner.base());CHECK(source->animation_frame==4);CHECK(InfoMapBytes()==before);
}
TEST_CASE("W44-004 native object observations retain actual owner and HQ animation state read-only", "[.world3d-native-source]") {
	InfoFixture fixture;const auto before=InfoMapBytes();const auto root=Snapshot::LatestTickSnapshot();REQUIRE(root);unsigned seen=0;for(const auto &[address,c]:*root->chunks)for(const auto &s:*c.structures)if(s.kind==Snapshot::StructureClass::Object && s.x/16==address.x && s.y/16==address.y){const auto tile=TileXY(s.x,s.y);CHECK(s.owner==GetTileOwner(tile).base());CHECK(s.animation_frame==GetAnimationFrame(tile));++seen;}CHECK(seen>0);CHECK(InfoMapBytes()==before);
}
TEST_CASE("W44-004 bought land closed side normals face outwards for every native slope") {
	const auto art=ObjectArt();for(uint8_t slope:{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30}){ObjectSource s;s.row.type_id=3;s.row.footprint_x=s.row.footprint_y=1;s.slope=slope;const auto models=Frontend::BuildVoxelObjects(*ObjectRoot(s),art,ObjectColours());REQUIRE(models);const auto ground=std::ranges::find_if(*models,[](const auto &m){return m.key.category==RenderObjectCategory::Tile;});REQUIRE(ground!=models->end());unsigned sides=0;for(size_t i=0;i<ground->mesh.normals.size();++i){const auto n=ground->mesh.normals[i],p=ground->mesh.positions[i];if(std::abs(n.y)>.001f)continue;CAPTURE(slope,i);CHECK(n.x*(p.x-15.5f)+n.z*(p.z-15.5f)>0);++sides;}CHECK(sides==24);}
}
TEST_CASE("W44-004 object halo cannot duplicate roots and missing footprint terrain fails closed") {
	ObjectSource s;const auto art=ObjectArt();const auto palette=ObjectColours();const auto root=ObjectRoot(s);const auto first=Frontend::BuildVoxelObjects(*root,art,palette);REQUIRE(first);auto halo=std::make_shared<Snapshot::WorldSnapshot>(*root);auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*root->chunks);auto copies=std::make_shared<std::vector<Snapshot::StructureRecord>>(*chunks->at({1,0}).structures);copies->push_back(s.row);chunks->at({1,0}).structures=copies;halo->chunks=chunks;const auto repeated=Frontend::BuildVoxelObjects(*halo,art,palette);REQUIRE(repeated);REQUIRE(repeated->size()==first->size());for(size_t i=0;i<first->size();++i)CHECK(ObjectPositions((*first)[i].mesh)==ObjectPositions((*repeated)[i].mesh));auto missing=std::make_shared<Snapshot::WorldSnapshot>(*root);auto partial=std::make_shared<Snapshot::ChunkDomainsMap>(*root->chunks);auto tiles=std::make_shared<std::vector<Snapshot::TerrainRecord>>(*partial->at({1,1}).terrain);std::erase_if(*tiles,[](const auto &t){return t.x==16 && t.y==16;});partial->at({1,1}).terrain=tiles;missing->chunks=partial;CHECK_FALSE(Frontend::BuildVoxelObjects(*missing,art,palette));
}
TEST_CASE("W44-004 native nobody is distinct from company zero and missing company cannot invent white livery") {
	ObjectSource s;s.row.animation_frame=4;const auto art=ObjectArt();const auto palette=ObjectColours();const auto root=ObjectRoot(s);const auto owned=Frontend::BuildVoxelObjects(*root,art,palette);REQUIRE(owned);auto incomplete=std::make_shared<Snapshot::WorldSnapshot>(*root);auto prefs=std::make_shared<Snapshot::PresentationState>(*root->presentation);prefs->companies.clear();incomplete->presentation=prefs;CHECK_FALSE(Frontend::BuildVoxelObjects(*incomplete,art,palette));s.row.owner=OWNER_NONE.base();const auto unowned=Frontend::BuildVoxelObjects(*ObjectRoot(s),art,palette);REQUIRE(unowned);REQUIRE(unowned->size()==owned->size());bool distinct=false;for(size_t i=0;i<owned->size();++i){CHECK(ObjectPositions((*owned)[i].mesh)==ObjectPositions((*unowned)[i].mesh));distinct|=(*owned)[i].mesh.colours!=(*unowned)[i].mesh.colours;}CHECK(distinct);
}
TEST_CASE("W44-004 authored object scene keeps distinct render bounds and native logical roots") {
	ObjectSource source;source.row.animation_frame=4;const auto root=ObjectRoot(source);const auto palette=ObjectColours();Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,{},{},{},{},{},ObjectArt());REQUIRE(scene.Update(root,false,{},&palette));const auto views=scene.View();REQUIRE(views.size()==5);unsigned floors=0,upper=0;for(const auto &v:views){CHECK(v.actor.pick.key==source.row.key);CHECK(v.actor.pick.render_key==v.actor.key);CHECK(v.actor.pick.layer==Picking::PickLayer::Structure);CHECK(v.actor.kind==Scene::ProxyClass::Structure);REQUIRE(v.actor.geometry);const auto item=backend.Objects()->Info(v.object);REQUIRE(item);CHECK(item.Value().key==v.actor.key);if(v.actor.key.category==RenderObjectCategory::Tile){++floors;CHECK(v.actor.transparency==Picking::PickTransparency::None);}else{++upper;CHECK(v.actor.transparency==Picking::PickTransparency::Structures);}}CHECK(floors==4);CHECK(upper==1);
}
TEST_CASE("W44-004 original Structures visibility preserves all ground-drawn HQ sizes") {
	const auto art=ObjectArt();const auto palette=ObjectColours();for(uint8_t size=0;size<5;++size){ObjectSource source;source.row.animation_frame=size;auto root=std::make_shared<Snapshot::WorldSnapshot>(*ObjectRoot(source));auto prefs=std::make_shared<Snapshot::PresentationState>(*root->presentation);prefs->transparency=1u<<6;root->presentation=prefs;Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,{},{},{},{},{},art);REQUIRE(scene.Update(root,false,{},&palette));REQUIRE(scene.View().size()==(size>=2?5:4));for(const auto &v:scene.View()){const auto object=backend.Objects()->Info(v.object);REQUIRE(object);CHECK(object.Value().layer==(v.actor.key.category==RenderObjectCategory::Tile?Scene::RenderLayer::OpaqueObjects:Scene::RenderLayer::Transparent));}auto hidden=std::make_shared<Snapshot::WorldSnapshot>(*root);auto off=std::make_shared<Snapshot::PresentationState>(*prefs);off->invisibility=off->transparency;hidden->presentation=off;hidden->revision=2;REQUIRE(scene.Update(hidden,false,{},&palette));REQUIRE(scene.View().size()==4);for(const auto &v:scene.View())CHECK(v.actor.key.category==RenderObjectCategory::Tile);}
}
TEST_CASE("W44-004 native palette replacement cannot be skipped by same-root cache and removal retires assets") {
	ObjectSource source;source.row.animation_frame=4;const auto root=ObjectRoot(source);auto palette=ObjectColours();Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,{},{},{},{},{},ObjectArt());REQUIRE(scene.Update(root,false,{},&palette));const auto first=scene.View();REQUIRE(first.size()==5);REQUIRE(scene.Update(root,false,{},&palette));for(size_t i=0;i<first.size();++i)CHECK(scene.View()[i].actor.geometry==first[i].actor.geometry);palette[1]={.1f,.9f,.2f,1};REQUIRE(scene.Update(root,false,{},&palette));bool changed=false;for(size_t i=0;i<first.size();++i)changed|=scene.View()[i].actor.geometry->colours!=first[i].actor.geometry->colours;CHECK(changed);source.absent=true;auto removed=std::make_shared<Snapshot::WorldSnapshot>(*ObjectRoot(source));removed->revision=2;REQUIRE(scene.Update(removed,true,{},&palette));CHECK(scene.View().empty());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);
}

#ifdef WORLD3D_V2_OBJECT_NATIVE
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/world3d_landscape_runtime.h"
#include "../world3d/frontend/native_simulation.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/picking/selection_focus.h"
#include "../company_cmd.h"
#include "../town_cmd.h"
#include "../landscape_cmd.h"
#include "../misc_cmd.h"
#include "../company_func.h"
#include "../economy_func.h"
#include "../core/random_func.hpp"
#include "../progress.h"
#include "../window_func.h"
#include "../viewport_func.h"
#include "../tilehighlight_func.h"
#include "../gfx_func.h"
#include "../screenshot_type.h"
#include <atomic>
#include <thread>
namespace {
void ObjectNeed(bool okay,const std::string &why){if(!okay)throw std::runtime_error(why);}
void ObjectCapture(VideoDriver_Cocoa &driver,const std::string &name){
	std::vector<uint8_t> rgba;World3DRuntimeExtent size{};std::string error;ObjectNeed(driver.world3d_runtime_owner->ReadbackRGBA8(rgba,size,error),error);std::vector<Colour> pixels(size_t(size.width)*size.height);for(size_t i=0;i<pixels.size();++i)pixels[i]=Colour(rgba[4*i],rgba[4*i+1],rgba[4*i+2]);const auto &providers=ProviderManager<ScreenshotProvider>::GetProviders();const auto png=std::ranges::find(providers,"png",&ScreenshotProvider::GetName);ObjectNeed(png!=providers.end(),"object PNG provider missing");const auto path=std::filesystem::path(std::getenv("TMPDIR")).parent_path()/name;ObjectNeed((*png)->MakeImage(path.string(),[&](void *data,uint y,uint pitch,uint count){for(uint row=0;row<count;++row)std::copy_n(pixels.data()+size_t(y+row)*size.width,size.width,static_cast<Colour *>(data)+size_t(row)*pitch);},size.width,size.height,32,nullptr),"object PNG save failed");
}
struct NativeObjectSite {ObjectID id;unsigned type,size;};
struct ObjectNativeProbe {
	unsigned climate=0,phase=0,index=0,pose=0,control=0,captures=0;CompanyID owner=CompanyID::Invalid();std::vector<NativeObjectSite> sites;std::vector<uint64_t> map;Money money{};std::array<uint32_t,2> random{};std::vector<std::array<float,4>> before_colours;std::set<unsigned> types,sizes;
	void Freeze(){this->map=InfoMapBytes();this->money=Company::Get(this->owner)->money;this->random={_random.state[0],_random.state[1]};}
	void Author(){
		this->owner=_local_company;ObjectNeed(Company::IsValidID(this->owner),"native object company missing");this->sites.clear();std::map<unsigned,ObjectID> chosen;
		for(const auto *o:Object::Iterate())if(o->type<4 && (o->type<2 || GetTileOwner(o->location.tile)==this->owner))chosen.try_emplace(o->type,o->index);
		const auto build=[&](unsigned type,bool editor){AutoRestoreBackup mode(_game_mode,editor?GameMode::Editor:GameMode::Normal);AutoRestoreBackup actor(_current_company,editor?OWNER_NONE:this->owner);for(uint32_t y=8;y+4<Map::SizeY();y+=4)for(uint32_t x=8;x+4<Map::SizeX();x+=4){const auto tile=TileXY(x,y);if(Command<Commands::BuildObject>::Do({},tile,ObjectType(type),0).Failed())continue;ObjectNeed(Command<Commands::BuildObject>::Do(DoCommandFlag::Execute,tile,ObjectType(type),0).Succeeded(),"object build query/execute mismatch");return Object::GetByTile(tile)->index;}throw std::runtime_error("no legal native object site type="+std::to_string(type));};
		for(unsigned type=0;type<2;++type)if(_w44_object_specs_oracle[type].climate.Test(LandscapeType(this->climate)) && !chosen.contains(type))chosen.emplace(type,build(type,true));
		if(!chosen.contains(2)){AutoRestoreBackup actor(_current_company,this->owner);const Money cost=_price[Price::TownAction]*GetTownActionCost(TownAction::BuildStatue)>>8;std::printf("W44-004 statue setup available=%lld cost=%lld towns=%zu\n",(long long)GetAvailableMoney(this->owner),(long long)cost,Town::GetNumItems());if(GetAvailableMoney(this->owner)<cost){ObjectNeed(Command<Commands::IncreaseLoan>::Do(DoCommandFlag::Execute,LoanCommand::Max,Money(0)).Succeeded(),"native statue fixture loan rejected");ObjectNeed(GetAvailableMoney(this->owner)>=cost,"native maximum loan cannot fund statue fixture");}for(const auto *town:Town::Iterate()){const auto query=Command<Commands::TownAction>::Do({},town->index,TownAction::BuildStatue);if(query.Failed()){std::printf("W44-004 statue town=%u error=%u available=%lld cost=%lld\n",town->index.base(),query.GetErrorMessage().base(),(long long)GetAvailableMoney(this->owner),(long long)cost);continue;}ObjectNeed(Command<Commands::TownAction>::Do(DoCommandFlag::Execute,town->index,TownAction::BuildStatue).Succeeded(),"native statue query/execute mismatch");for(const auto *o:Object::Iterate())if(o->type==OBJECT_STATUE && GetTileOwner(o->location.tile)==this->owner){chosen.emplace(2,o->index);break;}if(chosen.contains(2))break;}ObjectNeed(chosen.contains(2),"no legal native town statue");}
		if(!chosen.contains(3))chosen.emplace(3,build(3,false));for(const auto &[type,id]:chosen)if(_w44_object_specs_oracle[type].climate.Test(LandscapeType(this->climate))){this->sites.push_back({id,type,0});this->types.insert(type);}
		const auto hq=build(4,false);ObjectNeed(GetAnimationFrame(Object::Get(hq)->location.tile)==0,"fresh native HQ is not size0");for(unsigned size=0;size<5;++size)this->sites.push_back({hq,4,size});this->types.insert(4);
		// Four-yaw silhouette fixtures must not put the camera inside a neighbour.
		AutoRestoreBackup editor(_game_mode,GameMode::Editor);AutoRestoreBackup neutral(_current_company,OWNER_NONE);std::set<ObjectID> isolated;unsigned cleared=0;
		for(const auto &site:this->sites)if(isolated.insert(site.id).second){const auto tile=Object::Get(site.id)->location.tile;for(int y=std::max(1,int(TileY(tile))-3);y<=std::min(int(Map::SizeY())-2,int(TileY(tile))+4);++y)for(int x=std::max(1,int(TileX(tile))-3);x<=std::min(int(Map::SizeX())-2,int(TileX(tile))+4);++x){const auto neighbour=TileXY(x,y);if(!IsTileType(neighbour,TileType::House) && !IsTileType(neighbour,TileType::Trees))continue;ObjectNeed(Command<Commands::LandscapeClear>::Do({},neighbour).Succeeded(),"object silhouette buffer clear query rejected");ObjectNeed(Command<Commands::LandscapeClear>::Do(DoCommandFlag::Execute,neighbour).Succeeded(),"object silhouette buffer clear execute rejected");++cleared;}}
		std::printf("W44-004 isolated native sites=%zu surrounding houses/trees cleared=%u\n",isolated.size(),cleared);
	}
	bool Tick(VideoDriver_Cocoa &driver);
};
bool ObjectNativeProbe::Tick(VideoDriver_Cocoa &driver){
	if(HasModalProgress())return false;if(const auto viewport=GetNativeStrategyViewport()){auto focus=GetStrategyKeyboardFocus();focus.viewport_active=false;AdvanceStrategyNavigation(.05,false,focus,*viewport);}
	if(this->phase==0){_settings_newgame.difficulty.terrain_type=GenworldMaxHeight::Flat;Frontend::NativeSimulationPort port;ObjectNeed(bool(port.RequestLandscape(1,{Frontend::SeedMode::Exact,1,8,8,uint8_t(this->climate),false,Frontend::GenerationProfile::FullGame})),"object full generation rejected");ObjectNeed(bool(port.PumpGameOwner()),"object full generation owner failed");const auto world=port.TakeCompletedWorld();ObjectNeed(world && world->snapshot && _game_mode==GameMode::Normal,"object full world missing");this->Author();ObjectNeed(Command<Commands::Pause>::Do(DoCommandFlag::Execute,PauseMode::Normal,true).Succeeded(),"object pause failed");CloseNonVitalWindows();ResetObjectToPlace();_transparency_opt.Reset(TransparencyOption::Structures);_invisibility_opt.Reset(TransparencyOption::Structures);ObjectNeed(bool(Snapshot::PublishAfterGameTick()),"object initial snapshot missing");this->index=this->pose=this->control=0;this->phase=1;return false;}
	if(!driver.world3d_landscape_runtime)return false;auto &runtime=*driver.world3d_landscape_runtime;const auto &frame=runtime.InspectionFrame();const auto stats=runtime.Statistics();if(frame.source!=Snapshot::LatestTickSnapshot() || stats.pending_jobs || stats.ready_batches!=stats.render_batches)return false;
	const auto site=this->sites.at(this->index);const auto key=Snapshot::CurrentSourceKey(RenderObjectCategory::Object,site.id.base());const auto *native=Object::Get(site.id);
	if(this->phase==1){if(site.type==4){UpdateCompanyHQ(native->location.tile,std::array<unsigned,5>{0,170,350,520,720}[site.size]);ObjectNeed(GetAnimationFrame(native->location.tile)==site.size,"native HQ growth differs from requested source score");this->sizes.insert(site.size);}Snapshot::PublishAfterGameTick();this->Freeze();this->pose=this->control=0;this->phase=2;return false;}
	const auto views=runtime.InspectionProxies();std::optional<Bounds3> bounds;std::set<RenderObjectKey> floors;std::vector<std::array<float,4>> colours;size_t triangles=0;
	for(const auto &v:views)if(v.actor.pick.key==key){ObjectNeed(v.actor.geometry && v.actor.pick.render_key==v.actor.key,"object diagnostic or missing render identity");const auto &b=v.actor.geometry->bounds;if(!bounds)bounds=b;else{bounds->min={std::min(bounds->min.x,b.min.x),std::min(bounds->min.y,b.min.y),std::min(bounds->min.z,b.min.z)};bounds->max={std::max(bounds->max.x,b.max.x),std::max(bounds->max.y,b.max.y),std::max(bounds->max.z,b.max.z)};}if(v.actor.key.category==RenderObjectCategory::Tile)floors.insert(v.actor.key);const auto count=v.actor.geometry->indices.size()/3;ObjectNeed(size_t(std::ranges::count(frame.ObjectFacets(),v.actor.key,&Picking::InspectionFacet::render_key))==count,"object exact facet render identity mismatch");triangles+=count;colours.insert(colours.end(),v.actor.geometry->colours.begin(),v.actor.geometry->colours.end());}
	ObjectNeed(bounds.has_value(),"native object root geometry missing");
	if(this->phase==2){const auto viewport=GetNativeStrategyViewport();ObjectNeed(bool(viewport),"object camera viewport missing");const float aspect=float(frame.extent.drawable_width)/frame.extent.drawable_height;ObjectNeed(CenterOnSelectionBounds(*bounds,aspect),"object camera focus rejected");const auto camera=GetStrategyCameraState(aspect);ObjectNeed(bool(camera),"object camera state missing");const Backend::LogicalPoint anchor{viewport->logical.left+viewport->logical.width*.5,viewport->logical.top+viewport->logical.height*.5};const float yaw=this->pose*90.f;ObjectNeed(HandleStrategyPointer(StrategyPointerAction::RotateBegin,anchor,*viewport,{Backend::PointerConsumer::World}),"object native rotation begin rejected");ObjectNeed(HandleStrategyPointer(StrategyPointerAction::Drag,{anchor.x-4*(yaw-camera->yaw),anchor.y-4*(55-camera->pitch)},*viewport,{Backend::PointerConsumer::World}),"object native rotation rejected");HandleStrategyPointer(StrategyPointerAction::End,anchor,*viewport,{Backend::PointerConsumer::World});this->phase=3;MarkWholeScreenDirty();return false;}
	const float aspect=float(frame.extent.drawable_width)/frame.extent.drawable_height;const auto desired=GetStrategyCameraState(aspect),shown=GetStrategyPresentationCamera(aspect);if(!desired || !shown || std::abs(desired->distance-shown->distance)>.01f || std::hypot(desired->target.x-shown->target.x,desired->target.y-shown->target.y,desired->target.z-shown->target.z)>.01f || std::abs(std::remainder(desired->yaw-shown->yaw,360.f))>.01f || std::abs(desired->pitch-shown->pitch)>.01f)return false;
	const auto viewport=GetNativeStrategyViewport();const auto submitted=viewport?GetStrategyFrameCamera(*viewport):std::nullopt;if(!submitted || submitted->matrices.view_projection.values!=frame.camera.view_projection.values)return false;
	ObjectNeed(InfoMapBytes()==this->map && Company::Get(this->owner)->money==this->money && this->random==std::array<uint32_t,2>{_random.state[0],_random.state[1]},"object renderer changed map money or RNG");ObjectNeed(size_t(std::ranges::count(frame.ObjectFacets(),key,&Picking::InspectionFacet::key))==triangles,"object logical exact facet mismatch");
	World3DVisualCapture oracle;std::string why;ObjectNeed(driver.world3d_runtime_owner->CaptureVisual(oracle,why),why);size_t pixels=0,ground=0,ghost=0;bool picked=false,ground_picked=false;
	for(uint32_t y=0;y<oracle.ids.height;++y)for(uint32_t x=0;x<oracle.ids.width;++x){const auto *rgb=oracle.ids.rgba.data()+4*(size_t(y)*oracle.ids.width+x);const auto semantic=oracle.ids.table.Decode({rgb[0],rgb[1],rgb[2]});if(!semantic)continue;if(floors.contains(semantic->object) && semantic->layer==Scene::RenderLayer::OpaqueObjects){++ground;if(!ground_picked){const auto hit=runtime.PickScene({int(x),int(y)},frame.extent,_screen.width,_screen.height,frame.generation,Snapshot::LatestTickSnapshot());ground_picked=hit && hit->key==key;}}if(semantic->object!=key)continue;++pixels;ghost+=semantic->layer==Scene::RenderLayer::Transparent;if(!picked){const auto hit=runtime.PickScene({int(x),int(y)},frame.extent,_screen.width,_screen.height,frame.generation,Snapshot::LatestTickSnapshot());picked=hit && hit->key==key;}}
	const auto name="object-climate-"+std::to_string(this->climate)+"-type-"+std::to_string(site.type)+"-size-"+std::to_string(site.size)+"-yaw-"+std::to_string(this->pose*90)+"-control-"+std::to_string(this->control)+".png";ObjectCapture(driver,name);
	std::printf("W44-004 observation climate=%u type=%u size=%u yaw=%u control=%u pixels=%zu ground=%zu picked=%u groundPicked=%u x=%u y=%u\n",this->climate,site.type,site.size,this->pose*90,this->control,pixels,ground,unsigned(picked),unsigned(ground_picked),TileX(native->location.tile),TileY(native->location.tile));std::fflush(stdout);
	const bool upper=site.type!=4 || site.size>=2;if(this->control==2)ObjectNeed(pixels==0 && ground>0 && ground_picked,"hidden object upper/opaque ground mismatch");else{ObjectNeed(upper?(pixels>0 && picked):(pixels==0 && ground>0 && ground_picked),"object visible pixels or native logical picking missing");ObjectNeed(ghost==(this->control==1?pixels:0),"object GPU visibility layer mismatch");}
	++this->captures;std::printf("W44-004 climate=%u type=%u size=%u yaw=%u control=%u upperPixels=%zu groundPixels=%zu exactFacets=%zu mapMoneyRNG=unchanged physicalFocusTest=0\n",this->climate,site.type,site.size,this->pose*90,this->control,pixels,ground,triangles);std::fflush(stdout);
	if(this->control==0){if(site.type==4 && site.size==4 && this->pose==0)this->before_colours=colours;if(++this->pose<4){this->phase=2;return false;}if(site.type==4 && site.size==4){this->pose=0;_transparency_opt.Set(TransparencyOption::Structures);this->control=1;ObjectNeed(bool(Snapshot::PublishAfterGameTick()),"object transparent snapshot missing");this->phase=2;return false;}}
	else if(this->control==1){_invisibility_opt.Set(TransparencyOption::Structures);this->control=2;ObjectNeed(bool(Snapshot::PublishAfterGameTick()),"object hidden snapshot missing");this->phase=2;return false;}
	else if(this->control==2){_transparency_opt.Reset(TransparencyOption::Structures);_invisibility_opt.Reset(TransparencyOption::Structures);AutoRestoreBackup actor(_current_company,this->owner);const auto target=Company::Get(this->owner)->colour==Colours::Red?Colours::DarkBlue:Colours::Red;ObjectNeed(Command<Commands::SetCompanyColour>::Do(DoCommandFlag::Execute,LiveryScheme::Default,true,target).Succeeded(),"native company colour command rejected");ObjectNeed(bool(Snapshot::PublishAfterGameTick()),"object recolour snapshot missing");this->Freeze();this->control=3;this->phase=2;return false;}
	else ObjectNeed(colours!=this->before_colours,"actual native company colour failed to replace object surfaces");
	if(++this->index==this->sites.size()){if(++this->climate==4){ObjectNeed(this->types.size()==5 && this->sizes.size()==5,"object native type/HQ coverage incomplete");std::printf("W44-004 nativeTypes=%zu hqSizes=%zu captures=%u physicalFocusTest=0\n",this->types.size(),this->sizes.size(),this->captures);return true;}this->phase=0;}else this->phase=1;MarkWholeScreenDirty();return false;
}
}

TEST_CASE("native W44-004 four climates object solids four yaw and company colours without physical focus", "[.world3d-native]") {
	const char *scratch=std::getenv("TMPDIR");REQUIRE(scratch);ObjectNativeProbe probe;AutoRestoreBackup transparency(_transparency_opt);AutoRestoreBackup invisibility(_invisibility_opt);std::vector<std::string> values{NSBundle.mainBundle.executablePath.fileSystemRepresentation,"-x","-Q","-c",std::string(scratch)+"/objects.cfg","-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null","-I","OpenGFX","-S","NoSound","-M","NoMusic"};std::vector<std::string_view> args;for(const auto &v:values)args.push_back(v);std::atomic<bool> done{false},queued{false},complete{false};std::string error;
	std::thread observer([&]{const auto deadline=std::chrono::steady_clock::now()+std::chrono::seconds(600);while(!done){auto *video=VideoDriver::GetInstance();if(video && Frontend::ProcessRenderGuard().Trace().native_presents>=3 && !queued.exchange(true))video->QueueOnMainThread([&]{try{if(probe.Tick(*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()))){complete=true;_exit_game=true;}}catch(const std::exception &e){error=e.what();std::fprintf(stderr,"W44-004 native failure: %s\n",error.c_str());std::fflush(stderr);_exit_game=true;}queued=false;});if(std::chrono::steady_clock::now()>deadline){if(video)video->QueueOnMainThread([&]{error="object native GPU timeout";_exit_game=true;});return;}std::this_thread::sleep_for(std::chrono::milliseconds(10));}});
	const auto result=openttd_main(args);done=true;observer.join();INFO(error);CHECK(result==0);REQUIRE(error.empty());REQUIRE(complete);const auto trace=Frontend::ProcessRenderGuard().Trace();CHECK(trace.classic[0]==0);CHECK(trace.classic[1]>0);CHECK(trace.classic[2]>0);CHECK(Frontend::ProcessRenderGuard().ValidateNativeRun());
}
#endif
