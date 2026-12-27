/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../world3d/coordinate.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include <filesystem>
#include <fstream>
#include <set>
#include <tuple>
using nlohmann::json;
namespace {
json GenerationCases()
{
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	std::ifstream input(root / "tests/data/world3d/v2/m1-generation-cases.json"); REQUIRE(input.good());
	return json::parse(input);
}
}
TEST_CASE("W37-002 literal generation matrix contains exactly four climates two seeds and two sizes")
{
	const auto fixture = GenerationCases(); CHECK(fixture.at("schema_version") == 1);
	CHECK(fixture.at("sequence") == json::array({"Editor", "GWM_RANDOM", "GenerateTrees"}));
	const auto &cases = fixture.at("cases"); REQUIRE(cases.size() == 16);
	std::set<std::tuple<unsigned, uint32_t, unsigned>> combinations; std::set<std::string> ids;
	for (const auto &item : cases) {
		const unsigned climate = item.at("climate"), side = item.at("side"); const uint32_t seed = item.at("seed");
		CHECK(climate < 4); CHECK((side == 64 || side == 128)); CHECK((seed == 1 || seed == 202512));
		CHECK(combinations.emplace(climate, seed, side).second); CHECK(ids.insert(item.at("id").get<std::string>()).second);
		CHECK(item.at("id") == "climate-" + std::to_string(climate) + "-seed-" + std::to_string(seed) + "-size-" + std::to_string(side));
	}
	for (unsigned climate : {0, 1, 2, 3}) for (uint32_t seed : {1, 202512}) for (unsigned side : {64, 128}) CHECK(combinations.contains({climate, seed, side}));
}

