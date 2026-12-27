/* OpenTTD-3D, GNU GPL version 2. Bounded scenery selection; source snapshots stay whole. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/landscape/chunk_coordinates.h"
#include "../world3d/snapshot/content_hash.h"
#include <bit>
#include <filesystem>
#include <fstream>
#include "../safeguards.h"
using namespace World3D;
namespace {
class VisibilitySource final : public Snapshot::WorldSource {
public:
	uint8_t field=2;uint64_t generation=7,revision=1;
	uint32_t Width() const override {return 48;}
	uint32_t Height() const override {return 16;}
	uint64_t Revision() const override {return this->revision;}
	Snapshot::EntitySnapshot ReadEntities() const override {return {};}
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress address) const override {
		Snapshot::ChunkSnapshot out;const auto bounds=Landscape::BuildChunkBounds(address,Width(),Height());
		for(uint32_t y=0;y<Height();++y)for(uint32_t x=uint32_t(std::max(int64_t{0},bounds->apron.x0));x<uint32_t(std::min(int64_t(Width()),bounds->apron.x1));++x) {
			Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,y*Width()+x,this->generation},x,y};t.base_height=4;t.tile_class=Snapshot::TileClass::Clear;t.ground=Snapshot::GroundClass::Grass;t.density=3;
			if(y==7 && (x==14 || x==15 || x==30 || x==31)){t.ground=Snapshot::GroundClass::Fields;t.field_type=x==15?this->field:7;t.fence_styles=x==15?0:3;}
			if(y==7 && (x==16 || x==32)){t.ground=Snapshot::GroundClass::Rough;t.clear_variant=2;}
			if(y==7 && (x==17 || x==33)){t.ground=Snapshot::GroundClass::Rocks;t.clear_variant=1;}
			out.terrain.push_back(t);Snapshot::InfrastructureRecord support;support.key=t.key;support.x=x;support.y=y;out.infrastructure.push_back(support);
		}return out;
	}
};
Frontend::SceneryAppearance VisibilityArt() {
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/scenery/base.vox.json");REQUIRE(file);const auto art=Frontend::ReadSceneryAppearance(std::string{std::istreambuf_iterator<char>(file),{}});REQUIRE(art);return art.Value();
}
auto VisibilityRoot(const VisibilitySource &source,uint64_t epoch=7) {
	Snapshot::SnapshotBuilder builder;Snapshot::PresentationState prefs;prefs.climate=0;prefs.voxel_detail=1;const auto root=builder.BuildAfterTick(source,{},{},prefs,epoch);REQUIRE(root);return root;
}
template <typename T> void VisibilityBits(const T &a,const T &b) {CHECK(std::bit_cast<std::array<std::byte,sizeof(T)>>(a)==std::bit_cast<std::array<std::byte,sizeof(T)>>(b));}
template <typename T> void VisibilityStream(const std::vector<T> &a,const std::vector<T> &b) {REQUIRE(a.size()==b.size());for(size_t i=0;i<a.size();++i)VisibilityBits(a[i],b[i]);}
void VisibilityMesh(const Scene::MeshDescriptor &a,const Scene::MeshDescriptor &b) {
	VisibilityStream(a.positions,b.positions);VisibilityStream(a.normals,b.normals);VisibilityStream(a.tangents,b.tangents);VisibilityStream(a.uv0,b.uv0);VisibilityStream(a.colours,b.colours);VisibilityStream(a.company_mask,b.company_mask);CHECK(a.indices==b.indices);VisibilityBits(a.bounds,b.bounds);
}
void VisibilityModel(const Frontend::SceneryModel &a,const Frontend::SceneryModel &b) {
	CHECK(a.aggregate.key==b.aggregate.key);CHECK(a.aggregate.inspection_key==b.aggregate.inspection_key);CHECK(a.aggregate.x==b.aggregate.x);CHECK(a.aggregate.y==b.aggregate.y);CHECK(a.aggregate.signature==b.aggregate.signature);VisibilityBits(a.origin,b.origin);
	for(size_t part=0;part<a.parts.size();++part){CHECK(a.parts[part].first_index==b.parts[part].first_index);CHECK(a.parts[part].index_count==b.parts[part].index_count);}VisibilityMesh(a.aggregate.mesh,b.aggregate.mesh);
}
Frontend::GeometryView VisibilityView(std::set<std::pair<uint32_t,uint32_t>> chunks) {Frontend::GeometryView view;view.forced_lod=1;view.scenery_chunks=std::move(chunks);return view;}
/** Column-major orthographic view projection with half extent 16 around @p centre_x, ZeroToOne depth.
 * @param depth World depth between the near and far planes; the band slack is a fraction of it. */
