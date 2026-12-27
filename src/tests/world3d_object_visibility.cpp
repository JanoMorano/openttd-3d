/* OpenTTD-3D, GNU GPL version 2. Conservative authored-object frustum admission. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/snapshot/content_hash.h"
#include <bit>
#include "../safeguards.h"
using namespace World3D;
namespace {
class ObjectVisibilitySource final : public Snapshot::WorldSource {
public:
	uint32_t Width() const override {return 64;}
	uint32_t Height() const override {return 32;}
	uint64_t Revision() const override {return 1;}
	Snapshot::EntitySnapshot ReadEntities() const override {return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress address) const override {
		Snapshot::ChunkSnapshot out;
		for(uint32_t y=address.y*16;y<address.y*16+16;++y)for(uint32_t x=address.x*16;x<address.x*16+16;++x){
			Snapshot::TerrainRecord tile{{RenderObjectCategory::Tile,y*Width()+x,7},x,y};tile.tile_class=Snapshot::TileClass::Clear;tile.base_height=y>=16?255:4;
			Snapshot::InfrastructureRecord support;support.key=tile.key;support.x=x;support.y=y;support.rail_type=0;
			if((y==7 && (x==14 || x==33 || x==47)) || (y==23 && x==55)){
				tile.tile_class=Snapshot::TileClass::Station;
				Snapshot::StructureRecord s{{RenderObjectCategory::Station,x==14 || x==33?9u:x==47?10u:11u,7},x,y};s.kind=Snapshot::StructureClass::Station;s.type_id=x==33?3:0;s.orientation=0;
				if(x==33){support.road_type=0;support.tram_type=63;support.road_connections=8;}
				out.structures.push_back(s);
			}
			if(x==15 && y==20){Snapshot::StructureRecord s{{RenderObjectCategory::Object,77,7},x,y};s.kind=Snapshot::StructureClass::Object;s.orientation=0;s.footprint_x=3;out.structures.push_back(s);}
			if(x==3 && y==23){tile.tile_class=Snapshot::TileClass::House;Snapshot::StructureRecord s{{RenderObjectCategory::House,88,7},x,y};s.kind=Snapshot::StructureClass::House;s.orientation=0;s.construction_state=3;out.structures.push_back(s);}
			out.terrain.push_back(tile);out.infrastructure.push_back(support);
		}return out;
	}
};
auto ObjectVisibilityRoot(){ObjectVisibilitySource source;Snapshot::SnapshotBuilder builder;return builder.BuildAfterTick(source,{},{},{},7);}
Frontend::RailFacilityAppearance ObjectVisibilityRail(){Frontend::RailFacilityAppearance art;art.colours.fill({120,160,190,255});return art;}
Frontend::RoadFacilityAppearance ObjectVisibilityRoad(){Frontend::RoadFacilityAppearance art;art.colours.fill({150,120,90,255});return art;}
Frontend::TownAppearance ObjectVisibilityTown(){Frontend::TownAppearance art;art.colours.fill({180,160,120,255});for(unsigned i=0;i<art.houses.size();++i)art.houses[i].root=uint8_t(i);auto &house=art.houses[0];house.width=house.length=1;house.climates=1;for(auto &draw:house.draws){draw.width=draw.length=16;draw.height=127;draw.bare=false;}return art;}

// Orthographic test volume, optionally rotated around world Y. Unlike production
// plane extraction, the oracle below transforms all eight corners to clip space.
Mat4 ObjectVolume(float x0,float x1,float y0,float y1,float z0,float z1,float angle=0){
	const float c=std::cos(angle),s=std::sin(angle),sx=2/(x1-x0),sy=2/(y1-y0),sz=1/(z1-z0);
	Mat4 m;m.values={c*sx,0,-s*sz,0, 0,sy,0,0, s*sx,0,c*sz,0, -(x1+x0)/(x1-x0),-(y1+y0)/(y1-y0),-z0/(z1-z0),1};return m;
}
bool ObjectBoundsVisible(Bounds3 bounds,const Mat4 &matrix){
	std::array<bool,6> outside;outside.fill(true);
	for(float x:{bounds.min.x,bounds.max.x})for(float y:{bounds.min.y,bounds.max.y})for(float z:{bounds.min.z,bounds.max.z}){
		const std::array<double,4> point{x,y,z,1};std::array<double,4> clip{};
		for(unsigned r=0;r<4;++r)for(unsigned c=0;c<4;++c)clip[r]+=matrix.values[c*4+r]*point[c];
		const std::array<double,6> distance{clip[3]+clip[0],clip[3]-clip[0],clip[3]+clip[1],clip[3]-clip[1],clip[2],clip[3]-clip[2]};
		for(unsigned p=0;p<6;++p)outside[p]=outside[p] && distance[p]<-1e-6;
	}
	return std::none_of(outside.begin(),outside.end(),[](bool value){return value;});
}
template <typename T> void ObjectBits(const T &a,const T &b){CHECK(std::bit_cast<std::array<std::byte,sizeof(T)>>(a)==std::bit_cast<std::array<std::byte,sizeof(T)>>(b));}
template <typename T> void ObjectStream(const std::vector<T> &a,const std::vector<T> &b){REQUIRE(a.size()==b.size());for(size_t i=0;i<a.size();++i)ObjectBits(a[i],b[i]);}
void ObjectMesh(const Scene::MeshDescriptor &a,const Scene::MeshDescriptor &b){ObjectStream(a.positions,b.positions);ObjectStream(a.normals,b.normals);ObjectStream(a.tangents,b.tangents);ObjectStream(a.uv0,b.uv0);ObjectStream(a.colours,b.colours);ObjectStream(a.company_mask,b.company_mask);CHECK(a.indices==b.indices);ObjectBits(a.bounds,b.bounds);}
void ObjectSubset(const Picking::InspectionProxyCapture &actual,const Picking::InspectionProxyCapture &all,const std::optional<Mat4> &matrix){
	std::set<RenderObjectKey> expected;
	for(const auto &source:all.views)if(!matrix || ObjectBoundsVisible(source.actor.pick.bounds,*matrix))expected.insert(source.actor.key);
	REQUIRE(actual.views.size()==expected.size());
	for(const auto &view:actual.views){REQUIRE(expected.contains(view.actor.key));const auto at=std::ranges::find(all.views,view.actor.key,[](const auto &v){return v.actor.key;});REQUIRE(at!=all.views.end());CHECK(view.actor.pick.key==at->actor.pick.key);CHECK(view.actor.pick.layer==at->actor.pick.layer);ObjectBits(view.actor.pick.bounds,at->actor.pick.bounds);ObjectBits(view.actor.transform,at->actor.transform);
		for(size_t part=0;part<5;++part){REQUIRE(bool(view.component_geometry[part])==bool(at->component_geometry[part]));if(view.component_geometry[part])ObjectMesh(*view.component_geometry[part],*at->component_geometry[part]);}
	}
	std::vector<const Picking::InspectionFacet *> facets;for(const auto &facet:all.facets)if(expected.contains(facet.render_key))facets.push_back(&facet);REQUIRE(actual.facets.size()==facets.size());
	for(size_t i=0;i<facets.size();++i){const auto &a=actual.facets[i],&b=*facets[i];CHECK(a.key==b.key);CHECK(a.render_key==b.render_key);CHECK(a.layer==b.layer);CHECK(a.tile==b.tile);for(unsigned c=0;c<3;++c)ObjectBits(a.positions[c],b.positions[c]);CHECK(a.uv0==b.uv0);CHECK(a.coverage==b.coverage);}
}
Frontend::GeometryView ObjectView(Mat4 matrix){Frontend::GeometryView view;view.forced_lod=1;view.object_view_projection=matrix;return view;}
}

TEST_CASE("W44-010 object visibility matches complete bounds including joined roots edge contact and height"){
	const auto root=ObjectVisibilityRoot();REQUIRE(root);const auto hash=Snapshot::HashContent(*root);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));Picking::InspectionProxyScene scene(backend,false,ObjectVisibilityRail(),ObjectVisibilityRoad(),{},ObjectVisibilityTown());Frontend::GeometryView all;all.forced_lod=1;
	REQUIRE(scene.Update(root,true,{},nullptr,all));const auto complete=scene.Capture();REQUIRE(complete);REQUIRE(complete.Value()->views.size()==6);
	const auto joined=std::ranges::find(complete.Value()->views,RenderObjectKey{RenderObjectCategory::Station,9,7},[](const auto &v){return v.actor.key;});REQUIRE(joined!=complete.Value()->views.end());CHECK(joined->actor.pick.tile.x==14);CHECK(joined->actor.pick.bounds.max.x==34);
	const auto high=std::ranges::find(complete.Value()->views,RenderObjectKey{RenderObjectCategory::House,88,7},[](const auto &v){return v.actor.key;});REQUIRE(high!=complete.Value()->views.end());REQUIRE(high->actor.pick.bounds.max.y>66);
	const std::array volumes{ObjectVolume(32,36,0,4,6,9),ObjectVolume(20,21,1,2,7,8),ObjectVolume(48,50,0,4,6,9),ObjectVolume(16,17,63,70,20,21),ObjectVolume(54,57,63,70,22,25),ObjectVolume(54,57,0,4,22,25),ObjectVolume(3,4,66.5f,68,23,24),ObjectVolume(100,110,0,70,0,32),ObjectVolume(10,40,0,70,-30,10,.785398163f)};
	for(const auto &matrix:volumes){const auto view=ObjectView(matrix);REQUIRE(scene.Update(root,true,{},nullptr,view));const auto capture=scene.Capture();REQUIRE(capture);ObjectSubset(*capture.Value(),*complete.Value(),matrix);CHECK(Snapshot::HashContent(*root)==hash);}
	REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-010 object visibility same root view changes retain old captures and permit reentry"){
	const auto root=ObjectVisibilityRoot();REQUIRE(root);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));Picking::InspectionProxyScene scene(backend,false,ObjectVisibilityRail(),ObjectVisibilityRoad(),{},ObjectVisibilityTown());Frontend::GeometryView all;all.forced_lod=1;
	REQUIRE(scene.Update(root,true,{},nullptr,all));const auto complete=scene.Capture();REQUIRE(complete);const auto saved=*complete.Value();
	const auto left=ObjectView(ObjectVolume(32,36,0,4,6,9)),right=ObjectView(ObjectVolume(54,57,63,70,22,25)),empty=ObjectView(ObjectVolume(100,110,0,70,0,32));
	REQUIRE(scene.Update(root,true,{},nullptr,left));const auto first=scene.Capture();REQUIRE(first);ObjectSubset(*first.Value(),saved,left.object_view_projection);
	REQUIRE(scene.Update(root,true,{},nullptr,left));const auto stable=scene.Capture();REQUIRE(stable);CHECK(stable.Value()==first.Value());
	REQUIRE(scene.Update(root,true,{},nullptr,right));const auto moved=scene.Capture();REQUIRE(moved);CHECK(moved.Value()!=first.Value());ObjectSubset(*moved.Value(),saved,right.object_view_projection);
	REQUIRE(scene.Update(root,true,{},nullptr,left));const auto back=scene.Capture();REQUIRE(back);ObjectSubset(*back.Value(),saved,left.object_view_projection);
	REQUIRE(scene.Update(root,true,{},nullptr,empty));const auto none=scene.Capture();REQUIRE(none);CHECK(none.Value()->views.empty());CHECK(none.Value()->facets.empty());CHECK(backend.Objects()->LiveCount()==0);
	REQUIRE(scene.Update(root,true,{},nullptr,all));const auto unrestricted=scene.Capture();REQUIRE(unrestricted);ObjectSubset(*unrestricted.Value(),saved,{});
	REQUIRE(scene.Clear());ObjectSubset(*complete.Value(),saved,{});ObjectSubset(*first.Value(),saved,left.object_view_projection);CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-010 object visibility rejects malformed frusta before scene mutation"){
	const auto root=ObjectVisibilityRoot();REQUIRE(root);Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));Picking::InspectionProxyScene scene(backend,false,ObjectVisibilityRail(),ObjectVisibilityRoad(),{},ObjectVisibilityTown());const auto view=ObjectView(ObjectVolume(32,36,0,4,6,9));
	REQUIRE(scene.Update(root,true,{},nullptr,view));const auto before=scene.Capture();REQUIRE(before);const auto objects=backend.Objects()->LiveCount(),meshes=backend.Meshes()->LiveCount();
	for(unsigned failure=0;failure<2;++failure){auto invalid=view;if(failure==0)invalid.object_view_projection->values[0]=NAN;else invalid.object_view_projection=Mat4{};CHECK_FALSE(scene.Update(root,true,{},nullptr,invalid));const auto after=scene.Capture();REQUIRE(after);CHECK(after.Value()==before.Value());CHECK(backend.Objects()->LiveCount()==objects);CHECK(backend.Meshes()->LiveCount()==meshes);}
	REQUIRE(scene.Clear());REQUIRE(backend.Shutdown());
}
