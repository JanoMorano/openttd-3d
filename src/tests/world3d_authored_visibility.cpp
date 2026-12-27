/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../core/format.hpp"
#include "../world3d/frontend/town_presenter.h"
#include "../world3d/frontend/object_presenter.h"
#include "../world3d/snapshot/content_hash.h"
#include <bit>
#include <filesystem>
#include <fstream>
#include <set>
#include "../safeguards.h"
using namespace World3D;
namespace {
std::string AuthoredBytes(const char *name) {
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/structures"/name);REQUIRE(file);return {std::istreambuf_iterator<char>(file),{}};
}
Frontend::TownAppearance VisibilityTowns() {const auto art=Frontend::ReadTownAppearance(AuthoredBytes("towns.vox.json"));REQUIRE(art);return art.Value();}
Frontend::ObjectAppearance VisibilityObjects() {const auto art=Frontend::ReadObjectAppearance(AuthoredBytes("objects.vox.json"));REQUIRE(art);return art.Value();}
Frontend::ObjectPalette VisibilityColours() {Frontend::ObjectPalette out;for(unsigned i=0;i<out.size();++i)out[i]={float(i)/15,.25f,1-float(i)/15,1};return out;}
Snapshot::StructureRecord VisibilityHouse(unsigned id,const Frontend::TownAppearance &art,uint8_t stage=3,uint8_t orientation=0) {
	Snapshot::StructureRecord s{{RenderObjectCategory::House,975,9},15,15};s.kind=Snapshot::StructureClass::House;s.type_id=id;s.construction_state=stage;s.orientation=orientation;s.footprint_x=art.houses[id].width;s.footprint_y=art.houses[id].length;return s;
}
Snapshot::StructureRecord VisibilityObject(unsigned id,uint8_t stage=0) {
	Snapshot::StructureRecord s{{RenderObjectCategory::Object,7,9},15,15};s.kind=Snapshot::StructureClass::Object;s.type_id=id;s.orientation=0;s.animation_frame=stage;s.footprint_x=s.footprint_y=id==4?2:1;s.owner=0;return s;
}
std::shared_ptr<Snapshot::WorldSnapshot> VisibilityRoot(std::span<const Snapshot::StructureRecord> rows,uint8_t climate=0,uint8_t quality=3,uint8_t base=4) {
	auto root=std::make_shared<Snapshot::WorldSnapshot>();root->world_epoch=9;root->revision=1;root->width=root->height=64;
	std::map<Snapshot::ChunkAddress,Snapshot::ChunkSnapshot> source;
	for(const auto &s:rows) {
		source[{s.x/16,s.y/16}].structures.push_back(s);
		for(unsigned y=s.y;y<s.y+s.footprint_y;++y)for(unsigned x=s.x;x<s.x+s.footprint_x;++x) {
			Snapshot::TerrainRecord tile{{RenderObjectCategory::Tile,y*64+x,9},x,y};tile.tile_class=s.kind==Snapshot::StructureClass::House?Snapshot::TileClass::House:Snapshot::TileClass::Object;tile.base_height=base;source[{x/16,y/16}].terrain.push_back(tile);
		}
	}
	auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>();
	for(auto &[key,c]:source)(*chunks)[key]={std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::move(c.terrain)),std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(),std::make_shared<const std::vector<Snapshot::StructureRecord>>(std::move(c.structures)),std::make_shared<const std::vector<Snapshot::VegetationRecord>>(),std::make_shared<const std::vector<Snapshot::DeviceRecord>>()};
	root->chunks=chunks;root->vehicles=std::make_shared<const std::vector<Snapshot::VehicleRecord>>();root->effects=std::make_shared<const std::vector<Snapshot::EffectRecord>>();auto prefs=std::make_shared<Snapshot::PresentationState>();prefs->climate=climate;prefs->voxel_detail=quality;prefs->companies.push_back({0,1,{}});root->presentation=prefs;return root;
}
// Independent clip-space oracle: transform all eight complete-output AABB corners.
// The builder's production frustum helper is deliberately not used here.
Mat4 AuthoredVolume(float x0,float x1,float y0,float y1,float z0,float z1,float angle=0) {
	const float c=std::cos(angle),s=std::sin(angle),sx=2/(x1-x0),sy=2/(y1-y0),sz=1/(z1-z0),cx=(x0+x1)*.5f,cz=(z0+z1)*.5f;
	Mat4 out;out.values={c*sx,0,-s*sz,0, 0,sy,0,0, s*sx,0,c*sz,0, -(c*cx+s*cz)*sx,-(y1+y0)/(y1-y0),.5f-(-s*cx+c*cz)*sz,1};return out;
}
bool AuthoredVisible(Bounds3 bounds,const Mat4 &matrix) {
	std::array<bool,6> outside;outside.fill(true);
	for(float x:{bounds.min.x,bounds.max.x})for(float y:{bounds.min.y,bounds.max.y})for(float z:{bounds.min.z,bounds.max.z}) {
		const std::array<double,4> p{x,y,z,1};std::array<double,4> clip{};for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c)clip[r]+=matrix.values[c*4+r]*p[c];
		const std::array<double,6> d{clip[3]+clip[0],clip[3]-clip[0],clip[3]+clip[1],clip[3]-clip[1],clip[2],clip[3]-clip[2]};for(unsigned i=0;i<6;++i)outside[i]=outside[i] && d[i]<-1e-6;
	}
	return std::none_of(outside.begin(),outside.end(),[](bool value){return value;});
}
template <typename T> bool SameAuthoredStream(const std::vector<T> &a,const std::vector<T> &b) {const auto aa=std::as_bytes(std::span(a)),bb=std::as_bytes(std::span(b));return std::equal(aa.begin(),aa.end(),bb.begin(),bb.end());}
bool SameAuthoredMesh(const Scene::MeshDescriptor &a,const Scene::MeshDescriptor &b) {
	return SameAuthoredStream(a.positions,b.positions) && SameAuthoredStream(a.normals,b.normals) && SameAuthoredStream(a.tangents,b.tangents) && SameAuthoredStream(a.uv0,b.uv0) && SameAuthoredStream(a.colours,b.colours) && SameAuthoredStream(a.company_mask,b.company_mask) && a.indices==b.indices && std::bit_cast<std::array<std::byte,sizeof(Bounds3)>>(a.bounds)==std::bit_cast<std::array<std::byte,sizeof(Bounds3)>>(b.bounds);
}
RenderObjectKey AuthoredGroup(const Frontend::FacilityModel &model,const Snapshot::WorldSnapshot &root) {
	if(model.inspection_key.IsValid())return model.inspection_key;
	if(model.key.category!=RenderObjectCategory::Tile)return model.key;
	for(const auto &[address,c]:*root.chunks)for(const auto &s:*c.structures)if(model.x>=s.x && model.x<s.x+s.footprint_x && model.y>=s.y && model.y<s.y+s.footprint_y)return s.key;
	FAIL("authored ground has no source group");return {};
}
void CheckAuthoredAdmission(const std::vector<Frontend::FacilityModel> &selected,const std::vector<Frontend::FacilityModel> &complete,const Snapshot::WorldSnapshot &root,const Mat4 &matrix) {
	std::map<RenderObjectKey,std::set<RenderObjectKey>> all_groups,shown_groups;std::set<RenderObjectKey> required;
	for(const auto &model:complete) {const auto group=AuthoredGroup(model,root);REQUIRE(all_groups[group].insert(model.key).second);if(AuthoredVisible(model.mesh.bounds,matrix))required.insert(group);}
	for(const auto &model:selected) {
		const auto at=std::ranges::find(complete,model.key,&Frontend::FacilityModel::key);REQUIRE(at!=complete.end());const auto group=AuthoredGroup(model,root);REQUIRE(shown_groups[group].insert(model.key).second);
		CHECK(model.x==at->x);CHECK(model.y==at->y);CHECK(model.inspection_key==at->inspection_key);CHECK(model.signature==at->signature);CHECK(SameAuthoredMesh(model.mesh,at->mesh));
	}
	// Conservative extra groups are allowed; clipping pieces out of an admitted group is not.
	for(const auto key:required)CHECK(shown_groups.contains(key));
	for(const auto &[key,parts]:shown_groups)CHECK(parts==all_groups.at(key));
}
Bounds3 AuthoredBounds(const std::vector<Frontend::FacilityModel> &models) {
	REQUIRE_FALSE(models.empty());auto bounds=models.front().mesh.bounds;
	for(const auto &model:models) {const auto &b=model.mesh.bounds;bounds.min={std::min(bounds.min.x,b.min.x),std::min(bounds.min.y,b.min.y),std::min(bounds.min.z,b.min.z)};bounds.max={std::max(bounds.max.x,b.max.x),std::max(bounds.max.y,b.max.y),std::max(bounds.max.z,b.max.z)};}return bounds;
}
Frontend::GeometryView AuthoredView(const Mat4 &matrix,uint8_t lod=0) {Frontend::GeometryView view;view.forced_lod=lod;view.object_view_projection=matrix;return view;}
}
TEST_CASE("W44-010 direct authored town and object builders omit disjoint logical groups") {
	const auto towns=VisibilityTowns();const auto objects=VisibilityObjects();const auto palette=VisibilityColours();const auto view=AuthoredView(AuthoredVolume(100,110,0,100,100,110));
	const std::array houses{VisibilityHouse(7,towns)};const auto house_root=VisibilityRoot(houses);const auto all_houses=Frontend::BuildVoxelTowns(*house_root,towns);REQUIRE(all_houses);REQUIRE_FALSE(all_houses->empty());const auto hidden_houses=Frontend::BuildVoxelTowns(*house_root,towns,view);REQUIRE(hidden_houses);CHECK(hidden_houses->empty());
	const std::array headquarters{VisibilityObject(4,4)};const auto object_root=VisibilityRoot(headquarters);const auto all_objects=Frontend::BuildVoxelObjects(*object_root,objects,palette);REQUIRE(all_objects);REQUIRE_FALSE(all_objects->empty());const auto hidden_objects=Frontend::BuildVoxelObjects(*object_root,objects,palette,view);REQUIRE(hidden_objects);CHECK(hidden_objects->empty());
}
TEST_CASE("W44-010 direct town admission retains exact complete root state orientation and detail geometry") {
	const auto art=VisibilityTowns();unsigned roots=0,cases=0;std::set<uint8_t> qualities,lods,climates;
	for(unsigned id=0;id<art.houses.size();++id)if(art.houses[id].root==id) {
		++roots;for(uint8_t stage=0;stage<4;++stage)for(uint8_t orientation=0;orientation<4;++orientation) {
			// Every root/state/orientation; cycle quality, LOD and an allowed climate instead of a large Cartesian repetition.
			const uint8_t quality=(id+stage+orientation)%4,lod=(id+stage*4+orientation)%3;uint8_t climate=(id+stage+orientation)%4;while(!(art.houses[id].climates&(1u<<climate)))climate=(climate+1)%4;
			CAPTURE(id,stage,orientation,quality,lod,climate);qualities.insert(quality);lods.insert(lod);climates.insert(climate);const std::array rows{VisibilityHouse(id,art,stage,orientation)};const auto root=VisibilityRoot(rows,climate,quality);const auto hash=Snapshot::HashContent(*root);Frontend::GeometryView full;full.forced_lod=lod;const auto complete=Frontend::BuildVoxelTowns(*root,art,full);REQUIRE(complete);REQUIRE(complete->size()==1u+rows[0].footprint_x*rows[0].footprint_y);const auto bounds=AuthoredBounds(*complete);
			const auto matrix=cases%2?AuthoredVolume(bounds.max.x,bounds.max.x+1,bounds.min.y-.1f,bounds.max.y+.1f,bounds.min.z-.1f,bounds.max.z+.1f):AuthoredVolume(bounds.min.x-.5f,bounds.max.x+.5f,bounds.max.y-.02f,bounds.max.y+.02f,bounds.min.z-.5f,bounds.max.z+.5f,.785398163f);
			const auto selected=Frontend::BuildVoxelTowns(*root,art,AuthoredView(matrix,lod));REQUIRE(selected);CheckAuthoredAdmission(*selected,*complete,*root,matrix);CHECK(Snapshot::HashContent(*root)==hash);++cases;
		}
	}
	CHECK(roots==94);CHECK(cases==1504);CHECK(qualities.size()==4);CHECK(lods.size()==3);CHECK(climates.size()==4);
}
TEST_CASE("W44-010 direct object admission retains exact types HQ stages climates quality and LOD") {
	const auto art=VisibilityObjects();const auto palette=VisibilityColours();unsigned cases=0;
	for(unsigned type=0;type<5;++type)for(uint8_t stage=0;stage<(type==4?5:1);++stage)for(uint8_t climate=0;climate<4;++climate)for(uint8_t quality=0;quality<4;++quality)for(uint8_t lod=0;lod<3;++lod) {
		CAPTURE(type,stage,climate,quality,lod);const std::array rows{VisibilityObject(type,stage)};const auto root=VisibilityRoot(rows,climate,quality);const auto hash=Snapshot::HashContent(*root);Frontend::GeometryView full;full.forced_lod=lod;const auto complete=Frontend::BuildVoxelObjects(*root,art,palette,full);REQUIRE(complete);const auto bounds=AuthoredBounds(*complete);
		const auto matrix=cases%2?AuthoredVolume(bounds.max.x,bounds.max.x+1,bounds.min.y-.1f,bounds.max.y+.1f,bounds.min.z-.1f,bounds.max.z+.1f):AuthoredVolume(bounds.min.x-.5f,bounds.max.x+.5f,bounds.max.y-.01f,bounds.max.y+.02f,bounds.min.z-.5f,bounds.max.z+.5f,.785398163f);
		const auto selected=Frontend::BuildVoxelObjects(*root,art,palette,AuthoredView(matrix,lod));REQUIRE(selected);CheckAuthoredAdmission(*selected,*complete,*root,matrix);CHECK(Snapshot::HashContent(*root)==hash);++cases;
	}
	CHECK(cases==432);
}
TEST_CASE("W44-010 direct authored admission retains tall and cross chunk groups through rotated edge views") {
	const auto towns=VisibilityTowns();unsigned tallest=0,orientation=0,height=0;for(unsigned id=0;id<towns.houses.size();++id)if(towns.houses[id].root==id)for(unsigned v=0;v<4;++v)if(towns.houses[id].draws[v*4+3].height>height){height=towns.houses[id].draws[v*4+3].height;tallest=id;orientation=v;}
	uint8_t climate=0;while(!(towns.houses[tallest].climates&(1u<<climate)))++climate;
	const std::array rows{VisibilityHouse(tallest,towns,3,orientation)};const auto root=VisibilityRoot(rows,climate,3,255);const auto complete=Frontend::BuildVoxelTowns(*root,towns);REQUIRE(complete);const auto bounds=AuthoredBounds(*complete);REQUIRE(bounds.max.y>66);
	for(const auto &matrix:{AuthoredVolume(14,18,66,bounds.max.y+.1f,14,18,.785398163f),AuthoredVolume(bounds.max.x,bounds.max.x+1,63,70,14,18)}) {const auto selected=Frontend::BuildVoxelTowns(*root,towns,AuthoredView(matrix));REQUIRE(selected);REQUIRE_FALSE(selected->empty());CheckAuthoredAdmission(*selected,*complete,*root,matrix);}
	const auto objects=VisibilityObjects();const auto palette=VisibilityColours();const std::array hq{VisibilityObject(4,4)};const auto cross=VisibilityRoot(hq);REQUIRE(cross->chunks->size()==4);const auto all=Frontend::BuildVoxelObjects(*cross,objects,palette);REQUIRE(all);const auto matrix=AuthoredVolume(16.5f,17.5f,0,10,16.5f,17.5f,.785398163f);const auto selected=Frontend::BuildVoxelObjects(*cross,objects,palette,AuthoredView(matrix));REQUIRE(selected);REQUIRE_FALSE(selected->empty());CheckAuthoredAdmission(*selected,*all,*cross,matrix);
}
TEST_CASE("W44-010 direct authored admission still rejects invalid offscreen source records and footprints") {
	const auto towns=VisibilityTowns();const auto objects=VisibilityObjects();const auto palette=VisibilityColours();const auto offscreen=AuthoredView(AuthoredVolume(100,110,0,100,100,110));
	for(unsigned mutation=0;mutation<4;++mutation) {
		CAPTURE(mutation);auto house=VisibilityHouse(7,towns);if(mutation==0)house.key.generation=0;if(mutation==1)house.construction_state=4;if(mutation==2)house.orientation=4;if(mutation==3)house.type_id=110;const std::array rows{house};CHECK_FALSE(Frontend::BuildVoxelTowns(*VisibilityRoot(rows),towns,offscreen));
		auto object=VisibilityObject(4,4);if(mutation==0)object.key.generation=0;if(mutation==1)object.animation_frame=5;if(mutation==2)object.owner=3;if(mutation==3)object.orientation=1;const std::array object_rows{object};CHECK_FALSE(Frontend::BuildVoxelObjects(*VisibilityRoot(object_rows),objects,palette,offscreen));
	}
	const std::array house{VisibilityHouse(7,towns)};auto missing=VisibilityRoot(house);auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*missing->chunks);REQUIRE(chunks->erase({0,1})==1);missing->chunks=chunks;CHECK_FALSE(Frontend::BuildVoxelTowns(*missing,towns,offscreen));
	const std::array hq{VisibilityObject(4,4)};missing=VisibilityRoot(hq);chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*missing->chunks);REQUIRE(chunks->erase({1,1})==1);missing->chunks=chunks;CHECK_FALSE(Frontend::BuildVoxelObjects(*missing,objects,palette,offscreen));
}