Mat4 VisibilityProjection(float centre_x,float depth=64) {
	constexpr float scale=2.f/32;Mat4 m;
	m.values={scale,0,0,0, 0,scale,0,0, 0,0,1.f/depth,0, -scale*centre_x,-scale*8,.5f,1};return m;
}
Frontend::GeometryView VisibilityBand(std::set<std::pair<uint32_t,uint32_t>> chunks,float centre_x,double margin) {
	auto view=VisibilityView(std::move(chunks));view.object_view_projection=VisibilityProjection(centre_x);view.admission_margin=margin;return view;
}
}

TEST_CASE("W44-010 scenery visibility selected builder output equals unrestricted bitwise subset including apron borders") {
	VisibilitySource source;const auto root=VisibilityRoot(source);const auto hash=Snapshot::HashContent(*root);const auto art=VisibilityArt();Frontend::GeometryView all;all.forced_lod=1;const auto complete=Frontend::BuildVoxelSceneryComponents(*root,art,all);REQUIRE(complete);REQUIRE(complete->size()==8);
	for(const auto &selected:std::vector<std::set<std::pair<uint32_t,uint32_t>>>{{},{{0,0}},{{1,0}},{{2,0}},{{0,0},{2,0}},{{3,0}}}) {
		const auto view=VisibilityView(selected);const auto actual=Frontend::BuildVoxelSceneryComponents(*root,art,view);REQUIRE(actual);std::vector<const Frontend::SceneryModel *> expected;for(const auto &model:*complete)if(selected.contains({model.aggregate.x/16,model.aggregate.y/16}))expected.push_back(&model);REQUIRE(actual->size()==expected.size());for(size_t i=0;i<expected.size();++i)VisibilityModel((*actual)[i],*expected[i]);CHECK(Snapshot::HashContent(*root)==hash);
	}
	// Tile15 is also in chunk1's apron; tile16 is also in chunk0's apron. Selection follows the unique owner.
	const auto left=Frontend::BuildVoxelSceneryComponents(*root,art,VisibilityView({{0,0}})),middle=Frontend::BuildVoxelSceneryComponents(*root,art,VisibilityView({{1,0}}));REQUIRE(left);REQUIRE(middle);REQUIRE(left->size()==2);REQUIRE(middle->size()==4);CHECK((*left)[1].aggregate.x==15);CHECK((*middle)[0].aggregate.x==16);CHECK((*middle)[3].aggregate.x==31);
}