#if defined(WORLD3D_V2_PARITY_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/cocoa_v.h"
#include "../world3d/frontend/native_simulation.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/frontend/water_presenter.h"
#include "../world3d/frontend/vegetation_presenter.h"
#include "../world3d/frontend/road_presenter.h"
#include "../world3d/frontend/m1_road_example.h"
#include "../command_func.h"
#include "../road_cmd.h"
#include "../terraform_cmd.h"
#include "../strings_func.h"
#include "../core/backup_type.hpp"
#include "../genworld.h"
#include "../openttd.h"
#include "../settings_type.h"
#include "../core/random_func.hpp"
#include "../map_func.h"
#include "../tree_map.h"
#include "../town.h"
#include "../industry.h"
#include "../vehicle_base.h"
#include <atomic>
#include <thread>
void GenerateTrees();
namespace {
void ParityNeed(bool ok, const std::string &message) { if (!ok) throw std::runtime_error(message); }
struct NativeSample { std::vector<uint8_t> tiles; json metadata; };
struct NativePair { std::string id; unsigned climate, side; uint32_t seed; NativeSample reference, actual; bool snapshot_valid; };

json CreationSettings()
{
	const auto &c = _settings_game.game_creation;
	return {{"generation_seed", c.generation_seed}, {"starting_year", c.starting_year.base()}, {"ending_year", c.ending_year.base()},
		{"map_x", c.map_x}, {"map_y", c.map_y}, {"land_generator", c.land_generator}, {"oil_refinery_limit", c.oil_refinery_limit},
		{"snow_line_height", c.snow_line_height}, {"snow_coverage", c.snow_coverage}, {"desert_coverage", c.desert_coverage},
		{"heightmap_height", c.heightmap_height}, {"tgen_smoothness", c.tgen_smoothness}, {"tree_placer", to_underlying(c.tree_placer)},
		{"heightmap_rotation", c.heightmap_rotation}, {"se_flat_world_height", c.se_flat_world_height}, {"town_name", c.town_name},
		{"landscape", to_underlying(c.landscape)}, {"world_presentation", to_underlying(c.world_presentation)},
		{"water_borders", c.water_borders.base()}, {"water_border_presets", to_underlying(c.water_border_presets)},
		{"custom_town_number", c.custom_town_number}, {"custom_industry_number", c.custom_industry_number}, {"variety", c.variety},
		{"average_height", to_underlying(c.average_height)}, {"custom_terrain_type", c.custom_terrain_type}, {"custom_sea_level", c.custom_sea_level},
		{"min_river_length", c.min_river_length}, {"river_route_random", c.river_route_random}, {"amount_of_rivers", c.amount_of_rivers}};
}
NativeSample ReadNativeSample()
{
	NativeSample sample; sample.tiles.reserve(Map::Size() * 12); json trees = json::object();
	const auto byte = [&](uint16_t value, bool word = false) { sample.tiles.push_back(value & 255); if (word) sample.tiles.push_back(value >> 8); };
	for (auto tile : Map::Iterate()) {
		byte(tile.type()); byte(tile.height()); byte(tile.m1()); byte(tile.m2(), true); byte(tile.m3()); byte(tile.m4());
		byte(tile.m5()); byte(tile.m6()); byte(tile.m7()); byte(tile.m8(), true);
		if (IsTileType(tile, TileType::Trees)) {
			const auto key = std::to_string(GetTreeType(tile)) + ":" + std::to_string(to_underlying(GetTreeGrowth(tile)));
			if (!trees.contains(key)) trees[key] = 0;
			trees[key] = trees[key].get<uint64_t>() + GetTreeCount(tile);
		}
	}
	sample.metadata = {{"width", Map::SizeX()}, {"height", Map::SizeY()}, {"mode", to_underlying(_game_mode)},
		{"creation", CreationSettings()}, {"height_limit", _settings_game.construction.map_height_limit},
		{"freeform_edges", _settings_game.construction.freeform_edges}, {"random", {_random.state[0], _random.state[1]}},
		{"towns", Town::GetNumItems()}, {"industries", Industry::GetNumItems()}, {"vehicles", Vehicle::GetNumItems()}, {"trees", std::move(trees)}};
	return sample;
}

/** Independent original oracle: no adapter, session, snapshot or presenter call. */
NativeSample OriginalReference(unsigned side)
{
	_game_mode = GameMode::Editor;
	GenerateWorld(GWM_RANDOM, side, side);
	GenerateTrees();
	return ReadNativeSample();
}
void DumpNativeSample(const std::filesystem::path &folder, const std::string &id, const NativeSample &sample)
{
	std::ofstream bytes(folder / (id + ".bin"), std::ios::binary); bytes.write(reinterpret_cast<const char *>(sample.tiles.data()), sample.tiles.size());
	ParityNeed(bool(bytes), "native parity bytes were not saved");
	std::ofstream metadata(folder / (id + ".json")); metadata << sample.metadata.dump(2) << '\n'; ParityNeed(bool(metadata), "native parity metadata was not saved");
}
void CompareNativeMatrix(const json &fixture, std::vector<NativePair> &pairs, size_t *water_coverage = nullptr, size_t *tree_coverage = nullptr, size_t *shore_coverage = nullptr)
{
	using namespace World3D::Frontend;
	auto &front = *static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance())->world3d_frontend; std::string error;
	ParityNeed(front.SetMenuVisible(false, error), error);
	GameSettings baseline; baseline = _settings_newgame;
	const auto folder = std::filesystem::path(std::getenv("TMPDIR")).parent_path();
	std::optional<WaterAppearance> water_art;
	std::shared_ptr<const VegetationAppearance> tree_art;
	if (water_coverage || shore_coverage) {
		std::ifstream input(std::filesystem::path([NSBundle.mainBundle.resourcePath fileSystemRepresentation]) / "World3D/water.vox.json"); ParityNeed(input.good(), "matrix water recipe absent");
		const std::string bytes{std::istreambuf_iterator<char>(input), {}}; const auto art = ReadWaterAppearance(bytes); ParityNeed(bool(art), "matrix water recipe rejected"); water_art = art.Value();
	}
	if(tree_coverage) {
		const auto read=[&](const char *name){std::ifstream file(std::filesystem::path([NSBundle.mainBundle.resourcePath fileSystemRepresentation])/"World3D"/name);ParityNeed(file.good(),"matrix vegetation file absent");return std::string{std::istreambuf_iterator<char>(file),{}};};
		const auto mapping=read("trees.mapping.json");const std::array<std::string,3> packs{read("trees-lod0.pack.json"),read("trees-lod1.pack.json"),read("trees-lod2.pack.json")};const auto art=ReadVegetationAppearance(mapping,{packs[0],packs[1],packs[2]});ParityNeed(bool(art),"matrix vegetation rejected");tree_art=art.Value();
	}
	for (const auto &item : fixture.at("cases")) {
		const unsigned climate = item.at("climate"), side = item.at("side"); const uint32_t seed = item.at("seed");
		ParityNeed(climate < 4 && (side == 64 || side == 128) && (seed == 1 || seed == 202512), "invalid literal native parity case");
		const auto id = "climate-" + std::to_string(climate) + "-seed-" + std::to_string(seed) + "-size-" + std::to_string(side);
		_settings_newgame = baseline;
		_settings_newgame.game_creation.world_presentation = WorldPresentation::Classic;
		_settings_newgame.game_creation.landscape = static_cast<LandscapeType>(climate);
		_settings_newgame.game_creation.generation_seed = seed;
		_settings_newgame.game_creation.map_x = _settings_newgame.game_creation.map_y = side == 64 ? 6 : 7;
		auto reference = OriginalReference(side);
		_settings_newgame = baseline;
		NativeSimulationPort port; const uint8_t log = side == 64 ? 6 : 7;
		ParityNeed(bool(port.RequestLandscape(1, {SeedMode::Exact, seed, log, log, uint8_t(climate), false})), "parity adapter queue rejected");
		ParityNeed(bool(port.PumpGameOwner()), "parity adapter native generation failed");
		const auto world = port.TakeCompletedWorld(); const auto progress = port.ReadProgress();
		ParityNeed(world.has_value() && progress.finished && !progress.aborted && !progress.error, "parity adapter completion absent");
		const auto root = world->snapshot;
		const bool valid = root && !world->road_example_cost && root->schema_version == World3D::Snapshot::SchemaVersion && root->world_epoch > 0 && root->width == side && root->height == side &&
			root->presentation && root->presentation->climate == climate && world->ticket == 1 && world->resolved_seed == seed;
		if (water_coverage || shore_coverage) {
			ParityNeed(valid, "water matrix root metadata rejected"); size_t records = 0, rivers = 0, coasts = 0, surfaces = 0, faces = 0;
			std::set<uint32_t> shores; size_t shore_surfaces = 0;
			for (const auto &[key, domains] : *root->chunks) {
				(void)domains; const auto input = World3D::Landscape::AssembleLandscapeChunk(root,key); ParityNeed(bool(input), "water matrix chunk rejected");
				const auto mesh = BuildVoxelWater(*input,*water_art); ParityNeed(bool(mesh), id + " unsupported generated water geometry"); faces += mesh->faces.size();
				surfaces += std::count_if(mesh->faces.begin(),mesh->faces.end(),[](const auto &f) { return !f.wall; });
				for (const auto &t : input->Water()) if (t.x/16 == key.x && t.y/16 == key.y) { ++records; rivers += t.water == World3D::Snapshot::WaterClass::River; coasts += t.coast; }
				if (shore_coverage) {
					const auto ground = World3D::Landscape::BuildTerrain(input->Terrain(),key,side,side); ParityNeed(bool(ground),"shore terrain rejected");
					const auto masked = MaskWetTerrain(*input,*ground); ParityNeed(bool(masked),"shore terrain masking rejected");
					for (const auto &t : input->Terrain()) if (t.x/16 == key.x && t.y/16 == key.y && t.tile_class == World3D::Snapshot::TileClass::Trees && t.tree_ground == World3D::Snapshot::TreeGroundClass::Shore) {
						ParityNeed(shores.insert(t.key.authoritative_id).second,"duplicate shore core");
						const size_t expected = t.slope == 1 || t.slope == 2 || t.slope == 4 || t.slope == 8 ? 1 : 0;
						const size_t actual = std::count_if(mesh->faces.begin(),mesh->faces.end(),[&](const auto &f) { return f.owner == t.key && !f.wall; });
						ParityNeed(actual == expected,"native shore-tree surface missing"); shore_surfaces += actual;
						ParityNeed(expected == 0,"native generator planted trees on a wet single-corner shore");
						std::vector<std::array<float,3>> original_top, masked_top;
						for (size_t f = 0; f < ground->faces.size(); ++f) if (ground->faces[f].owner == t.key && !ground->faces[f].wall)
							for (size_t c = 0; c < 3; ++c) { const auto p = ground->vertices[ground->indices[f*3+c]].position; original_top.push_back({p.x,p.y,p.z}); }
						for (size_t f = 0; f < masked->faces.size(); ++f) if (masked->faces[f].owner == t.key && !masked->faces[f].wall)
							for (size_t c = 0; c < 3; ++c) { const auto p = masked->vertices[masked->indices[f*3+c]].position; masked_top.push_back({p.x,p.y,p.z}); }
						ParityNeed(original_top.size() == 6 && masked_top == original_top,"native dry bank triangles changed");
						for (size_t f = 0; f < mesh->faces.size(); ++f) if (mesh->faces[f].owner == t.key && !mesh->faces[f].wall)
							for (size_t c = 0; c < 3; ++c) ParityNeed(mesh->vertices[mesh->indices[f*3+c]].position.y == t.base_height*World3D::Coordinate::HEIGHT_SCALE,"shore-tree native water height changed");
						for (size_t f = 0; f < masked->faces.size(); ++f) if (masked->faces[f].owner == t.key && !masked->faces[f].wall) {
							bool wet = true; for (size_t c = 0; c < 3; ++c) wet &= masked->vertices[masked->indices[f*3+c]].position.y == t.base_height*World3D::Coordinate::HEIGHT_SCALE;
							ParityNeed(!wet,"shore-tree ground still covers water");
						}
					}
				}
			}
			json coverage{{"case",id},{"records",records},{"rivers",rivers},{"coasts",coasts},{"surface_triangles",surfaces},{"volume_triangles",faces},{"unsupported",0}};
			if (shore_coverage) {
				std::set<uint32_t> original_shores;
				for (size_t tile = 0; tile < reference.tiles.size()/12; ++tile) {
					const auto *bytes = reference.tiles.data()+tile*12;
					const uint16_t m2 = bytes[3] | uint16_t(bytes[4])<<8;
					if ((bytes[0]>>4) == 4 && ((m2>>6)&7) == 3) original_shores.insert(uint32_t(tile));
				}
				ParityNeed(shores == original_shores,"native shore-tree inventory differs from original bytes");
				coverage["shore_tree_tiles"] = shores.size(); coverage["shore_tree_surface_triangles"] = shore_surfaces;
				*shore_coverage += shores.size();
			}
			std::ofstream output(folder/(id+(shore_coverage?".shore-water.json":".water.json"))); output << coverage.dump(2) << '\n'; ParityNeed(bool(output), "water matrix receipt not saved");
			std::printf("%s %s water=%zu shore=%zu shore_surface=%zu rivers=%zu coasts=%zu surface=%zu volume=%zu unsupported=0\n",shore_coverage?"W37-010":"W37-006",id.c_str(),records,shores.size(),shore_surfaces,rivers,coasts,surfaces,faces); if(water_coverage)++*water_coverage;
		}
		if(tree_coverage) {
			ParityNeed(valid,"forest matrix root rejected");size_t expected=0,rendered=0,shore=0;std::set<uint8_t> types,growth;
			for(const auto &[key,domains]:*root->chunks) {
				(void)domains;const auto input=World3D::Landscape::AssembleLandscapeChunk(root,key);ParityNeed(bool(input),"forest matrix chunk rejected");
				for(const auto &v:input->Vegetation())if(v.x/16==key.x && v.y/16==key.y){expected+=v.tree_count;types.insert(v.tree_type);growth.insert(v.growth);}
				for(const auto &t:input->Terrain())if(t.x/16==key.x && t.y/16==key.y && t.tile_class==World3D::Snapshot::TileClass::Trees && t.tree_ground==World3D::Snapshot::TreeGroundClass::Shore)++shore;
				const auto trees=BuildVoxelVegetation(*input,uint8_t(climate),*tree_art);ParityNeed(bool(trees),id+" unmapped vegetation");rendered+=trees->Count();
				for(size_t group=0;group<trees->slots.size();++group)for(const auto &instance:trees->slots[group])for(uint8_t lod=0;lod<3;++lod)ParityNeed(bool(VegetationBounds(*tree_art,group,lod,instance)),"forest bounds rejected");
			}
			ParityNeed(expected==rendered,"forest count differs from native records");json coverage{{"case",id},{"native_trees",expected},{"rendered_trees",rendered},{"types",types},{"growth",growth},{"shore_tree_tiles",shore},{"unmapped",0},{"base_proxy",0},{"billboard",0}};
			std::ofstream output(folder/(id+".vegetation.json"));output<<coverage.dump(2)<<'\n';ParityNeed(bool(output),"forest receipt not saved");std::printf("W37-007 %s native=%zu rendered=%zu types=%zu growth=%zu shore=%zu unmapped=0 proxy=0 billboard=0\n",id.c_str(),expected,rendered,types.size(),growth.size(),shore);++*tree_coverage;
		}
		auto actual = ReadNativeSample();
		DumpNativeSample(folder, id + ".reference", reference); DumpNativeSample(folder, id + ".adapter", actual);
		std::printf("W37-002 %s equal_tiles=%d equal_metadata=%d snapshot=%d bytes=%zu\n", id.c_str(), reference.tiles == actual.tiles, reference.metadata == actual.metadata, valid, actual.tiles.size());
		pairs.push_back({id, climate, side, seed, std::move(reference), std::move(actual), valid});
	}
}
}
static void CompareRoadExamples()
{
	using namespace World3D::Frontend;
	std::ifstream fixture_file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path()/"tests/data/world3d/v2/m1-road-fixture.json");
	ParityNeed(bool(fixture_file),"road command fixture absent"); const auto fixture=json::parse(fixture_file);
	ParityNeed(fixture.at("schema_version")==1 && fixture.at("road_type")==0 && fixture.at("level_mode")=="Raise" && fixture.at("town")=="Invalid" && fixture.at("disallowed_directions")==0 &&
		fixture.at("query_flags")==json::array({"Auto","NoWater"}) && fixture.at("execute_flags")==json::array({"Auto","NoWater","Execute"}) &&
		fixture.at("level_query_flags")==json::array({"Auto"}) && fixture.at("level_execute_flags")==json::array({"Auto","Execute"}) && fixture.at("cases").size()==2,"road fixture does not describe the exact native command contract");
	std::set<unsigned> sides;
	const GameSettings baseline=_settings_newgame;
	const auto configure=[&](unsigned side) { _settings_newgame=baseline; _settings_newgame.game_creation.world_presentation=WorldPresentation::Classic;
		_settings_newgame.game_creation.landscape=LandscapeType::Temperate; _settings_newgame.game_creation.generation_seed=202512;
		_settings_newgame.game_creation.map_x=_settings_newgame.game_creation.map_y=side==64?6:7; };
	for(const auto &item:fixture.at("cases")) {
		const unsigned side=item.at("side"); ParityNeed((side==64 || side==128) && sides.insert(side).second && item.at("seed")==202512 && item.at("climate")==0,"road fixture must cover64and128 once at exact seed/climate"); configure(side); OriginalReference(side);
		const auto start=TileXY(item.at("start")[0].get<uint32_t>(),item.at("start")[1].get<uint32_t>()),end=TileXY(item.at("end")[0].get<uint32_t>(),item.at("end")[1].get<uint32_t>());
		int64_t cost=0;
		{ // Independent literal original command sequence, never calls production fixture helper.
			AutoRestoreBackup company(_current_company,CompanyID{OWNER_NONE});
			const auto query=Command<Commands::LevelLand>::Do({DoCommandFlag::Auto},end,start,false,LevelMode::Raise);
			ParityNeed(std::get<0>(query).Succeeded(),"independent level query failed");
			const auto executed=Command<Commands::LevelLand>::Do({DoCommandFlag::Auto,DoCommandFlag::Execute},end,start,false,LevelMode::Raise);
			ParityNeed(std::get<0>(executed).Succeeded(),"independent level execution failed");cost+=std::get<0>(executed).GetCost().base();
			for(const auto &r:item.at("roads")) {
				const auto tile=TileXY(r[0].get<uint32_t>(),r[1].get<uint32_t>());const auto bits=RoadBits{r[2].get<uint8_t>()};
				ParityNeed(Command<Commands::BuildRoad>::Do({DoCommandFlag::Auto,DoCommandFlag::NoWater},tile,bits,ROADTYPE_ROAD,{},TownID::Invalid()).Succeeded(),"independent road query failed");
			}
			for(const auto &r:item.at("roads")) {
				const auto executed=Command<Commands::BuildRoad>::Do({DoCommandFlag::Auto,DoCommandFlag::NoWater,DoCommandFlag::Execute},TileXY(r[0].get<uint32_t>(),r[1].get<uint32_t>()),RoadBits{r[2].get<uint8_t>()},ROADTYPE_ROAD,{},TownID::Invalid());
				ParityNeed(executed.Succeeded(),"independent road execution failed");cost+=executed.GetCost().base();
			}
		}
		const auto expected=ReadNativeSample(); configure(side); NativeSimulationPort port; const uint8_t log=side==64?6:7;
		ParityNeed(bool(port.RequestLandscape(1,{SeedMode::Exact,202512,log,log,0,true})) && bool(port.PumpGameOwner()),"road-on adapter failed");
		const auto world=port.TakeCompletedWorld(); ParityNeed(world && world->road_example_cost && *world->road_example_cost==cost,"original road example cost missing or changed");
		const auto actual=ReadNativeSample(); ParityNeed(actual.tiles==expected.tiles && actual.metadata==expected.metadata,"road-on original tile/settings/RNG parity failed");
		std::ifstream recipe(std::filesystem::path([NSBundle.mainBundle.resourcePath fileSystemRepresentation])/"World3D/road.vox.json");
		const auto art=ReadRoadAppearance(std::string{std::istreambuf_iterator<char>(recipe),{}});ParityNeed(bool(art),"native road recipe rejected");size_t records=0,faces=0;
		for(const auto &[key,chunk]:*world->snapshot->chunks) { (void)chunk;const auto input=World3D::Landscape::AssembleLandscapeChunk(world->snapshot,key);ParityNeed(bool(input),"road-on chunk missing");
			const auto mesh=BuildVoxelRoads(*input,art.Value());ParityNeed(bool(mesh),"native flat road unsupported");faces+=mesh->mesh.faces.size();for(const auto &r:input->Roads())records+=r.x/16==key.x && r.y/16==key.y;
		}
		ParityNeed(records==item.at("roads").size() && faces>0,"road-on geometry coverage incomplete");
		const auto before=ReadNativeSample(); std::string original_error;
		{AutoRestoreBackup limit(_settings_game.construction.map_height_limit,uint8_t(TileHeight(start)));AutoRestoreBackup company(_current_company,CompanyID{OWNER_NONE});
			const auto query=Command<Commands::LevelLand>::Do({DoCommandFlag::Auto},end,start,false,LevelMode::Raise);ParityNeed(std::get<0>(query).Failed(),"native error fixture did not fail");
			original_error=GetString(std::get<0>(query).GetErrorMessage());const auto failed=BuildM1RoadExample();ParityNeed(!failed && failed.GetError().Message()==original_error,"original command error was replaced");
		}
		ParityNeed(ReadNativeSample().tiles==before.tiles,"failed native query changed tiles");
		const json receipt{{"side",side},{"original_cost",cost},{"actual_cost",*world->road_example_cost},{"records",records},{"faces",faces},{"equal_tiles",true},{"equal_settings_rng",true},{"original_error",original_error},{"failed_query_mutations",0}};
		std::ofstream output(std::filesystem::path(std::getenv("TMPDIR")).parent_path()/("roads-"+std::to_string(side)+".json"));output<<receipt.dump(2)<<'\n';ParityNeed(bool(output),"road native receipt missing");
		std::printf("W37-009 side=%u records=%zu faces=%zu cost=%lld native_state=equal failed_query_mutations=0\n",side,records,faces,static_cast<long long>(cost));
	}
	_settings_newgame=baseline;
}
static void NativeMatrixJourney(bool water = false, bool vegetation = false, bool roads = false, bool shore = false)
{
	using namespace World3D::Frontend;
	const auto fixture = GenerationCases(); REQUIRE(fixture.at("cases").size() == 16);
	const char *scratch = std::getenv("TMPDIR"); REQUIRE(scratch); std::vector<NativePair> pairs; std::string error; bool ran = false; size_t coverage = 0,tree_coverage=0,shore_coverage=0;
	std::vector<std::string> values{[NSBundle.mainBundle.executablePath fileSystemRepresentation], "-x", "-Q", "-c", std::string(scratch) + "/parity.cfg", "-r", "800x600",
		"-v", "cocoa:no_threads", "-b", "32bpp-simple", "-s", "null", "-m", "null", "-I", "OpenGFX", "-S", "NoSound", "-M", "NoMusic"};
	std::vector<std::string_view> args; for (const auto &value : values) args.push_back(value);
	std::atomic<bool> done{false}; std::thread observer([&] {
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
		while (!done.load()) {
			if (ProcessRenderGuard().Trace().native_presents >= 3 || std::chrono::steady_clock::now() > deadline) {
				VideoDriver::GetInstance()->QueueOnMainThread([&] { ran = true; try { CompareNativeMatrix(fixture, pairs, water ? &coverage : nullptr,vegetation ? &tree_coverage : nullptr,shore ? &shore_coverage : nullptr); if(roads)CompareRoadExamples(); } catch (const std::exception &e) { error = e.what(); } HandleExitGameRequest(); }); return;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	});
	const auto start = std::chrono::steady_clock::now(); const int result = openttd_main(args); done = true; observer.join(); INFO(error);
	CHECK(result == 0); REQUIRE(ran); REQUIRE(error.empty()); REQUIRE(pairs.size() == 16);
	CHECK(std::chrono::steady_clock::now() - start < std::chrono::seconds(60));
	for (const auto &pair : pairs) {
		INFO(pair.id); const bool same_tiles = pair.reference.tiles == pair.actual.tiles; CHECK(same_tiles); CHECK(pair.actual.metadata == pair.reference.metadata); CHECK(pair.snapshot_valid);
		CHECK(pair.actual.tiles.size() == pair.side * pair.side * 12); CHECK(pair.actual.metadata.at("width") == pair.side); CHECK(pair.actual.metadata.at("height") == pair.side);
		CHECK(pair.actual.metadata.at("creation").at("landscape") == pair.climate); CHECK(pair.actual.metadata.at("creation").at("generation_seed") == pair.seed);
		for (const auto *field : {"towns", "industries", "vehicles"}) CHECK(pair.actual.metadata.at(field) == 0);
		for (size_t byte = 0; byte < 12; ++byte) { auto changed = pair.actual.tiles; changed[byte] ^= 1; CHECK(changed != pair.reference.tiles); }
	}
	CHECK(ProcessRenderGuard().ValidateNativeRun());
	if (water) CHECK(coverage == 16);
	if (vegetation) CHECK(tree_coverage == 16);
	if (shore) CHECK(shore_coverage == 299);
}
TEST_CASE("native W37-002 sixteen original landscape cases match the independent native oracle", "[.world3d-native]")
{ NativeMatrixJourney(); }
TEST_CASE("native W37-006 sixteen generated maps have no unsupported voxel water", "[.world3d-native]")
{ NativeMatrixJourney(true); }
TEST_CASE("native W37-007 sixteen generated forests have complete authored voxel mappings", "[.world3d-native]")
{ NativeMatrixJourney(true,true); }
TEST_CASE("native W37-009 optional original road commands retain off parity and on state cost errors", "[.world3d-native]")
{ NativeMatrixJourney(false,false,true); }
TEST_CASE("native W37-010 sixteen original maps retain all shore-tree water and unchanged data", "[.world3d-native]")
{ NativeMatrixJourney(true,true,true,true); }
#endif
