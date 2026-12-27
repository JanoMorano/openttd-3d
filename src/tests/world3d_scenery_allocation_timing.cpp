/* OpenTTD-3D, GNU GPL version 2. Pre-optimization bitwise scenery oracle. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../core/format.hpp"
#include "../world3d/frontend/scenery_presenter.h"
#include "../world3d/snapshot/content_hash.h"
#include <bit>
#include <filesystem>
#include <fstream>
#include "../safeguards.h"
using namespace World3D;
namespace {
void SceneryOutputHash(Snapshot::ContentHasher &hash,const Frontend::SceneryModel &model)
{
	const auto number=[&](float value){hash.Add(std::bit_cast<uint32_t>(value));};
	const auto point=[&](Vec3 value){number(value.x);number(value.y);number(value.z);};
	const auto points=[&](const auto &rows){hash.Add(rows.size());for(const auto value:rows)point(value);};
	const auto streams=[&](const auto &rows){hash.Add(rows.size());for(const auto &row:rows)for(float value:row)number(value);};
	const auto &asset=model.aggregate;hash.Add(asset.key);hash.Add(asset.inspection_key);hash.Add(asset.x);hash.Add(asset.y);hash.Add(asset.signature);point(model.origin);
	for(const auto &part:model.parts){hash.Add(part.first_index);hash.Add(part.index_count);}
	const auto &mesh=asset.mesh;points(mesh.positions);points(mesh.normals);streams(mesh.tangents);streams(mesh.uv0);streams(mesh.colours);
	hash.Add(mesh.company_mask.size());for(float value:mesh.company_mask)number(value);
	hash.Add(mesh.indices.size());for(auto index:mesh.indices)hash.Add(index);point(mesh.bounds.min);point(mesh.bounds.max);
}
}
TEST_CASE("W44-010 scenery clipping allocation preserves bitwise model output", "[.world3d-scenery-allocation-timing]")
{
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"assets/world3d/v2/scenery/base.vox.json");REQUIRE(file);
	const auto art=Frontend::ReadSceneryAppearance(std::string{std::istreambuf_iterator<char>(file),{}});REQUIRE(art);
	constexpr std::array<uint8_t,19> slopes{0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,23,27,29,30};
	Snapshot::ContentHasher hash;size_t cases=0;std::array<std::array<std::array<std::array<bool,2>,3>,4>,4> covered{};
	for(size_t slope=0;slope<slopes.size();++slope)for(unsigned recipe=0;recipe<22;++recipe)for(uint8_t quality=0;quality<4;++quality)for(uint8_t lod=0;lod<3;++lod) {
		const uint8_t climate=uint8_t((slope+recipe+quality+lod)%4);const bool far=(slope/2+recipe/4+quality+lod/2)%2;const uint32_t coordinate=far?4094:1;
		Snapshot::TerrainRecord tile{{RenderObjectCategory::Tile,coordinate*4096+coordinate,7},coordinate,coordinate};tile.base_height=4;tile.slope=slopes[slope];tile.tile_class=Snapshot::TileClass::Clear;tile.density=3;
		if(recipe<10) {
			tile.ground=Snapshot::GroundClass::Fields;tile.field_type=uint8_t(recipe<9?recipe+1:7);const unsigned style=recipe%8;
			tile.fence_styles=uint16_t(recipe==9?(1|(2<<3)|(3<<6)|(6<<9)):(style|(style<<3)|(style<<6)|(style<<9)));
		} else if(recipe<18) {tile.ground=Snapshot::GroundClass::Rough;tile.clear_variant=uint8_t(recipe-10);}
		else {tile.ground=Snapshot::GroundClass::Rocks;tile.clear_variant=uint8_t((recipe-18)%2);tile.snow=recipe>=20;tile.density=uint8_t(recipe%4);}
		Snapshot::WorldSnapshot root;root.width=root.height=4096;root.world_epoch=7;root.revision=11;auto prefs=std::make_shared<Snapshot::PresentationState>();prefs->climate=climate;prefs->voxel_detail=quality;root.presentation=prefs;
		Snapshot::ChunkDomains chunk;chunk.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::vector{tile});root.chunks=std::make_shared<const Snapshot::ChunkDomainsMap>(Snapshot::ChunkDomainsMap{{{coordinate/16,coordinate/16},chunk}});
		const auto models=Frontend::BuildVoxelSceneryComponents(root,art.Value(),Frontend::GeometryView{{},lod});CAPTURE(slope,recipe,quality,lod,climate,far);REQUIRE(models);REQUIRE(models->size()==1);
		hash.Add(climate);hash.Add(quality);hash.Add(lod);hash.Add(recipe);hash.Add(slopes[slope]);hash.Add(models->size());for(const auto &model:*models)SceneryOutputHash(hash,model);
		covered[climate][quality][lod][far]=true;++cases;
	}
	CHECK(cases==5016);for(const auto &climate:covered)for(const auto &quality:climate)for(const auto &lod:quality)for(bool present:lod)CHECK(present);
	fmt::print("W44-010 scenery allocation bitwise cases={} hash={}\n",cases,hash.Value());std::fflush(stdout);
	CHECK(hash.Value()==uint64_t{1104753917384385320}); // Pre-change 5016-case baseline: scenery-bitwise-baseline.log (2026-10-26).
}