TEST_CASE("W44-010 scenery visibility same root and LOD selection invalidates capture while stable frames reuse handles") {
	VisibilitySource source;const auto root=VisibilityRoot(source);const auto hash=Snapshot::HashContent(*root);const auto art=VisibilityArt();Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));Picking::InspectionProxyScene scene(backend,false,{},{},{},{},{},{},art);
	const auto left=VisibilityView({{0,0}}),middle=VisibilityView({{1,0}});REQUIRE(scene.Update(root,false,{},nullptr,left));const auto first=scene.Capture();REQUIRE(first);REQUIRE(first.Value()->views.size()==2);const auto old_facets=first.Value()->facets;
	REQUIRE(scene.Update(root,false,{},nullptr,left));const auto stable=scene.Capture();REQUIRE(stable);CHECK(stable.Value()==first.Value());for(size_t i=0;i<2;++i)CHECK(stable.Value()->views[i].owned_components==first.Value()->views[i].owned_components);
	REQUIRE(scene.Update(root,false,{},nullptr,middle));const auto moved=scene.Capture();REQUIRE(moved);CHECK(moved.Value()!=first.Value());REQUIRE(moved.Value()->views.size()==4);for(const auto &view:moved.Value()->views)CHECK(view.actor.pick.tile.x/16==1);
	REQUIRE(scene.Update(root,false,{},nullptr,left));const auto back=scene.Capture();REQUIRE(back);REQUIRE(back.Value()->views.size()==2);for(size_t i=0;i<2;++i){const auto &a=first.Value()->views[i],&b=back.Value()->views[i];CHECK(a.actor.key==b.actor.key);VisibilityBits(a.actor.transform,b.actor.transform);for(size_t part=0;part<5;++part){REQUIRE(bool(a.component_geometry[part])==bool(b.component_geometry[part]));if(a.component_geometry[part])VisibilityMesh(*a.component_geometry[part],*b.component_geometry[part]);}}
	REQUIRE(first.Value()->facets.size()==old_facets.size());for(size_t i=0;i<old_facets.size();++i)for(unsigned c=0;c<3;++c)VisibilityBits(first.Value()->facets[i].positions[c],old_facets[i].positions[c]);
	REQUIRE(scene.Update(root,false,{},nullptr,VisibilityView({{0,0},{1,0}})));const auto combined=scene.Capture();REQUIRE(combined);REQUIRE(combined.Value()->views.size()==6);auto reordered=VisibilityView({});reordered.scenery_chunks->insert({1,0});reordered.scenery_chunks->insert({0,0});REQUIRE(scene.Update(root,false,{},nullptr,reordered));const auto canonical=scene.Capture();REQUIRE(canonical);CHECK(canonical.Value()==combined.Value());
	REQUIRE(scene.Update(root,false,{},nullptr,VisibilityView({})));const auto empty=scene.Capture();REQUIRE(empty);CHECK(empty.Value()->views.empty());CHECK(empty.Value()->facets.empty());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(Snapshot::HashContent(*root)==hash);REQUIRE(scene.Clear());REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-010 scenery visibility selected edits and world clear preserve source ownership") {
	VisibilitySource source;Snapshot::SnapshotBuilder publisher;Snapshot::PresentationState prefs;prefs.voxel_detail=1;const auto root=publisher.BuildAfterTick(source,{},{},prefs,7);REQUIRE(root);const auto before_hash=Snapshot::HashContent(*root);const auto art=VisibilityArt();Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));Picking::InspectionProxyScene scene(backend,false,{},{},{},{},{},{},art);const auto selected=VisibilityView({{0,0}});
	REQUIRE(scene.Update(root,false,{},nullptr,selected));const auto first=scene.Capture();REQUIRE(first);REQUIRE(first.Value()->views.size()==2);const auto old_geometry=first.Value()->views[1].actor.geometry;REQUIRE(old_geometry);
	source.field=8;++source.revision;const Snapshot::WorldDirtyEvent edit{Snapshot::DirtyCategory::Terrain,Snapshot::TileDirtyRectangle{15,7,1,1}};const auto edited=publisher.BuildAfterTick(source,{&edit,1},{},prefs,7);REQUIRE(edited);REQUIRE(edited->revision>root->revision);REQUIRE(scene.Update(edited,false,{},nullptr,selected));const auto changed=scene.Capture();REQUIRE(changed);REQUIRE(changed.Value()->views.size()==2);CHECK(changed.Value()->views[0].actor.geometry==first.Value()->views[0].actor.geometry);CHECK(changed.Value()->views[1].actor.geometry!=old_geometry);CHECK(changed.Value()->views[1].actor.pick.bounds.max.y>first.Value()->views[1].actor.pick.bounds.max.y);CHECK(Snapshot::HashContent(*root)==before_hash);
	REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);REQUIRE_FALSE(old_geometry->positions.empty());source.generation=8;const auto next_world=publisher.BuildAfterTick(source,{},{},prefs,8);REQUIRE(next_world);REQUIRE(scene.Update(next_world,false,{},nullptr,selected));const auto restarted=scene.Capture();REQUIRE(restarted);REQUIRE(restarted.Value()->views.size()==2);for(const auto &view:restarted.Value()->views)CHECK(view.actor.key.generation==8);REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-010 scenery visibility shared shapes survive selection churn and retained captures") {
	VisibilitySource source;const auto root=VisibilityRoot(source);const auto hash=Snapshot::HashContent(*root);
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));Picking::InspectionProxyScene scene(backend,false,{},{},{},{},{},{},VisibilityArt());
	REQUIRE(scene.Update(root,false,{},nullptr,VisibilityView({{0,0},{1,0},{2,0}})));const auto original=scene.Capture();REQUIRE(original);
	const auto first=original.Value()->views;REQUIRE_FALSE(first.empty());
	for(unsigned cycle=0;cycle<3;++cycle)for(const auto selection:{std::set<std::pair<uint32_t,uint32_t>>{{1,0}},{{2,0}},{{0,0},{1,0},{2,0}}}){
		REQUIRE(scene.Update(root,false,{},nullptr,VisibilityView(selection)));const auto capture=scene.Capture();REQUIRE(capture);
		for(const auto &view:capture.Value()->views){const auto at=std::ranges::find(first,view.actor.key,[](const auto &v){return v.actor.key;});REQUIRE(at!=first.end());VisibilityMesh(*view.actor.geometry,*at->actor.geometry);for(size_t part=0;part<view.owned_components.size();++part){REQUIRE(bool(view.component_geometry[part])==bool(at->component_geometry[part]));if(view.component_geometry[part])VisibilityMesh(*view.component_geometry[part],*at->component_geometry[part]);}}
		CHECK(original.Value()->views.front().actor.geometry==first.front().actor.geometry);
	}
	REQUIRE(scene.Clear());CHECK(backend.Objects()->LiveCount()==0);CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);CHECK(Snapshot::HashContent(*root)==hash);
	REQUIRE(scene.Update(root,false,{},nullptr,VisibilityView({{1,0}})));const auto restarted=scene.Capture();REQUIRE(restarted);CHECK_FALSE(restarted.Value()->views.empty());REQUIRE(scene.Clear());REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-010 scenery cache reuses immutable selected chunks and invalidates changed inputs") {
	VisibilitySource source;Snapshot::SnapshotBuilder publisher;Snapshot::PresentationState prefs;prefs.voxel_detail=1;
	const auto root=publisher.BuildAfterTick(source,{},{},prefs,7);REQUIRE(root);const auto art=VisibilityArt();Frontend::SceneryComponentCache cache(art);
	const auto selected=VisibilityView({{0,0},{1,0}});const auto first=cache.Prepare(*root,selected);REQUIRE(first);REQUIRE(first->size()==2);
	const auto left=first->at({0,0}),middle=first->at({1,0});REQUIRE(left->size()==2);REQUIRE(middle->size()==4);
	const auto complete=Frontend::BuildVoxelSceneryComponents(*root,art,selected);REQUIRE(complete);
	size_t index=0;for(const auto &[address,models]:*first)for(const auto &model:*models)VisibilityModel(model,(*complete)[index++]);CHECK(index==complete->size());
	auto moved=selected;moved.camera=Vec3{24,50,8}; // Both selected chunks still use LOD1.
	const auto stable=cache.Prepare(*root,moved);REQUIRE(stable);CHECK(stable->at({0,0})==left);CHECK(stable->at({1,0})==middle);
	source.field=8;++source.revision;const Snapshot::WorldDirtyEvent edit{Snapshot::DirtyCategory::Terrain,Snapshot::TileDirtyRectangle{15,7,1,1}};
	const auto edited=publisher.BuildAfterTick(source,{&edit,1},{},prefs,7);REQUIRE(edited);const auto changed=cache.Prepare(*edited,selected);REQUIRE(changed);CHECK(changed->at({0,0})!=left);
	CHECK(changed->at({0,0})->at(1).aggregate.mesh.bounds.max.y>left->at(1).aggregate.mesh.bounds.max.y);
	const auto expected=Frontend::BuildVoxelSceneryComponents(*edited,art,selected);REQUIRE(expected);index=0;for(const auto &[address,models]:*changed)for(const auto &model:*models)VisibilityModel(model,(*expected)[index++]);
	// A new root/revision alone does not change the immutable terrain input.
	auto revision=*edited;++revision.revision;const auto reused=cache.Prepare(revision,selected);REQUIRE(reused);CHECK(reused->at({0,0})==changed->at({0,0}));
	for(unsigned mode=0;mode<5;++mode){
		Frontend::SceneryComponentCache isolated(art);const auto before=isolated.Prepare(*edited,selected);REQUIRE(before);auto next=*edited;auto view=selected;auto settings=std::make_shared<Snapshot::PresentationState>(*next.presentation);
		if(mode==0)++next.world_epoch;if(mode==1)++next.height;if(mode==2)settings->climate=1;if(mode==3)settings->voxel_detail=3;if(mode==4)view.forced_lod=2;next.presentation=settings;
		const auto after=isolated.Prepare(next,view);REQUIRE(after);CHECK(after->at({0,0})!=before->at({0,0}));const auto raw=Frontend::BuildVoxelSceneryComponents(next,art,view);REQUIRE(raw);index=0;for(const auto &[address,models]:*after)for(const auto &model:*models)VisibilityModel(model,(*raw)[index++]);
	}
	const auto only=cache.Prepare(*edited,VisibilityView({{1,0}}));REQUIRE(only);CHECK(only->size()==1);const auto returned=cache.Prepare(*edited,selected);REQUIRE(returned);CHECK(returned->at({0,0})!=changed->at({0,0}));
	const auto empty=cache.Prepare(*edited,VisibilityView({}));REQUIRE(empty);CHECK(empty->empty());
	auto invalid=*edited;auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>(*invalid.chunks);chunks->at({2,0}).terrain.reset();invalid.chunks=chunks;CHECK_FALSE(cache.Prepare(invalid,selected));
	cache.Clear();const auto restart=cache.Prepare(*edited,selected);REQUIRE(restart);CHECK(restart->at({0,0})!=returned->at({0,0}));
}