TEST_CASE("W44-010 town chunk preparation matches direct geometry across views LOD and source replacement") {
	const auto art=VisibilityTowns();
	const auto check=[&](Frontend::TownComponentCache &cache,const auto &root,const Frontend::GeometryView &view){
		const auto expected=Frontend::BuildVoxelTowns(*root,art,view),actual=cache.Prepare(root,view);
		REQUIRE(expected);REQUIRE(actual);REQUIRE(actual->size()==expected->size());
		for(size_t i=0;i<expected->size();++i){const auto &a=(*actual)[i],&b=(*expected)[i];CHECK(a.key==b.key);CHECK(a.signature==b.signature);CHECK(a.inspection_key==b.inspection_key);CHECK(a.x==b.x);CHECK(a.y==b.y);CHECK(SameAuthoredMesh(a.mesh,b.mesh));}
	};
	const auto away=AuthoredView(AuthoredVolume(100,110,0,100,100,110));
	for(unsigned id=0;id<art.houses.size();++id)if(art.houses[id].root==id) {
		CAPTURE(id);const std::array rows{VisibilityHouse(id,art)};const auto root=VisibilityRoot(rows);const auto hash=Snapshot::HashContent(*root);Frontend::TownComponentCache cache(art);
		for(uint8_t lod=0;lod<3;++lod){const auto near=AuthoredView(AuthoredVolume(14,18,0,10,14,18,.3f),lod);auto far=away;far.forced_lod=lod;check(cache,root,near);check(cache,root,far);check(cache,root,near);}
		cache.Clear();check(cache,root,away);CHECK(Snapshot::HashContent(*root)==hash);
	}
	auto near=VisibilityHouse(7,art),far=VisibilityHouse(0,art);far.x=far.y=40;far.key.authoritative_id=2600;
	auto other=VisibilityHouse(0,art);other.x=4;other.y=5;other.key.authoritative_id=324;
	const std::array rows{near,far,other};const auto root=VisibilityRoot(rows);Frontend::TownComponentCache cache(art);
	const auto view=AuthoredView(AuthoredVolume(14,18,0,10,14,18));check(cache,root,view);check(cache,root,view);
	for(const auto camera:{Vec3{0,5,0},Vec3{64,20,64},Vec3{200,20,0},Vec3{0,5,0}}){auto mixed=view;mixed.camera=camera;check(cache,root,mixed);check(cache,root,mixed);}
	// A changed offscreen record must undergo full validation even if its domains
	// were already visited by an earlier snapshot from the same world.
	auto invalid=std::make_shared<Snapshot::WorldSnapshot>(*root);auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*root->chunks);
	auto structures=std::make_shared<std::vector<Snapshot::StructureRecord>>(*chunks->at({2,2}).structures);structures->front().type_id=110;chunks->at({2,2}).structures=structures;invalid->chunks=chunks;++invalid->revision;
	CHECK_FALSE(cache.Prepare(invalid,view));check(cache,root,view);
	auto edited=std::make_shared<Snapshot::WorldSnapshot>(*root);chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*root->chunks);
	auto terrain=std::make_shared<std::vector<Snapshot::TerrainRecord>>(*chunks->at({0,1}).terrain);REQUIRE_FALSE(terrain->empty());for(auto &t:*terrain)t.base_height+=3;chunks->at({0,1}).terrain=terrain;edited->chunks=chunks;++edited->revision;
	check(cache,edited,view);check(cache,edited,view);check(cache,root,view);
	auto epoch=std::make_shared<Snapshot::WorldSnapshot>(*root);++epoch->world_epoch;check(cache,epoch,view);check(cache,epoch,view);
}

