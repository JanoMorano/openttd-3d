/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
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
std::string TerrainBytes()
{
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "assets/world3d/v2/m1/terrain.vox.json");
	REQUIRE(file.good()); return {std::istreambuf_iterator<char>(file), {}};
}
class TerrainSource final : public Snapshot::WorldSource {
public:
	uint8_t slope = 0;
	bool foundation = false;
	uint32_t Width() const override { return 64; }
	uint32_t Height() const override { return 64; }
	uint64_t Revision() const override { return 1; }
	Snapshot::EntitySnapshot ReadEntities() const override { return {}; }
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress key) const override
	{
		Snapshot::ChunkSnapshot out; const auto bounds = Landscape::BuildChunkBounds(key, 64, 64);
		for (int64_t y = std::max(int64_t{0}, bounds->apron.y0); y < std::min(int64_t{64}, bounds->apron.y1); ++y)
			for (int64_t x = std::max(int64_t{0}, bounds->apron.x0); x < std::min(int64_t{64}, bounds->apron.x1); ++x) {
				Snapshot::TerrainRecord t{{RenderObjectCategory::Tile, uint32_t(y * 64 + x), 17}, uint32_t(x), uint32_t(y)};
				t.tile_class = Snapshot::TileClass::Clear; t.ground = Snapshot::GroundClass::Grass; t.density = 3; t.base_height = 4;
				if (x == 3 && y == 3) t.slope = this->slope;
				Snapshot::InfrastructureRecord f{t.key, t.x, t.y};
				if (x == 3 && y == 3 && this->foundation) { f.has_foundation = true; f.surface_base_height = 5; f.surface_slope = 0; }
				out.terrain.push_back(t); out.infrastructure.push_back(f); out.devices.push_back({t.key, t.x, t.y});
			}
		return out;
	}
};
Landscape::TerrainMesh RawTerrain(const Snapshot::WorldSnapshot &root)
{
	Landscape::TerrainBuildTicket ticket; ticket.key = {0, 0}; ticket.width = ticket.height = 64;
	ticket.world_epoch = 7; ticket.revision = ticket.build_id = 1; ticket.input = root.chunks->at({0, 0});
	const std::atomic<uint64_t> epoch{7}; const auto result = Landscape::RunTerrainBuild(ticket, {{}, epoch, 7});
	REQUIRE(result.state == Landscape::TerrainBuildState::Ready); REQUIRE(result.geometry); return *result.geometry;
}
float CornerHeight(const Landscape::TerrainMesh &mesh, float x, float z)
{
	for (size_t i = 0; i < mesh.faces.size(); ++i) if (mesh.faces[i].x == 3 && mesh.faces[i].y == 3 && !mesh.faces[i].wall)
		for (size_t c = 0; c < 3; ++c) { const auto p = mesh.vertices[mesh.indices[3 * i + c]].position; if (p.x == x && p.z == z) return p.y; }
	return NAN;
}
}
TEST_CASE("W37-005 authored opaque terrain recipe has exact units palette and rejects malformed values")
{
	const auto bytes = TerrainBytes(); const auto asset = ReadTerrainAppearance(bytes); REQUIRE(asset);
	CHECK(asset.Value().base_depth == .5f); CHECK(asset.Value().grass[0] == TerrainAppearance::Colour{101, 144, 44, 255});
	const auto original = nlohmann::json::parse(bytes);
	for (int invalid = 0; invalid < 9; ++invalid) {
		auto bad = original;
		if (invalid == 0) bad["schema_version"] = 0;
		if (invalid == 1) bad["height_step"] = 1;
		if (invalid == 2) bad["base_depth"] = -1;
		if (invalid == 3) bad["grass"][0][3] = 0;
		if (invalid == 4) bad["grass"][0][0] = 256;
		if (invalid == 5) bad["fields"].erase(bad["fields"].begin());
		if (invalid == 6) bad["unexpected"] = true;
		if (invalid == 7) bad["voxel_size"] = .1;
		if (invalid == 8) bad["kind"] = "sprite-world";
		CHECK_FALSE(ReadTerrainAppearance(bad.dump()));
	}
	CHECK_FALSE(ReadTerrainAppearance("{}")); CHECK_FALSE(ReadTerrainAppearance(bytes + "not-json"));
}
TEST_CASE("W37-005 all nineteen native slopes preserve literal corners while adding closed solid map base")
{
	const auto asset = ReadTerrainAppearance(TerrainBytes()); REQUIRE(asset);
	constexpr std::array<uint8_t, 19> slopes{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30};
	constexpr std::array<std::array<uint8_t, 4>, 19> heights{{{0,0,0,0},{1,0,0,0},{0,1,0,0},{1,1,0,0},{0,0,1,0},{1,0,1,0},{0,1,1,0},{1,1,1,0},{0,0,0,1},{1,0,0,1},{0,1,0,1},{1,1,0,1},{0,0,1,1},{1,0,1,1},{0,1,1,1},{1,2,1,0},{2,1,0,1},{1,0,1,2},{0,1,2,1}}};
	constexpr std::array<std::array<float, 2>, 4> corners{{{4,3},{4,4},{3,4},{3,3}}};
	for (size_t s = 0; s < slopes.size(); ++s) for (bool foundation : {false, true}) {
		TerrainSource source; source.slope = slopes[s]; source.foundation = foundation; Snapshot::SnapshotBuilder builder;
		const auto root = builder.BuildAfterTick(source, {}, {}, {}, 7); const auto input = Landscape::AssembleLandscapeChunk(root, {0, 0}); REQUIRE(input);
		const auto raw = RawTerrain(*root); const auto painted = PaintVoxelTerrain(*input, raw, 0, asset.Value()); REQUIRE(painted);
		for (size_t c = 0; c < 4; ++c) CHECK(CornerHeight(*painted, corners[c][0], corners[c][1]) == (foundation ? 1.25f : 1 + heights[s][c] * .25f));
		CHECK(painted->faces.size() == raw.faces.size() + 576); //256bottom quads +32outer band quads.
		for (size_t i = 0; i < raw.indices.size(); ++i) {
			const auto a = painted->vertices[painted->indices[i]].position, b = raw.vertices[raw.indices[i]].position;
			CHECK(std::array{a.x, a.y, a.z} == std::array{b.x, b.y, b.z});
		}
		double floor_area = 0;
		for (size_t f = raw.faces.size(); f < painted->faces.size(); ++f) {
			const auto a = painted->vertices[painted->indices[f * 3]].position, b = painted->vertices[painted->indices[f * 3 + 1]].position, c = painted->vertices[painted->indices[f * 3 + 2]].position;
			const auto normal = Landscape::UnpackTerrainNormal(painted->vertices[painted->indices[f * 3]].normal); REQUIRE(normal); CHECK(normal->y <= 0);
			if (normal->y < 0) { CHECK(a.y == -.5f); CHECK(b.y == -.5f); CHECK(c.y == -.5f); floor_area += ((b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z)) * -.5; }
		}
		CHECK(floor_area == 256); CHECK(Landscape::TerrainDescriptor(*painted));
		CHECK(painted->vertices[painted->indices[0]].tint == std::array<uint8_t, 4>{33, 71, 6, 255});
		CHECK_FALSE(PaintVoxelTerrain(*input, raw, 4, asset.Value()));
	}
}
TEST_CASE("W37-005 bounded worker presentation consumes owned authored appearance without legacy flat proxies")
{
	const auto asset = ReadTerrainAppearance(TerrainBytes()); REQUIRE(asset);
	TerrainSource source; Snapshot::SnapshotBuilder builder; const auto root = builder.BuildAfterTick(source, {}, {}, {}, 7);
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({640, 640, 640, 640}));
	Landscape::LandscapeScene scene(backend, root, 256, [appearance = asset.Value()](const auto &input, const auto &raw, uint8_t climate) { return PaintVoxelTerrain(input, raw, climate, appearance); });
	const CameraDomain domain{{{0, 0, 0}, {64, 4, 64}}, 1}; auto state = InitialCameraState(domain); REQUIRE(state); state->distance = 100;
	const auto camera = BuildCameraMatrices(*state, domain); REQUIRE(camera); REQUIRE(scene.Prepare(root, *camera));
	for (const auto &view : scene.View()) CHECK_FALSE(view.gpu[0]);
	const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(30);
	for (;;) {
		REQUIRE(scene.Update(root, *camera)); const auto stats = scene.Statistics();
		if (stats.render_batches && stats.ready_batches == stats.render_batches && !stats.pending_jobs) break;
		REQUIRE(std::chrono::steady_clock::now() < until); std::this_thread::sleep_for(std::chrono::milliseconds(1));
	}
	for (const auto &view : scene.View()) {
		REQUIRE(view.meshes[0]); CHECK(view.meshes[0]->bounds.min.y == -.5f);
		CHECK(std::find(view.meshes[0]->colours.begin(), view.meshes[0]->colours.end(), std::array<float, 4>{33/255.f, 71/255.f, 6/255.f, 1}) != view.meshes[0]->colours.end());
	}
	REQUIRE(scene.Clear()); CHECK(backend.Meshes()->LiveCount() == 0); CHECK(backend.Objects()->LiveCount() == 0);
}
TEST_CASE("W37-005 cached appearance repaint never appends another solid base")
{
	const auto asset = ReadTerrainAppearance(TerrainBytes()); REQUIRE(asset);
	TerrainSource source; Snapshot::SnapshotBuilder builder; const auto root = builder.BuildAfterTick(source, {}, {}, {}, 7);
	const auto input = Landscape::AssembleLandscapeChunk(root, {0, 0}); REQUIRE(input);
	const auto first = PaintVoxelTerrain(*input, RawTerrain(*root), 0, asset.Value()); REQUIRE(first);
	const auto again = PaintVoxelTerrain(*input, *first, 0, asset.Value()); REQUIRE(again);
	CHECK(again->faces.size() == first->faces.size()); CHECK(again->indices.size() == first->indices.size());
}