TEST_CASE("W44-010 scenery cache reuses revisited LODs only for unchanged selected terrain") {
	VisibilitySource source;Snapshot::SnapshotBuilder publisher;Snapshot::PresentationState prefs;prefs.voxel_detail=1;
	const auto root=publisher.BuildAfterTick(source,{},{},prefs,7);REQUIRE(root);const auto art=VisibilityArt();Frontend::SceneryComponentCache cache(art);
	std::array<Frontend::SceneryComponentCache::Prepared,3> receipts;
	for(uint8_t lod=0;lod<3;++lod){auto view=VisibilityView({{0,0},{1,0}});view.forced_lod=lod;const auto prepared=cache.Prepare(*root,view);REQUIRE(prepared);receipts[lod]=*prepared;}
	for(uint8_t lod:{2,1,0}){
		auto view=VisibilityView({{0,0},{1,0}});view.forced_lod=lod;const auto repeated=cache.Prepare(*root,view);REQUIRE(repeated);REQUIRE(repeated->size()==2);
		const auto expected=Frontend::BuildVoxelSceneryComponents(*root,art,view);REQUIRE(expected);size_t index=0;
		for(const auto &[address,models]:*repeated){CHECK(models==receipts[lod].at(address));for(const auto &model:*models)VisibilityModel(model,(*expected)[index++]);}CHECK(index==expected->size());
	}
	REQUIRE(cache.Prepare(*root,VisibilityView({{1,0}})));const auto returned=cache.Prepare(*root,VisibilityView({{0,0},{1,0}}));REQUIRE(returned);
	for(const auto &previous:receipts)CHECK(returned->at({0,0})!=previous.at({0,0})); // Offscreen CPU recipes were evicted.
	source.field=8;++source.revision;const Snapshot::WorldDirtyEvent edit{Snapshot::DirtyCategory::Terrain,Snapshot::TileDirtyRectangle{15,7,1,1}};
	const auto edited=publisher.BuildAfterTick(source,{&edit,1},{},prefs,7);REQUIRE(edited);
	for(uint8_t lod=0;lod<3;++lod){auto view=VisibilityView({{0,0},{1,0}});view.forced_lod=lod;const auto changed=cache.Prepare(*edited,view);REQUIRE(changed);CHECK(changed->at({0,0})!=receipts[lod].at({0,0}));const auto expected=Frontend::BuildVoxelSceneryComponents(*edited,art,view);REQUIRE(expected);size_t index=0;for(const auto &[address,models]:*changed)for(const auto &model:*models)VisibilityModel(model,(*expected)[index++]);}
}

