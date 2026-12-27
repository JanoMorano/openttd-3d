/* OpenTTD-3D, GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/geometry_detail.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/backend/null_backend.h"
#include <filesystem>
#include <fstream>
using namespace World3D;
TEST_CASE("Geometry detail scene camera changes replace submitted and pickable mesh together", "[geometry-detail-scene]") {
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/structures/towns.vox.json");REQUIRE(file);
	const auto art=Frontend::ReadTownAppearance(std::string{std::istreambuf_iterator<char>(file),{}});REQUIRE(art);
	auto root=std::make_shared<Snapshot::WorldSnapshot>();root->width=root->height=32;root->revision=root->world_epoch=1;root->presentation=std::make_shared<Snapshot::PresentationState>();
	const auto &house=art.Value().houses[0];Snapshot::StructureRecord s{{RenderObjectCategory::House,66,1},2,2,Snapshot::StructureClass::House,0};s.orientation=0;s.construction_state=3;s.footprint_x=house.width;s.footprint_y=house.length;
	std::vector<Snapshot::TerrainRecord> tiles;for(unsigned y=2;y<2+house.length;++y)for(unsigned x=2;x<2+house.width;++x){Snapshot::TerrainRecord t{{RenderObjectCategory::Tile,y*32+x,1},x,y};t.base_height=4;t.tile_class=Snapshot::TileClass::House;tiles.push_back(t);}
	Snapshot::ChunkDomains c;c.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(tiles);c.structures=std::make_shared<const std::vector<Snapshot::StructureRecord>>(std::vector{s});root->chunks=std::make_shared<const Snapshot::ChunkDomainsMap>(Snapshot::ChunkDomainsMap{{{0,0},c}});
	Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({800,600,800,600}));Picking::InspectionProxyScene scene(backend,false,{},{},{},art.Value());
	const auto mesh=[&](){for(const auto &v:scene.View())if(v.actor.key==s.key){REQUIRE(v.actor.geometry);const auto object=backend.Objects()->Info(v.object);REQUIRE(object);const auto gpu=backend.Meshes()->RecordedDescriptor(object.Value().mesh);REQUIRE(gpu);CHECK(gpu.Value()->indices.size()==v.actor.geometry->indices.size());CHECK(v.actor.pick.key==s.key);return std::pair{object.Value().mesh,v.actor.geometry->indices.size()};}FAIL("house missing");return std::pair{Backend::MeshHandle{},size_t(0)};};
	Frontend::GeometryView near;near.camera=Vec3{8,16,8};REQUIRE(scene.Update(root,false,{},nullptr,near));const auto first=mesh();
	REQUIRE(scene.Update(root,false,{},nullptr,near));CHECK(mesh().first==first.first);
	Frontend::GeometryView far;far.camera=Vec3{8,160,8};REQUIRE(scene.Update(root,false,{},nullptr,far));const auto distant=mesh();CHECK(distant.second<first.second);CHECK(distant.first!=first.first);
	REQUIRE(scene.Update(root,false,{},nullptr,near));CHECK(mesh().second==first.second);
	REQUIRE(scene.Clear());CHECK(backend.Meshes()->LiveCount()==0);
}