TEST_CASE("W44-009 authored object faces carry real UV quads instead of a degenerate origin") {
	const auto objects=VisibilityObjects();const auto palette=VisibilityColours();
	const std::array rows{VisibilityObject(4,4)};const auto root=VisibilityRoot(rows);const auto hash=Snapshot::HashContent(*root);
	const auto models=Frontend::BuildVoxelObjects(*root,objects,palette);REQUIRE(models);REQUIRE_FALSE(models->empty());
	std::set<std::pair<float,float>> corners;size_t textured=0,vertices=0,degenerate=0;
	for(const auto &model:*models) {
		const auto &mesh=model.mesh;REQUIRE(mesh.uv0.size()==mesh.positions.size());
		vertices+=mesh.uv0.size();
		bool any=false;
		for(const auto &uv:mesh.uv0){corners.emplace(uv[0],uv[1]);if(uv[0]!=0 || uv[1]!=0)any=true;else ++degenerate;}
		if(any)++textured;
	}
	// A box face maps to the full unit quad, so all four corners must appear.
	for(const auto &corner:{std::pair<float,float>{0,0},{1,0},{1,1},{0,1}})CHECK(corners.contains(corner));
	CHECK(textured>0);
	// Every UV stays inside the unit square, so an atlas patch rect can carry it unchanged.
	for(const auto &[u,v]:corners){CHECK(u>=0);CHECK(u<=1);CHECK(v>=0);CHECK(v<=1);}
	fmt::print("W44-009 object_uv models={} textured={} vertices={} origin_uvs={} distinct={}\n",models->size(),textured,vertices,degenerate,corners.size());std::fflush(stdout);
	CHECK(Snapshot::HashContent(*root)==hash);
}