TEST_CASE("W44-010 admission band reuses the built set inside the margin and rebuilds once the exact view leaves it") {
	VisibilitySource source;const auto root=VisibilityRoot(source);const auto hash=Snapshot::HashContent(*root);const auto art=VisibilityArt();
	const std::set<std::pair<uint32_t,uint32_t>> chunks{{0,0},{1,0}};
	// The exact view reaches 16 tiles; the band widens the clip volume by a tenth (17.6) and
	// adds margin*depth*AdmissionSlackFraction, which is .16 at depth 64 and so reaches 17.76.
	const auto exact=ObjectFrustum::Build(VisibilityProjection(16),0);REQUIRE(exact);
	const auto widened=ObjectFrustum::Build(VisibilityProjection(16),.1);REQUIRE(widened);
	const Bounds3 inside_relative{{33,0,8},{33.5f,1,8.5f}},inside_slack{{33.65f,0,8},{33.7f,1,8.5f}},beyond_band{{34,0,8},{34.5f,1,8.5f}};
	CHECK_FALSE(exact->Intersects(inside_relative));CHECK(widened->Intersects(inside_relative));
	CHECK_FALSE(exact->Intersects(inside_slack));CHECK(widened->Intersects(inside_slack));
	CHECK_FALSE(exact->Intersects(beyond_band));CHECK_FALSE(widened->Intersects(beyond_band));
	// The slack follows the view's own depth, so a shallower view gets a proportionally smaller band
	// instead of the absolute one a distant view would receive.
	const auto shallow=ObjectFrustum::Build(VisibilityProjection(16,16),.1);REQUIRE(shallow);
	CHECK_FALSE(shallow->Intersects(inside_slack));CHECK(shallow->Intersects(inside_relative));
	// Everything the exact view shows stays admitted, so the band is never a narrower cull.
	const auto corners=ObjectFrustum::Corners(VisibilityProjection(16));REQUIRE(corners);CHECK(widened->Contains(*corners));
	CHECK_FALSE(widened->Contains(ObjectFrustum::Corners(VisibilityProjection(22)).value()));
	CHECK(widened->Contains(ObjectFrustum::Corners(VisibilityProjection(17)).value()));
	CHECK_FALSE(ObjectFrustum::Build(VisibilityProjection(16),-1));

	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));Picking::InspectionProxyScene scene(backend,false,{},{},{},{},{},{},art);
	REQUIRE(scene.Update(root,false,{},nullptr,VisibilityBand(chunks,16,.1)));const auto built=scene.Capture();REQUIRE(built);REQUIRE(built.Value()->views.size()==6);
	// A camera nudge that keeps the exact view inside the band reuses the built set instead of rebuilding.
	REQUIRE(scene.Update(root,false,{},nullptr,VisibilityBand(chunks,17,.1)));const auto reused=scene.Capture();REQUIRE(reused);CHECK(reused.Value()==built.Value());
	// Leaving the band rebuilds, because geometry outside the admitted set became visible.
	REQUIRE(scene.Update(root,false,{},nullptr,VisibilityBand(chunks,22,.1)));const auto rebuilt=scene.Capture();REQUIRE(rebuilt);CHECK(rebuilt.Value()!=built.Value());REQUIRE(rebuilt.Value()->views.size()==6);
	// The same nudge without a margin has no band to stay inside, so it always rebuilds.
	Picking::InspectionProxyScene exactly(backend,false,{},{},{},{},{},{},art);
	REQUIRE(exactly.Update(root,false,{},nullptr,VisibilityBand(chunks,16,0)));const auto strict=exactly.Capture();REQUIRE(strict);
	REQUIRE(exactly.Update(root,false,{},nullptr,VisibilityBand(chunks,16,0)));const auto repeated=exactly.Capture();REQUIRE(repeated);CHECK(repeated.Value()==strict.Value());
	REQUIRE(exactly.Update(root,false,{},nullptr,VisibilityBand(chunks,17,0)));const auto moved=exactly.Capture();REQUIRE(moved);CHECK(moved.Value()!=strict.Value());
	// Changing only the margin rebuilds, because it changes which geometry the set admits.
	REQUIRE(scene.Update(root,false,{},nullptr,VisibilityBand(chunks,22,.2)));const auto rewidened=scene.Capture();REQUIRE(rewidened);CHECK(rewidened.Value()!=rebuilt.Value());
	// An unrestricted view is never covered by a restricted band.
	REQUIRE(scene.Update(root,false,{},nullptr,VisibilityView(chunks)));const auto unrestricted=scene.Capture();REQUIRE(unrestricted);CHECK(unrestricted.Value()!=rewidened.Value());
	REQUIRE(scene.Update(root,false,{},nullptr,VisibilityView(chunks)));CHECK(scene.Capture().Value()==unrestricted.Value());
	CHECK(Snapshot::HashContent(*root)==hash);REQUIRE(scene.Clear());REQUIRE(exactly.Clear());REQUIRE(backend.Shutdown());
}
