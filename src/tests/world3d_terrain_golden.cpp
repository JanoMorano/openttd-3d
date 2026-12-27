/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/landscape/terrain_build.h"
#include "../world3d/landscape/terrain_chunk_presentation.h"
#include "../world3d/landscape/terrain_material.h"
#include "../world3d/backend/null_backend.h"
#include "../landscape.h"
#include <filesystem>
#include <fstream>
#include <set>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
using nlohmann::json;
TEST_CASE("W09-019 export actual nine chunk terrain presentation and independent native height oracle","[.world3d-native]")
{
	const char *destination=std::getenv("WORLD3D_TERRAIN_GOLDEN_OUTPUT"); REQUIRE(destination); const std::filesystem::path path(destination); REQUIRE(path.is_absolute()); REQUIRE(std::filesystem::is_directory(path));
	constexpr std::array<uint8_t,19> slopes{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30}; constexpr uint64_t generation=0xfedcba9876543210ULL;
	std::vector<Snapshot::TerrainRecord> tiles; std::vector<Snapshot::InfrastructureRecord> foundations; std::set<uint8_t> seen; size_t foundation_count=0;
	for (uint32_t y=0;y<48;++y) for (uint32_t x=0;x<48;++x) {
		Snapshot::TerrainRecord tile; tile.key={RenderObjectCategory::Tile,y*48+x,generation}; tile.x=x; tile.y=y; tile.base_height=4+(x+y)%3; tile.slope=slopes[(x+7*y)%19]; tile.tile_class=(x==47 || y==47)?Snapshot::TileClass::Void:Snapshot::TileClass::Clear; tile.density=3; tile.ground=x>=32?Snapshot::GroundClass::Desert:Snapshot::GroundClass::Grass; tile.snow=x>=16 && x<32; tiles.push_back(tile);
		Snapshot::InfrastructureRecord f; f.key=tile.key; f.x=x; f.y=y; f.surface_base_height=tile.base_height; f.surface_slope=tile.slope;
		if (tile.tile_class!=Snapshot::TileClass::Void) { seen.insert(tile.slope); if (x%7==0 && (tile.slope==1 || tile.slope==2 || tile.slope==4 || tile.slope==8)) { f.has_foundation=true; Slope slope=Slope(tile.slope); f.surface_base_height+=ApplyFoundationToSlope(y%2?Foundation::Leveled:Foundation::InclinedX,slope); f.surface_slope=slope; ++foundation_count; } } foundations.push_back(f);
	}
	REQUIRE(seen.size()==19); REQUIRE(foundation_count>0); auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>();
	for (uint32_t cy=0;cy<3;++cy) for (uint32_t cx=0;cx<3;++cx) {
		const ChunkKey key{cx,cy}; const auto bounds=BuildChunkBounds(key,48,48); std::vector<Snapshot::TerrainRecord> input; std::vector<Snapshot::InfrastructureRecord> infra;
		for (size_t i=0;i<tiles.size();++i) if (bounds->apron.Contains(tiles[i].x,tiles[i].y)) { input.push_back(tiles[i]); infra.push_back(foundations[i]); }
		Snapshot::ChunkDomains domain; domain.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::move(input)); domain.infrastructure=std::make_shared<const std::vector<Snapshot::InfrastructureRecord>>(std::move(infra)); domain.structures=std::make_shared<const std::vector<Snapshot::StructureRecord>>(); domain.vegetation=std::make_shared<const std::vector<Snapshot::VegetationRecord>>(); domain.devices=std::make_shared<const std::vector<Snapshot::DeviceRecord>>(); chunks->emplace(key,std::move(domain));
	}
	Snapshot::WorldSnapshot root; root.width=root.height=48; root.world_epoch=1; root.revision=1; root.chunks=chunks; CpuChunkCache cache(48,48); Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({512,512,512,512})); Scene::ResourceRetirement retirement(*backend.Fence()); std::atomic<uint64_t> epoch{1}; const Scene::WorkCancellation cancel{{},epoch,1}; Scene::MaterialDescriptor material; material.mode=Scene::MaterialMode::Emissive; material.double_sided=true;
	json output{{"schema",1},{"map_side",48},{"capture_side",512},{"generation",generation},{"slope_count",seen.size()},{"foundation_count",foundation_count},{"chunks",json::array()},{"height_reference",json::array()}};
	const auto point=[](Vec3 p) { return json::array({p.x,p.y,p.z}); };
	for (const auto &[key,input]:*chunks) {
		REQUIRE(cache.Observe(key,input)); TerrainChunkPresentation presentation(cache,key,backend,retirement,1,{RenderObjectCategory::Tile,key.y*16*48+key.x*16,generation}); REQUIRE(presentation.EnsureCoverage(root,material)); const auto ticket=StartTerrainBuild(cache,root,key); REQUIRE(ticket); const auto result=RunTerrainBuild(*ticket,cancel); REQUIRE(ApplyTerrainBuild(cache,1,result)); REQUIRE(result.geometry); REQUIRE(result.descriptor);
		Scene::MeshDescriptor coloured;
		for (size_t i=0;i<result.descriptor->indices.size();++i) {
			const auto source=result.descriptor->indices[i]; const auto &face=result.geometry->faces[i/3]; const auto &tile=tiles[face.y*48+face.x]; const auto colour=TerrainMaterial(ClassifyTerrainMaterial(tile,0,face.wall)).base_colour;
			coloured.indices.push_back(uint32_t(i)); coloured.positions.push_back(result.descriptor->positions[source]); coloured.normals.push_back(result.descriptor->normals[source]); coloured.uv0.push_back(result.descriptor->uv0[source]); coloured.colours.push_back(colour); coloured.company_mask.push_back(0);
		} coloured.bounds=result.descriptor->bounds;
		const auto displayed=std::make_shared<const Scene::MeshDescriptor>(std::move(coloured)); REQUIRE(presentation.Commit(root,ticket->revision,displayed,material)); const auto view=presentation.View(); REQUIRE(view.geometry==result.geometry); const auto primitives=TerrainSemantics(*view.geometry,*view.mesh,material); REQUIRE(primitives);
		json chunk{{"key",json::array({key.x,key.y})},{"vertices",json::array()},{"indices",displayed->indices},{"faces",json::array()}};
		for (size_t i=0;i<displayed->positions.size();++i) chunk["vertices"].push_back({point(displayed->positions[i]),point(displayed->normals[i]),displayed->uv0[i],displayed->colours[i]});
		for (const auto &face:result.geometry->faces) chunk["faces"].push_back({face.owner.authoritative_id,face.x,face.y,face.wall}); output["chunks"].push_back(std::move(chunk)); REQUIRE(presentation.Clear()); REQUIRE(retirement.Collect());
	}
	REQUIRE(output["chunks"].size()==9); REQUIRE(backend.Meshes()->LiveCount()==0); REQUIRE(backend.Materials()->LiveCount()==0); REQUIRE(backend.Objects()->LiveCount()==0); REQUIRE(backend.Shutdown());
	for (uint32_t py=0;py<512;++py) for (uint32_t px=0;px<512;++px) {
		const double x=(px+.5)*48/512,z=(py+.5)*48/512; const uint32_t tx=uint32_t(x),ty=uint32_t(z); if (tx>=47 || ty>=47) { output["height_reference"].push_back(0); continue; }
		const auto &f=foundations[ty*48+tx]; output["height_reference"].push_back(f.surface_base_height*.25+GetPartialPixelZ(int((x-tx)*16),int((z-ty)*16),Slope(f.surface_slope))/32.0);
	}
	std::ofstream file(path/"fixture.json"); REQUIRE(file); file<<output.dump()<<'\n'; file.close(); REQUIRE(file); CHECK(output["height_reference"].size()==512*512);
}