TEST_CASE("W44-009 authored object meshes carry per-face material groups as an exact partition") {
	const auto objects=VisibilityObjects();const auto palette=VisibilityColours();
	size_t multi=0,grouped=0,runs=0;
	for(unsigned type=0;type<5;++type)for(unsigned stage=0;stage<4;++stage) {
		CAPTURE(type,stage);
		const std::array rows{VisibilityObject(type,stage)};const auto root=VisibilityRoot(rows);
		const auto models=Frontend::BuildVoxelObjects(*root,objects,palette);REQUIRE(models);
		for(const auto &model:*models) {
			if(model.groups.empty())continue; // The bought-land ground follows native triangles, not boxes.
			++grouped;runs+=model.groups.size();
			uint32_t at=0;std::set<uint8_t> materials;
			for(const auto &group:model.groups) {
				CHECK(group.first_index==at); // Ordered and contiguous.
				CHECK(group.index_count>0);
				CHECK(group.index_count%3==0); // Whole triangles only.
				CHECK(group.material<=32);
				at+=group.index_count;materials.insert(group.material);
			}
			CHECK(at==model.mesh.indices.size()); // Exact partition, nothing outside a group.
			if(materials.size()>1)++multi;
		}
	}
	CHECK(grouped>0);
	// A single mesh must be able to carry more than one material, which is the point of the groups.
	CHECK(multi>0);
	fmt::print("W44-009 object_groups meshes={} runs={} multi_material={}\n",grouped,runs,multi);std::fflush(stdout);
}
