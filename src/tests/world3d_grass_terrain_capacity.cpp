/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../video/cocoa/world3d_opengfx_atlas.h"
#include "../world3d/frontend/native_simulation.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/frontend/grass_terrain_parts.h"
#include "../world3d/frontend/terrain_presenter.h"
#include "../world3d/frontend/water_presenter.h"
#include "../world3d/frontend/bridge_presenter.h"
#include "../world3d/snapshot/openttd_world_source.h"
#include "../world3d/backend/mesh_resources.h"
#include "world3d_v2_info_fixture.h"
#include <filesystem>
#include <fstream>
#include "../safeguards.h"

extern std::string _config_file;
using namespace World3D;

TEST_CASE("W44-008 four climate native grass terrain UV footprint", "[.grass-terrain-capacity]")
{
	namespace fs = std::filesystem;
	const auto workspace = fs::canonical(fs::path(__FILE__).parent_path().parent_path().parent_path());
	const char *temporary = std::getenv("TMPDIR"), *binary = std::getenv("WORLD3D_INSPECTION_BINARY_DIR"), *save = std::getenv("WORLD3D_INSPECTION_SAVE");
	REQUIRE(temporary); REQUIRE(binary); REQUIRE(save);
	const auto inside = [](const fs::path &parent, const fs::path &child) {
		const auto relative = child.lexically_relative(parent);
		return !relative.empty() && !relative.is_absolute() && *relative.begin() != "..";
	};
	const auto scratch = fs::canonical(temporary); REQUIRE(inside(workspace / "build/v2", scratch));
	const auto resources = fs::canonical(binary); REQUIRE(inside(workspace, resources)); REQUIRE(inside(workspace, fs::canonical(save)));
	const auto config = scratch / "grass-capacity-missing.cfg"; REQUIRE_FALSE(fs::exists(config));
	AutoRestoreBackup config_restore(_config_file, config.string());
	AutoRestoreBackup game_restore(_settings_game); AutoRestoreBackup newgame_restore(_settings_newgame);
	InfoFixture fixture; REQUIRE(VideoDriver::GetInstance()->GetName() == "null");
	PackageRootResolver package; std::string error;
	REQUIRE(PackageRootResolver::FromExecutable((resources.parent_path() / "MacOS/openttd").string(), package, error));
	const auto atlas = LoadOpenGfxAtlas(package); REQUIRE(atlas);
	std::ifstream appearance_file(workspace / "assets/world3d/v2/m1/terrain.vox.json"); REQUIRE(appearance_file.good());
	const std::string bytes{std::istreambuf_iterator<char>(appearance_file), {}};
	const auto appearance = Frontend::ReadTerrainAppearance(bytes); REQUIRE(appearance);
	REQUIRE(Frontend::ProcessRenderGuard().EnableVoxelMode(true));
	nlohmann::json report = nlohmann::json::array();
	const std::array<std::string_view, 4> ids{"temperate-grass", "arctic-grass", "tropical-grass", "toyland-grass"};
	for (uint8_t climate = 0; climate < 4; ++climate) {
		CAPTURE(climate);
		Frontend::NativeSimulationPort port;
		REQUIRE(port.RequestLandscape(climate + 1, {Frontend::SeedMode::Exact, 1, 8, 8, climate, false, Frontend::GenerationProfile::FullGame}));
		REQUIRE(port.PumpGameOwner()); const auto world = port.TakeCompletedWorld(); REQUIRE(world);
		const auto root = world->snapshot; REQUIRE(root); REQUIRE(root->chunks); REQUIRE(root->width == 256); REQUIRE(root->height == 256);
		const auto patch = std::ranges::find(atlas.Value().patches, ids[climate], &OpenGfxAtlasPatch::id); REQUIRE(patch != atlas.Value().patches.end());
		Snapshot::SourceCaptureContext context; context.revision = root->source_revision;
		context.indexed_source_stamp = Snapshot::CurrentIndexedSourceStamp(); context.indexed_source_epoch = root->indexed_source_epoch;
		for (const auto &[key, chunk] : *root->chunks) for (const auto &tile : *chunk.terrain)
			context.generations[{tile.key.category, tile.key.authoritative_id}] = tile.key.generation;
		Snapshot::OpenTTDWorldSource source(context);
		const auto before = InfoMapBytes();
		uint64_t old_vertices = 0, vertices = 0, indices = 0, faces = 0, indexed_faces = 0, parts = 0, upload_bytes = 0;
		for (const auto &[key, chunk] : *root->chunks) {
			const auto input = Landscape::AssembleLandscapeChunk(root, key); REQUIRE(input);
			Landscape::TerrainBuildTicket ticket; ticket.key = key; ticket.width = root->width; ticket.height = root->height;
			ticket.world_epoch = root->world_epoch; ticket.revision = root->revision; ticket.build_id = 1; ticket.input = chunk;
			const std::atomic<uint64_t> epoch{root->world_epoch};
			const auto raw = Landscape::RunTerrainBuild(ticket, {{}, epoch, root->world_epoch});
			REQUIRE(raw.state == Landscape::TerrainBuildState::Ready); REQUIRE(raw.geometry);
			const auto painted = Frontend::PaintVoxelTerrain(*input, *raw.geometry, climate, appearance.Value()); REQUIRE(painted);
			const auto wet = Frontend::MaskWetTerrain(*input, *painted); REQUIRE(wet);
			const auto masked = Frontend::MaskVoxelTunnelPortals(*input, *wet); REQUIRE(masked);
			std::vector<RenderObjectKey> admitted;
			for (const auto &tile : input->Terrain()) if (tile.tile_class == Snapshot::TileClass::Clear && tile.ground == Snapshot::GroundClass::Grass && tile.density == 3 && !tile.snow && !tile.slope) {
				const auto captured = source.CaptureFlatGrassSource(tile.key); REQUIRE(captured);
				REQUIRE(captured.Value().climate == climate); admitted.push_back(tile.key);
			}
			const auto split = Frontend::BuildGrassTerrainParts(*input, *masked, admitted, patch->uv_rect); REQUIRE(split);
			CHECK(split->plain.indices.size() + split->indexed.indices.size() == masked->indices.size());
			CHECK(split->plain.faces.size() + split->indexed.faces.size() == masked->faces.size());
			old_vertices += masked->vertices.size(); indexed_faces += split->indexed.faces.size();
			for (const auto *part : {&split->plain, &split->indexed}) {
				if (part->indices.empty()) continue;
				const auto descriptor = Landscape::TerrainDescriptor(*part); REQUIRE(descriptor); ++parts;
				const auto info = Backend::DescribeMesh(*descriptor, false);
				upload_bytes += info.vertices * info.vertex_stride + info.indices * (info.index_width == Scene::IndexWidth::Bits16 ? 2 : 4);
				vertices += part->vertices.size(); indices += part->indices.size(); faces += part->faces.size();
			}
		}
		REQUIRE(indexed_faces > 0); CHECK(InfoMapBytes() == before);
		report.push_back({{"climate", climate}, {"chunks", root->chunks->size()}, {"parts", parts}, {"triangles", faces}, {"indexed_triangles", indexed_faces},
			{"vertices_before", old_vertices}, {"vertices_after", vertices}, {"indices", indices}, {"mesh_upload_bytes", upload_bytes}, {"byte_formula", "DescribeMesh stride and index width for each part"},
			{"scope", "terrain only, final grass UV split; no uploads, objects, retirement peak, other models or wholeworld capacity acceptance"}});
	}
	const auto path = scratch / "grass-terrain-footprint.json"; REQUIRE_FALSE(fs::exists(path));
	std::ofstream output(path); output << report.dump(2) << '\n'; REQUIRE(output.good());
}
