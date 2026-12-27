/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/frontend/water_presenter.h"
#include "../world3d/frontend/terrain_presenter.h"
#include "../world3d/landscape/landscape_scene.h"
#include "../world3d/backend/null_backend.h"
#include <filesystem>
#include <fstream>
#include <chrono>
#include <thread>
using namespace World3D;
using namespace World3D::Frontend;
namespace {
std::string WaterAsset(const char *name)
{
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "assets/world3d/v2/m1" / name);
	REQUIRE(file.good()); return {std::istreambuf_iterator<char>(file), {}};
}
class WaterVolumeSource final : public Snapshot::WorldSource {
public:
	uint32_t width = 1;
	uint8_t slope = 0, height = 4;
	bool coast = false;
	bool void_last = false;
	bool shore_trees = false;
	int shore_tree_x = -1;
	Snapshot::TreeGroundClass tree_ground = Snapshot::TreeGroundClass::Shore;
	Snapshot::WaterClass water = Snapshot::WaterClass::Sea;
	uint32_t Width() const override { return this->width; }
	uint32_t Height() const override { return 1; }
	uint64_t Revision() const override { return 1; }
	Snapshot::EntitySnapshot ReadEntities() const override { return {}; }
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress key) const override
	{
		Snapshot::ChunkSnapshot out; const auto bounds = Landscape::BuildChunkBounds(key, this->width, 1);
		for (int64_t x = std::max<int64_t>(0, bounds->apron.x0); x < std::min<int64_t>(this->width, bounds->apron.x1); ++x) {
			Snapshot::TerrainRecord t{{RenderObjectCategory::Tile, uint32_t(x), 17}, uint32_t(x), 0};
			t.tile_class = this->void_last && x == this->width-1 ? Snapshot::TileClass::Void : Snapshot::TileClass::Water; t.water = this->water; t.base_height = this->height; t.slope = this->slope; t.coast = this->coast;
			if (this->shore_trees || x == this->shore_tree_x) {
				t.tile_class = Snapshot::TileClass::Trees; t.tree_ground = this->tree_ground;
				t.water = Snapshot::WaterClass::Unknown; t.coast = false;
				if (!this->shore_trees) t.slope = 1;
			}
			out.terrain.push_back(t); out.infrastructure.push_back({t.key, t.x, 0}); out.devices.push_back({t.key, t.x, 0});
		}
		return out;
	}
};
std::shared_ptr<const Snapshot::WorldSnapshot> WaterRoot(const WaterVolumeSource &source)
{
	Snapshot::SnapshotBuilder builder; return builder.BuildAfterTick(source, {}, {}, {}, 7);
}
}
TEST_CASE("W37-006 opaque water volume recipe admits exact units and rejects malformed assets")
{
	const auto bytes = WaterAsset("water.vox.json"); const auto art = ReadWaterAppearance(bytes); REQUIRE(art);
	CHECK(art.Value().depth == .25f); CHECK(art.Value().sea == WaterAppearance::Colour{43,112,158,255});
	const auto original = nlohmann::json::parse(bytes);
	for (int invalid = 0; invalid < 6; ++invalid) {
		auto bad = original;
		if (invalid == 0) bad["depth"] = 0;
		if (invalid == 1) bad["sea"][3] = 128;
		if (invalid == 2) bad["height_step"] = 1;
		if (invalid == 3) bad["kind"] = "sprite-water";
		if (invalid == 4) bad["unexpected"] = 0;
		if (invalid == 5) bad["river"][0] = -1;
		CHECK_FALSE(ReadWaterAppearance(bad.dump()));
	}
	CHECK_FALSE(ReadWaterAppearance("{}")); CHECK_FALSE(ReadWaterAppearance(bytes + "extra"));
	CHECK(VoxelWaterMaterial().mode == Scene::MaterialMode::Opaque); CHECK_FALSE(VoxelWaterMaterial().texture);
}
TEST_CASE("W37-006 flat sloped and native coast wet areas keep exact surface heights over real beds")
{
	const auto art = ReadWaterAppearance(WaterAsset("water.vox.json")); REQUIRE(art);
	for (uint8_t slope : {0,1,2,3,4,6,7,8,9,11,12,13,14,23,27,29,30}) {
		WaterVolumeSource source; source.slope = slope; source.coast = slope != 0;
		const auto root = WaterRoot(source); const auto input = Landscape::AssembleLandscapeChunk(root, {0,0}); REQUIRE(input);
		const auto mesh = BuildVoxelWater(*input, art.Value()); REQUIRE(mesh);
		const auto expected = slope == 0 ? 2 : slope == 1 || slope == 2 || slope == 4 || slope == 8 ? 1 : 0;
		CHECK(std::count_if(mesh->faces.begin(), mesh->faces.end(), [](const auto &f) { return !f.wall; }) == expected);
		for (size_t f = 0; f < mesh->faces.size(); ++f) if (!mesh->faces[f].wall)
			for (size_t c = 0; c < 3; ++c) CHECK(mesh->vertices[mesh->indices[f * 3 + c]].position.y == 1);
		if (expected) { const auto descriptor = Landscape::TerrainDescriptor(*mesh); REQUIRE(descriptor); CHECK(descriptor->bounds.min.y == .75f); }
	}
	constexpr std::array<uint8_t, 5> slopes{0,3,6,9,12};
	constexpr std::array<std::array<float, 4>, 5> heights{{{1,1,1,1},{1.25f,1.25f,1,1},{1,1.25f,1.25f,1},{1.25f,1,1,1.25f},{1,1,1.25f,1.25f}}};
	constexpr std::array<std::array<float, 2>, 4> corners{{{1,0},{1,1},{0,1},{0,0}}};
	for (size_t s = 0; s < slopes.size(); ++s) {
		WaterVolumeSource source; source.slope = slopes[s]; source.water = Snapshot::WaterClass::River;
		const auto input = Landscape::AssembleLandscapeChunk(WaterRoot(source), {0,0}); REQUIRE(input);
		const auto mesh = BuildVoxelWater(*input, art.Value()); REQUIRE(mesh); CHECK(mesh->faces.size() == 12);
		for (size_t c = 0; c < 4; ++c) {
			bool found = false;
			for (size_t f = 0; f < mesh->faces.size(); ++f) if (!mesh->faces[f].wall) for (size_t v = 0; v < 3; ++v) {
				const auto p = mesh->vertices[mesh->indices[f * 3 + v]].position;
				if (p.x == corners[c][0] && p.z == corners[c][1]) { found = true; CHECK(p.y == heights[s][c]); }
			}
			CHECK(found);
		}
	}
}
TEST_CASE("W40-008 canal is an opaque closed native-height volume and masks its ground")
{
	WaterVolumeSource source; source.water=Snapshot::WaterClass::Canal;
	const auto root=WaterRoot(source); const auto input=Landscape::AssembleLandscapeChunk(root,{0,0}); REQUIRE(input);
	const auto art=ReadWaterAppearance(WaterAsset("water.vox.json")); REQUIRE(art);
	const auto water=BuildVoxelWater(*input,art.Value()); REQUIRE(water); REQUIRE(water->faces.size()==12);
	CHECK(std::count_if(water->faces.begin(),water->faces.end(),[](const auto &f){return !f.wall;})==2);
	for(const auto &v:water->vertices) { CHECK(v.position.y>=.75f); CHECK(v.position.y<=1); CHECK(v.tint[3]==255); }
	const auto terrain=Landscape::BuildTerrain(input->Terrain(),input->Key(),input->Width(),input->Height()); REQUIRE(terrain);
	const auto masked=MaskWetTerrain(*input,*terrain); REQUIRE(masked);
	CHECK(std::none_of(masked->faces.begin(),masked->faces.end(),[](const auto &f){return !f.wall;}));
	source.slope=3; const auto sloped=Landscape::AssembleLandscapeChunk(WaterRoot(source),{0,0}); REQUIRE(sloped); CHECK_FALSE(BuildVoxelWater(*sloped,art.Value()));
}
TEST_CASE("W37-006 adjacent chunks have no hidden internal water wall or unsupported fallback")
{
	const auto art = ReadWaterAppearance(WaterAsset("water.vox.json")); REQUIRE(art);
	WaterVolumeSource source; source.width = 32; const auto root = WaterRoot(source);
	for (uint32_t x : {0u,1u}) {
		const auto input = Landscape::AssembleLandscapeChunk(root, {x,0}); REQUIRE(input); const auto mesh = BuildVoxelWater(*input, art.Value()); REQUIRE(mesh);
		CHECK(mesh->faces.size() == 130);
		for (size_t f = 0; f < mesh->faces.size(); ++f) {
			const auto a = mesh->vertices[mesh->indices[f * 3]], b = mesh->vertices[mesh->indices[f * 3 + 1]], c = mesh->vertices[mesh->indices[f * 3 + 2]];
			const auto n = Landscape::UnpackTerrainNormal(a.normal); REQUIRE(n);
			CHECK_FALSE((a.position.x == 16 && b.position.x == 16 && c.position.x == 16 && std::abs(n->x) > .9f));
		}
	}
	for (int invalid = 0; invalid < 4; ++invalid) {
		WaterVolumeSource bad;
		if (invalid == 0) bad.water = Snapshot::WaterClass::Unknown;
		if (invalid == 1) { bad.water = Snapshot::WaterClass::Canal; bad.slope = 3; }
		if (invalid == 2) bad.slope = 1;
		if (invalid == 3) { bad.coast = true; bad.slope = 5; }
		const auto input = Landscape::AssembleLandscapeChunk(WaterRoot(bad), {0,0}); REQUIRE(input); CHECK_FALSE(BuildVoxelWater(*input, art.Value()));
	}
}
TEST_CASE("W37-006 wet terrain masking joins authored ground base to water bed without coplanar walls")
{
	const auto terrain = ReadTerrainAppearance(WaterAsset("terrain.vox.json")); REQUIRE(terrain);
	WaterVolumeSource source; source.height = 0; const auto root = WaterRoot(source); const auto input = Landscape::AssembleLandscapeChunk(root, {0,0}); REQUIRE(input);
	const auto ground = PaintVoxelTerrain(*input, {}, 0, terrain.Value()); REQUIRE(ground);
	const auto masked = MaskWetTerrain(*input, *ground); REQUIRE(masked); REQUIRE_FALSE(masked->vertices.empty());
	const auto descriptor = Landscape::TerrainDescriptor(*masked); REQUIRE(descriptor); CHECK(descriptor->bounds.max.y == -.25f); CHECK(descriptor->bounds.min.y == -.5f);
}
TEST_CASE("W37-006 bounded scene installs authored opaque water mesh and independent ground bed")
{
	const auto terrain = ReadTerrainAppearance(WaterAsset("terrain.vox.json")); REQUIRE(terrain);
	const auto water = ReadWaterAppearance(WaterAsset("water.vox.json")); REQUIRE(water);
	WaterVolumeSource source; source.height = 0; const auto root = WaterRoot(source);
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({640,640,640,640}));
	Landscape::TerrainPainter paint = [art=terrain.Value()](const auto &input,const auto &raw,uint8_t climate) {
		const auto styled = PaintVoxelTerrain(input,raw,climate,art); return styled ? MaskWetTerrain(input,*styled) : std::nullopt;
	};
	Landscape::WaterPainter wet{[art=water.Value()](const auto &input) { return BuildVoxelWater(input,art); }, VoxelWaterMaterial()};
	Landscape::LandscapeScene scene(backend,root,256,paint,wet);
	const CameraDomain domain{{{0,-.5f,0},{1,1,1}},1}; auto state = InitialCameraState(domain); REQUIRE(state); state->distance = 2;
	const auto camera = BuildCameraMatrices(*state,domain); REQUIRE(camera);
	const auto until = std::chrono::steady_clock::now()+std::chrono::seconds(30);
	for (;;) {
		REQUIRE(scene.Update(root,*camera)); const auto stats = scene.Statistics();
		if (stats.render_batches && stats.ready_batches == stats.render_batches && !stats.pending_jobs) break;
		REQUIRE(std::chrono::steady_clock::now()<until); std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	const auto views = scene.View(); REQUIRE(views.size() == 1); REQUIRE(views[0].meshes[0]); REQUIRE(views[0].meshes[1]); REQUIRE(views[0].gpu[1]);
	CHECK(views[0].meshes[0]->bounds.max.y == -.25f); CHECK(views[0].meshes[1]->bounds.min.y == -.25f); CHECK(views[0].geometry[1]->faces.size() == 12);
	const auto material = backend.Materials()->Info(views[0].gpu[1]->material); REQUIRE(material); CHECK(material.Value().descriptor.mode == Scene::MaterialMode::Opaque);
	const auto object = backend.Objects()->Info(views[0].gpu[1]->object); REQUIRE(object); CHECK(object.Value().layer != Scene::RenderLayer::Transparent);
	REQUIRE(scene.Clear()); CHECK(backend.Meshes()->LiveCount() == 0); CHECK(backend.Objects()->LiveCount() == 0);
}
TEST_CASE("W37-006 void map cut exposes blue water volume not an invented soil bank")
{
	const auto art = ReadWaterAppearance(WaterAsset("water.vox.json")); REQUIRE(art);
	WaterVolumeSource source; source.width = 2; source.void_last = true;
	const auto input = Landscape::AssembleLandscapeChunk(WaterRoot(source),{0,0}); REQUIRE(input); const auto mesh = BuildVoxelWater(*input,art.Value()); REQUIRE(mesh);
	bool found = false;
	for (const auto &v : mesh->vertices) { const auto normal = Landscape::UnpackTerrainNormal(v.normal); REQUIRE(normal);
		if (v.position.x == 1 && normal->x > .9f) { found = true; CHECK(v.tint == std::array<uint8_t,4>{3,22,49,255}); }
	}
	CHECK(found);
}
TEST_CASE("W37-010 shore trees retain native data while water and dry ground share exact coast profiles")
{
	const auto water = ReadWaterAppearance(WaterAsset("water.vox.json")); REQUIRE(water);
	const auto terrain = ReadTerrainAppearance(WaterAsset("terrain.vox.json")); REQUIRE(terrain);
	for (uint8_t slope : {1,2,3,4,6,7,8,9,11,12,13,14,23,27,29,30}) {
		WaterVolumeSource source; source.shore_trees = true; source.slope = slope; source.height = 0;
		const auto root = WaterRoot(source); const auto input = Landscape::AssembleLandscapeChunk(root,{0,0}); REQUIRE(input);
		const auto wet = BuildVoxelWater(*input,water.Value()); REQUIRE(wet);
		const auto expected = slope == 1 || slope == 2 || slope == 4 || slope == 8 ? 1 : 0;
		CHECK(std::count_if(wet->faces.begin(),wet->faces.end(),[](const auto &f) { return !f.wall; }) == expected);
		for (size_t f = 0; f < wet->faces.size(); ++f) if (!wet->faces[f].wall)
			for (size_t c = 0; c < 3; ++c) CHECK(wet->vertices[wet->indices[f*3+c]].position.y == 0);
		const auto raw = Landscape::BuildTerrain(input->Terrain(),{0,0},1,1); REQUIRE(raw);
		const auto ground = PaintVoxelTerrain(*input,*raw,0,terrain.Value()); REQUIRE(ground);
		const auto masked = MaskWetTerrain(*input,*ground); REQUIRE(masked);
		CHECK(std::count_if(ground->faces.begin(),ground->faces.end(),[](const auto &f) { return !f.wall; }) -
			std::count_if(masked->faces.begin(),masked->faces.end(),[](const auto &f) { return !f.wall; }) == expected);
		CHECK(input->Terrain()[0].tile_class == Snapshot::TileClass::Trees);
		CHECK(input->Terrain()[0].water == Snapshot::WaterClass::Unknown); CHECK_FALSE(input->Terrain()[0].coast);
		CHECK(std::ranges::empty(input->Water()));
	}
	for (uint8_t bad : {0,5,10,15,31}) {
		WaterVolumeSource source; source.shore_trees = true; source.slope = bad;
		const auto input = Landscape::AssembleLandscapeChunk(WaterRoot(source),{0,0}); REQUIRE(input);
		CHECK_FALSE(BuildVoxelWater(*input,water.Value()));
	}
	WaterVolumeSource dry; dry.shore_trees = true; dry.tree_ground = Snapshot::TreeGroundClass::Grass;
	const auto input = Landscape::AssembleLandscapeChunk(WaterRoot(dry),{0,0}); REQUIRE(input);
	const auto wet = BuildVoxelWater(*input,water.Value()); REQUIRE(wet); CHECK(wet->faces.empty());
}
TEST_CASE("W37-010 shore tree and water chunks suppress their shared wet wall in both directions")
{
	const auto water = ReadWaterAppearance(WaterAsset("water.vox.json")); REQUIRE(water);
	WaterVolumeSource source; source.width = 32; source.shore_tree_x = 16;
	const auto root = WaterRoot(source);
	for (uint32_t chunk : {0u,1u}) {
		const auto input = Landscape::AssembleLandscapeChunk(root,{chunk,0}); REQUIRE(input);
		const auto wet = BuildVoxelWater(*input,water.Value()); REQUIRE(wet);
		bool shore_surface = false;
		for (size_t f = 0; f < wet->faces.size(); ++f) {
			const auto a = wet->vertices[wet->indices[f*3]], b = wet->vertices[wet->indices[f*3+1]], c = wet->vertices[wet->indices[f*3+2]];
			CHECK_FALSE((wet->faces[f].wall && a.position.x == 16 && b.position.x == 16 && c.position.x == 16));
			if (!wet->faces[f].wall && wet->faces[f].owner.authoritative_id == 16) shore_surface = true;
		}
		CHECK(shore_surface == (chunk == 1));
	}
}
