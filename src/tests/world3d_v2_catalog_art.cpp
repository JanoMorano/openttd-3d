/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file world3d_v2_catalog_art.cpp Approved catalog models in the game: reading, placement, colours and picking. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../slope_type.h"
#include "../world3d/frontend/effect_volume.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/content/catalog_pack.h"
#include "../world3d/coordinate.h"
#include "../world3d/frontend/catalog_ground.h"
#include "../world3d/frontend/catalog_infrastructure.h"
#include "../world3d/frontend/catalog_presenter.h"
#include "../world3d/frontend/signal_presenter.h"
#include "../world3d/frontend/vegetation_presenter.h"
#include "../world3d/frontend/rail_presenter.h"
#include "../world3d/frontend/vehicle_presenter.h"
#include "../world3d/frontend/water_presenter.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/picking/ray_geometry.h"
#include "../3rdparty/fmt/format.h"
#include <set>
#include <filesystem>
#include <cstring>
#include <fstream>
using namespace World3D;
namespace {
std::string AssetBytes(const char *name)
{
	std::ifstream file(std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / "assets/world3d/v2" / name, std::ios::binary);
	REQUIRE(file);
	return {std::istreambuf_iterator<char>(file), {}};
}
std::shared_ptr<const Content::CatalogPack> Pack()
{
	static const auto pack = Content::ReadCatalogPack(AssetBytes("catalog/catalog.pack"));
	REQUIRE(pack);
	return pack.Value();
}
/** A flat or sloped map with one small town house, one other house, one oil field and some engines. */
class CatalogSource final : public Snapshot::WorldSource {
public:
	uint8_t stage = 3, well_stage = 3, slope = 0;
	uint32_t field = 8; ///< First tile of the oil field.
	std::array<uint8_t, 4> frame{};
	std::vector<Snapshot::VehicleRecord> vehicles;
	std::function<void(Snapshot::ChunkSnapshot &, Snapshot::TerrainRecord &)> tile; ///< Replaces the houses and the oil field.
	uint64_t revision = 1;
	uint32_t Width() const override { return 32; }
	uint32_t Height() const override { return 32; }
	uint64_t Revision() const override { return this->revision; }
	Snapshot::EntitySnapshot ReadEntities() const override { return {this->vehicles, {}}; }
	Snapshot::ChunkSnapshot ReadChunk(Snapshot::ChunkAddress address) const override
	{
		Snapshot::ChunkSnapshot out;
		for (uint32_t y = address.y * 16; y < address.y * 16 + 16; ++y) for (uint32_t x = address.x * 16; x < address.x * 16 + 16; ++x) {
			Snapshot::TerrainRecord tile{{RenderObjectCategory::Tile, y * 32 + x, 1}, x, y};
			tile.base_height = 4; tile.slope = this->slope; tile.tile_class = Snapshot::TileClass::Clear;
			if (this->tile) { this->tile(out, tile); out.terrain.push_back(tile); continue; }
			if (y == 3 && (x == 3 || x == 5)) {
				tile.tile_class = Snapshot::TileClass::House;
				Snapshot::StructureRecord s{{RenderObjectCategory::House, y * 32 + x, 3}, x, y};
				s.kind = Snapshot::StructureClass::House; s.type_id = x == 3 ? 2 : 11; s.orientation = 0; s.footprint_x = s.footprint_y = 1; s.construction_state = x == 3 ? this->stage : 3;
				out.structures.push_back(s);
			}
			if (y == 8 && x >= this->field && x < this->field + 4) {
				tile.tile_class = Snapshot::TileClass::Industry;
				Snapshot::StructureRecord s{{RenderObjectCategory::Industry, 7, 9}, x, y, Snapshot::StructureClass::Industry, 11};
				s.industry_gfx = uint16_t(29 + x - this->field); s.construction_state = x == this->field + 3 ? this->well_stage : 3; s.animation_frame = this->frame[x - this->field];
				out.structures.push_back(s);
			}
			out.terrain.push_back(tile);
		}
		return out;
	}
};
Snapshot::VehicleRecord Engine(uint32_t id, Snapshot::Facing direction, uint8_t owner = 0)
{
	Snapshot::VehicleRecord v;
	v.key = {RenderObjectCategory::Vehicle, id, 1}; v.kind = Snapshot::VehicleClass::Train; v.engine_type = 0;
	v.position = {200, 104, 32}; v.direction = direction; v.owner = owner;
	return v;
}
std::shared_ptr<const Snapshot::WorldSnapshot> Root(const CatalogSource &source)
{
	Snapshot::SnapshotBuilder builder;
	Snapshot::PresentationState presentation;
	presentation.companies = {{0, 6, {}}, {1, 13, {}}};
	return builder.BuildAfterTick(source, {}, {}, presentation, 1);
}
struct Fixture {
	Backend::NullRenderBackend backend;
	std::shared_ptr<Frontend::CatalogArt> art = std::make_shared<Frontend::CatalogArt>();
	std::unique_ptr<Picking::InspectionProxyScene> scene;
	explicit Fixture()
	{
		REQUIRE(this->backend.Initialize({800, 600, 800, 600}));
		this->art->pack = Pack();
		const auto indices = this->backend.Textures()->Create(this->art->pack->indices, false); REQUIRE(indices);
		for (auto &material : this->art->materials) {
			const auto lut = this->backend.Textures()->Create({256, 1, Scene::TextureFormat::RGBA8_sRGB, std::vector<uint8_t>(1024)}, true); REQUIRE(lut);
			material.mode = Scene::MaterialMode::Emissive; material.roughness = 1; material.texture = indices.Value(); material.palette_texture = lut.Value();
		}
		const auto towns = Frontend::ReadTownAppearance(AssetBytes("structures/towns.vox.json")); REQUIRE(towns);
		const auto industries = Frontend::ReadIndustryAppearance(AssetBytes("structures/industries.vox.json")); REQUIRE(industries);
		this->scene = std::make_unique<Picking::InspectionProxyScene>(this->backend, true, std::nullopt, std::nullopt, std::nullopt, towns.Value(), industries.Value(), std::nullopt, std::nullopt, nullptr, this->art);
	}
	void Show(const std::shared_ptr<const Snapshot::WorldSnapshot> &root, bool diagnostics = false)
	{
		const auto status = this->scene->Update(root, diagnostics);
		INFO((status ? std::string{} : status.GetError().DebugMessage()));
		REQUIRE(status);
	}
	Picking::InspectionProxyView View(RenderObjectKey key) const
	{
		const auto views = this->scene->View();
		const auto at = std::ranges::find_if(views, [&](const auto &v) { return v.actor.key == key; });
		REQUIRE(at != views.end());
		REQUIRE(std::ranges::count_if(views, [&](const auto &v) { return v.actor.key == key; }) == 1);
		return *at;
	}
	Scene::MaterialDescriptor Material(const Picking::InspectionProxyView &view)
	{
		const auto object = this->backend.Objects()->Info(view.object); REQUIRE(object);
		const auto material = this->backend.Materials()->Info(object.Value().material); REQUIRE(material);
		return material.Value().descriptor;
	}
};
constexpr RenderObjectKey HOUSE{RenderObjectCategory::House, 3 * 32 + 3, 3}, OTHER{RenderObjectCategory::House, 3 * 32 + 5, 3}, WELLS{RenderObjectCategory::Industry, 7, 9};
RenderObjectKey Tile(uint32_t x, uint32_t y) { return {RenderObjectCategory::Tile, y * 32 + x, 1}; }
bool Same(const Scene::MaterialDescriptor &a, const Scene::MaterialDescriptor &b) { return a.mode == b.mode && a.texture == b.texture && a.palette_texture == b.palette_texture && a.base_colour == b.base_colour; }
bool Same(Vec3 a, Vec3 b) { return std::abs(a.x - b.x) < 1e-5f && std::abs(a.y - b.y) < 1e-5f && std::abs(a.z - b.z) < 1e-5f; }
}

TEST_CASE("Catalog pack holds every model and refuses damaged files")
{
	const auto pack = Pack();
	CHECK(pack->models.size() == 2373); CHECK(pack->states.size() == 5454);
	CHECK(pack->State("signal-0-0/0")->body.bounds.min.z > .8f); // Bounds hold the model only, not the corner of the tile.
	for (const auto &[id, model] : pack->models) if (model.body.Empty() && model.ground.Empty() && model.legs.Empty()) FAIL(id);
	// A whole pack with one triangle, small enough to damage it everywhere.
	const auto build = [](std::string_view change = {}) {
		const std::array<float, 15> vertices{0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 1, 0, 0, 1, 1}; const std::array<uint16_t, 4> indices{0, 1, 2, 0}; const std::array<uint8_t, 4> texels{1, 2, 3, 4};
		std::string payload(reinterpret_cast<const char *>(vertices.data()), sizeof(vertices)); payload.append(reinterpret_cast<const char *>(indices.data()), sizeof(indices)); payload.append(reinterpret_cast<const char *>(texels.data()), sizeof(texels));
		uint64_t digest = 14695981039346656037ULL; for (size_t at = 0; at < payload.size(); at += 8) { uint64_t word = 0; std::memcpy(&word, payload.data() + at, std::min<size_t>(8, payload.size() - at)); digest = (digest ^ word) * 1099511628211ULL; }
		std::string header = fmt::format(R"({{"schema":2,"vertex_count":3,"index_count":3,"atlas":{{"width":2,"height":2,"white":[0.25,0.25]}},"payload_fnv64":"{:016x}","states":{{"a/0":"m"}},"recoloured":[4],"models":[{{"id":"m","first_vertex":0,"vertex_count":3,"body":{{"first_index":0,"index_count":3}},"ground":{{"first_index":0,"index_count":0}},"track":{{"first_index":0,"index_count":0}},"legs":{{"first_index":0,"index_count":0}}}}]}})", digest);
		if (!change.empty()) { const auto cut = change.find('>'); const auto at = header.find(change.substr(0, cut)); REQUIRE(at != std::string::npos); header.replace(at, cut, change.substr(cut + 1)); }
		std::string bytes = "W3DCAT01"; const std::array<uint32_t, 2> sizes{uint32_t(header.size()), 0}; bytes.append(reinterpret_cast<const char *>(sizes.data()), 8);
		return bytes + header + payload;
	};
	const auto small = build(); const auto read = Content::ReadCatalogPack(small); INFO((read ? std::string{} : read.GetError().DebugMessage())); REQUIRE(read);
	CHECK(read.Value()->State("a/0") == read.Value()->Model("m")); CHECK(read.Value()->State("b/0") == nullptr); CHECK(read.Value()->recoloured[4]);
	for (size_t length = 0; length < small.size(); ++length) if (Content::ReadCatalogPack(std::string_view(small).substr(0, length))) FAIL(length);
	for (size_t at = small.size() - 72; at < small.size(); ++at) { auto damaged = small; damaged[at] = char(damaged[at] ^ 0x41); if (Content::ReadCatalogPack(damaged)) FAIL(at); }
	CHECK_FALSE(Content::ReadCatalogPack(small + '\0'));
	for (const auto change : {"\"schema\":2>\"schema\":1", "\"a/0\":\"m\">\"a/0\":\"n\"", "[4]>[700]", "\"index_count\":3}>\"index_count\":2}", "\"vertex_count\":3,\"body>\"vertex_count\":2,\"body", "0.25,0.25>0.25,1.5"}) { CAPTURE(change); CHECK_FALSE(Content::ReadCatalogPack(build(change))); }
}

TEST_CASE("Every base structure, vehicle and tree of the game has a catalog model")
{
	using S = Snapshot::StructureClass;
	const auto pack = Pack();
	const auto check = [&](Snapshot::StructureRecord s) {
		const auto state = Frontend::CatalogStructureState(s);
		if (!state || !pack->State(*state)) FAIL((state ? *state : std::string("no name")) << " kind " << int(s.kind) << " type " << s.type_id);
	};
	const auto record = [](S kind, uint32_t type, uint8_t way = 0, uint8_t stage = 3) { Snapshot::StructureRecord s; s.kind = kind; s.type_id = type; s.orientation = way; s.construction_state = stage; return s; };
	// Only the root tile of a larger house has a record.
	std::set<unsigned> houses; for (const auto &[state, model] : pack->states) if (state.starts_with("house/")) houses.insert(unsigned(std::stoi(state.substr(6))));
	CHECK(houses.size() > 90);
	for (const unsigned id : houses) for (uint8_t way = 0; way < 4; ++way) for (uint8_t stage = 0; stage < 4; ++stage) check(record(S::House, id, way, stage));
	for (uint16_t gfx = 0; gfx < 175; ++gfx) for (uint8_t stage = 0; stage < 4; ++stage) for (unsigned frame = 0; frame < 256; ++frame) { auto s = record(S::Industry, 0, 0, stage); s.industry_gfx = gfx; s.animation_frame = uint8_t(frame); check(s); }
	for (uint8_t type = 0; type < 5; ++type) for (uint8_t size = 0; size < 6; ++size) { auto s = record(S::Object, type); s.animation_frame = size; check(s); }
	for (uint8_t way = 0; way < 4; ++way) { check(record(S::RailDepot, 0, way)); check(record(S::RoadDepot, 0, way)); check(record(S::ShipDepot, 0, way)); check(record(S::ShipDepot, 1, way)); for (uint8_t part = 0; part < 3; ++part) check(record(S::Lock, part, way)); }
	for (uint8_t gfx = 0; gfx < 8; ++gfx) { check(record(S::Station, 0, gfx)); if (gfx < 6) { check(record(S::Station, 2, gfx)); check(record(S::Station, 3, gfx)); check(record(S::Station, 5, gfx)); } }
	for (uint8_t gfx = 0; gfx < 74; ++gfx) for (unsigned frame = 0; frame < 16; ++frame) { auto s = record(S::Airport, 0, gfx); s.animation_frame = uint8_t(frame); check(s); }
	check(record(S::Station, 4)); check(record(S::Station, 6)); check(record(S::Station, 7, 0)); check(record(S::Station, 7, 1)); check(record(S::Station, 8, 4)); check(record(S::Station, 8, 5));
	for (unsigned id = 0; id < 256; ++id) for (unsigned climate = 0; climate < 4; ++climate) for (unsigned loaded = 0; loaded < 2; ++loaded) if (!pack->State(fmt::format("engine-{}/{}/{}", id, climate, loaded))) FAIL(id);
	const auto voxel = Frontend::ReadVegetationAppearance(AssetBytes("../../../build/v2/GEOMETRY-DETAIL-20261025/packs/trees.mapping.json"), {AssetBytes("../../../build/v2/GEOMETRY-DETAIL-20261025/packs/trees-lod0.pack.json"), AssetBytes("../../../build/v2/GEOMETRY-DETAIL-20261025/packs/trees-lod1.pack.json"), AssetBytes("../../../build/v2/GEOMETRY-DETAIL-20261025/packs/trees-lod2.pack.json")}); REQUIRE(voxel);
	const auto trees = Frontend::CatalogVegetation(*voxel.Value(), *pack); REQUIRE(trees); REQUIRE(trees->models.size() == 49);
	for (const auto &model : trees->models) {
		CHECK(model[0]->indices.size() >= model[1]->indices.size()); CHECK(model[1]->indices.size() <= 350 * 3); CHECK(model[2]->indices.size() <= 90 * 3);
		for (size_t lod = 0; lod < 3; ++lod) { CHECK(Scene::ValidateMeshDescriptor(*model[lod])); CHECK(std::abs(model[lod]->bounds.min.y) < .1f); CHECK(model[lod]->bounds.max.y > model[0]->bounds.max.y * .7f); }
	}
}

TEST_CASE("Town houses use catalog models, their own colours and their own ground")
{
	CatalogSource source; Fixture fixture; fixture.Show(Root(source), false);
	for (const auto &[key, x, state] : {std::tuple{HOUSE, 3u, "house/2/0/3"}, std::tuple{OTHER, 5u, "house/11/0/3"}}) {
		CAPTURE(state);
		const auto &body = fixture.art->pack->State(state)->body; const auto view = fixture.View(key); const auto &mesh = *view.actor.geometry;
		REQUIRE(mesh.indices.size() == body.indices.size());
		for (size_t i = 0; i < mesh.indices.size(); ++i) {
			const auto &v = body.vertices[body.indices[i]]; const auto at = mesh.indices[i];
			REQUIRE(Same(mesh.positions[at], {v.position.x + x, v.position.y + 1 + 1.f / 32 + 1.f / 512, v.position.z + 3})); REQUIRE(mesh.uv0[at] == v.uv);
		}
		CHECK(Same(fixture.Material(view), fixture.art->materials[0])); CHECK(view.actor.pick.key == key); CHECK(view.actor.transparency == Picking::PickTransparency::Houses);
		const auto ground = fixture.View(Tile(x, 3));
		CHECK(Same(fixture.Material(ground), fixture.art->materials[0])); CHECK(ground.actor.geometry->bounds.max.y == 1 + 1.f / 32); CHECK(ground.actor.pick.key == Tile(x, 3)); CHECK(ground.actor.pick.layer == Picking::PickLayer::Terrain);
	}
	CHECK(fixture.scene->View().size() == 6); // Two houses, one oil field and the ground under each.
}

TEST_CASE("Building site shows its own stage and stage two keeps the bare ground")
{
	std::set<size_t> bodies;
	for (uint8_t stage = 0; stage < 4; ++stage) {
		CAPTURE(int(stage));
		CatalogSource source; source.stage = stage; Fixture fixture; fixture.Show(Root(source), false);
		const auto pick = [&](unsigned of) { return fixture.art->pack->State(fmt::format("house/2/0/{}", of)); };
		if (stage == 0 && pick(0)->body.Empty()) continue;
		const auto body = fixture.View(HOUSE).actor.geometry->indices.size(); bodies.insert(body);
		CHECK(body == pick(stage == 2 ? 3 : stage)->body.indices.size());
		const auto *floor = pick(stage == 2 ? 1 : stage); if (floor->ground.Empty()) floor = pick(3); // A site drawn in one piece lies on the finished slab.
		CHECK(fixture.View(Tile(3, 3)).actor.geometry->uv0[0] == floor->ground.vertices[floor->ground.indices[0]].uv);
	}
	CHECK(bodies.size() >= 2);
}

TEST_CASE("Ground under a building on a slope leaves the wall below to the terrain")
{
	CatalogSource source; source.slope = SLOPE_N; Fixture fixture; fixture.Show(Root(source), false);
	const auto &mesh = *fixture.View(Tile(3, 3)).actor.geometry;
	CHECK(mesh.bounds.min.y == 1.25f); CHECK(mesh.bounds.max.y == 1.25f + 1.f / 32); CHECK(mesh.indices.size() == 6 + 4 * 6);
	CHECK(std::abs(fixture.View(HOUSE).actor.geometry->bounds.min.y - (1.25f + 1.f / 32 + 1.f / 512)) < .001f);
}

TEST_CASE("Smoke and fire have flat faces and change with the clock of the game")
{
	using Snapshot::EffectClass;
	struct Kind { EffectClass kind; uint16_t first; unsigned frames; float size; };
	const auto [kind, first, frames, size] = GENERATE(Kind{EffectClass::ChimneySmoke, 3701, 8, 2.f}, Kind{EffectClass::SteamSmoke, 3079, 5, .6f}, Kind{EffectClass::DieselSmoke, 3073, 6, .6f}, Kind{EffectClass::ElectricSpark, 3084, 6, .6f},
		Kind{EffectClass::CrashSmoke, 2040, 5, .8f}, Kind{EffectClass::ExplosionLarge, 3709, 16, 3.f}, Kind{EffectClass::BreakdownSmoke, 3737, 4, .8f}, Kind{EffectClass::ExplosionSmall, 3725, 12, 1.6f}, Kind{EffectClass::CopperMineSmoke, 2040, 5, .8f});
	std::set<const void *> steps;
	for (unsigned frame = 0; frame < frames; ++frame) for (unsigned progress = 0; progress < 16; ++progress) {
		Snapshot::EffectRecord record{}; record.kind = kind; record.picture = first + frame; record.progress = progress;
		const auto volume = Frontend::BuildEffectVolume(record, {.5f, .5f});
		if (!volume) { INFO(frame << ' ' << progress); REQUIRE(frame + 1 == frames); REQUIRE(kind != EffectClass::ChimneySmoke); REQUIRE(kind != EffectClass::BreakdownSmoke); continue; } // Dissolved.
		const auto &mesh = *volume->mesh;
		steps.insert(&mesh); REQUIRE(Frontend::BuildEffectVolume(record, {.5f, .5f})->mesh == volume->mesh);
		REQUIRE(mesh.indices.size() % 3 == 0); REQUIRE(mesh.colours.size() == mesh.positions.size()); REQUIRE(mesh.normals.size() == mesh.positions.size()); REQUIRE(mesh.uv0.size() == mesh.positions.size());
		REQUIRE(*std::ranges::max_element(mesh.indices) < mesh.positions.size());
		REQUIRE(std::ranges::all_of(mesh.positions, [](const auto &p) { return std::isfinite(p.x + p.y + p.z); }));
		const auto &b = mesh.bounds; REQUIRE(std::max({b.max.x - b.min.x, b.max.y - b.min.y, b.max.z - b.min.z}) < size);
		REQUIRE(std::min({b.max.x - b.min.x, b.max.y - b.min.y, b.max.z - b.min.z}) > .01f); // Not a flat picture.
		for (size_t i = 0; i < mesh.indices.size(); i += 3) for (size_t c = 1; c < 3; ++c) REQUIRE(mesh.normals[mesh.indices[i]].x == mesh.normals[mesh.indices[i + c]].x); // Flat faces.
	}
	CHECK(steps.size() >= frames);
	Snapshot::EffectRecord record{}; record.kind = kind; record.picture = first - 1; CHECK_FALSE(Frontend::BuildEffectVolume(record, {.5f, .5f}));
	for (const auto model : {EffectClass::Bulldozer, EffectClass::Bubble}) { record.kind = model; record.picture = 5000; CHECK_FALSE(Frontend::BuildEffectVolume(record, {.5f, .5f})); }
}

TEST_CASE("Oil field is one object across chunks and its wells move")
{
	CatalogSource source; source.field = GENERATE(8u, 14u); // The second one lies across two chunks.
	Fixture fixture; fixture.Show(Root(source), false);
	const auto view = fixture.View(WELLS); CHECK(Same(fixture.Material(view), fixture.art->materials[0])); CHECK(view.actor.pick.key == WELLS);
	CHECK(view.actor.geometry->bounds.max.x - view.actor.geometry->bounds.min.x > 3);
	const auto ground = fixture.View(Tile(source.field, 8)); CHECK(ground.actor.pick.key == WELLS); CHECK(ground.actor.geometry->bounds.max.x == source.field + 4);
	const auto resting = view.actor.geometry, again = (fixture.Show(Root(source), false), fixture.View(WELLS).actor.geometry); CHECK(resting == again);
	source.frame = {2, 2, 2, 2}; source.revision = 2; fixture.Show(Root(source), false);
	const auto moved = fixture.View(WELLS).actor.geometry; bool same = moved->positions.size() == resting->positions.size(); for (size_t i = 0; same && i < moved->positions.size(); ++i) same = Same(moved->positions[i], resting->positions[i]); CHECK_FALSE(same);
	source.well_stage = 1; source.revision = 3; fixture.Show(Root(source), false);
	CHECK(Same(fixture.Material(fixture.View(WELLS)), fixture.art->materials[0]));
}

TEST_CASE("Company property takes the colour of its owner")
{
	using S = Snapshot::StructureClass;
	CatalogSource source;
	source.tile = [](auto &out, auto &tile) {
		if (tile.y != 5 || tile.x < 4 || tile.x > 6) return;
		tile.tile_class = tile.x == 5 ? Snapshot::TileClass::Railway : tile.x == 6 ? Snapshot::TileClass::Object : Snapshot::TileClass::Station;
		Snapshot::StructureRecord s{{tile.x == 5 ? RenderObjectCategory::Tile : tile.x == 6 ? RenderObjectCategory::Object : RenderObjectCategory::Station, tile.x == 5 ? tile.y * 32 + tile.x : 40 + tile.x, 1}, tile.x, tile.y};
		s.kind = tile.x == 5 ? S::RailDepot : tile.x == 6 ? S::Object : S::Station; s.type_id = tile.x == 6 ? 2 : 0; s.orientation = tile.x == 5 ? 1 : 0; s.owner = tile.x == 4 ? 0 : tile.x == 5 ? 1 : 255;
		out.structures.push_back(s);
		Snapshot::InfrastructureRecord f{tile.key, tile.x, tile.y}; f.rail_type = 2; f.rail_bits = tile.x == 4 ? 1 : 0; out.infrastructure.push_back(f);
	};
	Fixture fixture; fixture.Show(Root(source), false);
	CHECK(Same(fixture.Material(fixture.View({RenderObjectCategory::Station, 44, 1})), fixture.art->materials[7]));
	const auto depot = fixture.View(Tile(5, 5)); CHECK(Same(fixture.Material(depot), fixture.art->materials[14]));
	// The depot has no rails in the infrastructure, so it brings those of its own type; the station's are laid by the map.
	CHECK(depot.actor.geometry->indices.size() == fixture.art->pack->State("rail-depot-1/0")->body.indices.size() + fixture.art->pack->State("rail-2-2/0")->body.indices.size());
	CHECK(fixture.View({RenderObjectCategory::Station, 44, 1}).actor.geometry->indices.size() == fixture.art->pack->State("rail-station-0/0")->body.indices.size());
	CHECK(Same(fixture.Material(fixture.View({RenderObjectCategory::Object, 46, 1})), fixture.art->materials[0]));
	CHECK(std::ranges::count_if(fixture.scene->PaletteMaterials(), [](const auto &m) { return m.palette == 7 || m.palette == 14; }) == 2);
	REQUIRE(fixture.scene->Clear()); CHECK(fixture.backend.Meshes()->LiveCount() == 0); CHECK(fixture.backend.Materials()->LiveCount() == 0);
}

TEST_CASE("Ways follow the ground, bridges stand on it and tunnels open the hill")
{
	CatalogSource source;
	std::vector<Snapshot::InfrastructureRecord> ways;
	source.tile = [&](auto &out, auto &tile) {
		Snapshot::InfrastructureRecord f{tile.key, tile.x, tile.y};
		for (const auto &way : ways) if (way.x == tile.x && way.y == tile.y) { f = way; f.key = tile.key; if (way.rail_bits || way.road_bits) tile.tile_class = way.road_bits ? Snapshot::TileClass::Road : Snapshot::TileClass::Railway; }
		if (f.portal.start != UINT32_MAX) tile.tile_class = Snapshot::TileClass::TunnelBridge;
		out.infrastructure.push_back(f);
	};
	const auto pack = Pack();
	const auto build = [&] { const auto input = Landscape::AssembleLandscapeChunk(Root(source), {0, 0}); REQUIRE(input); auto built = Frontend::BuildCatalogInfrastructure(*input, *pack); REQUIRE(built); return *built; };
	const auto triangles = [&](const char *state) { return pack->State(state)->body.indices.size() / 3; };
	Snapshot::InfrastructureRecord way{{}, 4, 4};
	SECTION("rails and roads") {
		way.rail_bits = 1; way.rail_type = 2; ways = {way};
		CHECK(build().mesh.faces.size() == triangles("rail-2-1/0"));
		source.slope = SLOPE_NE; auto mesh = build().mesh; // The track climbs towards x = 0.
		float low = 9, high = 0; for (const auto &v : mesh.vertices) { low = std::min(low, v.position.y); high = std::max(high, v.position.y); }
		CHECK(low < 1.1f); CHECK(high > 1.23f);
		source.slope = 0; way.rail_bits = 0; way.rail_type = 255; way.road_bits = way.road_connections = 5; way.road_type = 0; way.roadside = 3; ways = {way};
		CHECK(build().mesh.faces.size() == triangles("road-0-5/1"));
		ways[0].roadside = 1; CHECK(build().mesh.faces.size() == triangles("road-0-5/0"));
		ways[0].rail_bits = 1; ways[0].rail_type = 0; CHECK(build().mesh.faces.size() == triangles("crossing-0-0/0"));
		CHECK(build().unsupported.empty()); ways[0].road_type = 7; CHECK(build().unsupported.size() == 1);
	}
	SECTION("bridge") {
		for (const bool axis : {false, true}) for (uint8_t type = 0; type < 13; ++type) for (const uint8_t transport : {0, 1}) {
			CAPTURE(axis, int(type), int(transport)); ways.clear();
			Snapshot::RouteSpan span; const auto index = [&](uint32_t along) { return axis ? (3 + along) * 32 + 6 : 6 * 32 + 3 + along; };
			span.start = index(0); span.end = index(4); span.height = 6; span.type = type; span.transport = transport; span.rail_type = transport ? 255 : 0; span.road_type = transport ? 0 : 63; span.flat_ramp = true; span.pillars = 15;
			for (uint32_t i = 0; i < 5; ++i) { Snapshot::InfrastructureRecord f{{}, index(i) % 32, index(i) / 32}; (i == 0 || i == 4 ? f.portal : f.overhead) = span; ways.push_back(f); }
			const auto mesh = build().mesh; REQUIRE_FALSE(mesh.faces.empty());
			float low = 99, left = 99, right = 0; for (const auto &v : mesh.vertices) { low = std::min(low, v.position.y); const float along = axis ? v.position.z : v.position.x; left = std::min(left, along); right = std::max(right, along); }
			CHECK(low < 1.5f); CHECK(low > .9f); CHECK(std::abs(left - 3) < .1f); CHECK(std::abs(right - 8) < .1f);
			CHECK(std::ranges::all_of(mesh.faces, [&](const auto &f) { return f.role == Landscape::SurfaceRole::Bridge && f.owner.authoritative_id == index(0); }));
			if (!pack->Model(fmt::format("bridge-{}/middle", type))->legs.Empty()) CHECK(low < 1.1f);
			// Where the game leaves the pillars out only the beams of the deck are left between the ramps.
			for (auto &f : ways) f.overhead.pillars = 0;
			for (const auto &v : build().mesh.vertices) if (const float along = axis ? v.position.z : v.position.x; along > 4.1f && along < 6.9f) REQUIRE(v.position.y > 1.36f);
		}
	}
	SECTION("aqueduct") {
		for (const bool axis : {false, true}) {
			CAPTURE(axis); ways.clear();
			const auto index = [&](uint32_t along) { return axis ? (3 + along) * 32 + 6 : 6 * 32 + 3 + along; };
			for (uint32_t i = 0; i < 5; ++i) {
				Snapshot::RouteSpan span; span.start = index(i == 4 ? 4 : 0); span.end = index(i == 4 ? 0 : 4); span.height = 6; span.transport = 2; span.direction = i == 4 ? (axis ? 3 : 0) : (axis ? 1 : 2);
				Snapshot::InfrastructureRecord f{{}, index(i) % 32, index(i) / 32}; (i == 0 || i == 4 ? f.portal : f.overhead) = span; ways.push_back(f);
			}
			const auto mesh = build().mesh; CHECK(mesh.faces.size() == 2 * triangles("aqueduct/1") + 3 * triangles("aqueduct/0"));
			float low = 99, outer = 99, inner = 99;
			for (const auto &v : mesh.vertices) {
				const float along = axis ? v.position.z : v.position.x; low = std::min(low, v.position.y);
				if (std::abs(along - 3) < .001f) outer = std::min(outer, v.position.y); // The head's edge on the bank.
				if (along < 3.999f && along > 3.9f) inner = std::min(inner, v.position.y); if (std::abs(along - 4) < .001f) inner = std::min(inner, v.position.y);
			}
			CHECK(low == Approx(1)); CHECK(inner < outer - .2f); // Pillars stand on the ground; the abutment deepens towards the span.
		}
	}
	SECTION("tunnel") {
		source.slope = SLOPE_NW; Snapshot::RouteSpan span; span.start = 6 * 32 + 3; span.end = 6 * 32 + 8; span.height = 4; span.transport = 0; span.rail_type = 0; span.direction = 2; span.tunnel = true;
		Snapshot::InfrastructureRecord f{{}, 3, 6}; f.portal = span; ways = {f};
		const auto mesh = build().mesh; CHECK(mesh.faces.size() == triangles("tunnel-0/2"));
		const auto input = Landscape::AssembleLandscapeChunk(Root(source), {0, 0}); const auto raw = Landscape::BuildTerrain(input->Terrain(), input->Key(), 32, 32, input->Foundations()); REQUIRE(raw);
		const auto masked = Frontend::MaskCatalogTunnelPortals(*input, *raw); REQUIRE(masked); CHECK(masked->faces.size() != raw->faces.size());
		const auto covered = [&](const Landscape::TerrainMesh &terrain, float along) {
			for (size_t face = 0; face < terrain.faces.size(); ++face) if (!terrain.faces[face].wall && Picking::RayTriangle({{3 + along, 9, 6.51f}, {0, -1, 0}}, terrain.vertices[terrain.indices[3 * face]].position, terrain.vertices[terrain.indices[3 * face + 1]].position, terrain.vertices[terrain.indices[3 * face + 2]].position)) return true;
			return false;
		};
		// Open in front of the portal and over the bore, whole behind its dark end; the mound closes the bore from above.
		CHECK(covered(*raw, .2f)); CHECK_FALSE(covered(*masked, .2f)); CHECK_FALSE(covered(*masked, .6f)); CHECK(covered(*masked, .85f));
		const auto ground = Frontend::CatalogGround::Of(pack); REQUIRE(ground); const auto painted = ground->Terrain(*input, *masked, 0); REQUIRE(painted);
		CHECK_FALSE(covered(painted->indexed, .2f)); CHECK(covered(painted->indexed, .6f)); CHECK(covered(painted->indexed, .85f));
	}
}

TEST_CASE("Ground, water and fences wear their catalog pictures on every slope")
{
	CatalogSource source; unsigned kind = 0;
	source.tile = [&](auto &out, auto &tile) {
		tile.ground = Snapshot::GroundClass(kind); tile.density = 3; if (kind == 3) { tile.field_type = 4; if (tile.x == 4 && tile.y == 4) tile.fence_styles = 1 | 2 << 3 | 3 << 6 | 7 << 9; }
		if (tile.x == 9 && tile.y > 1 && tile.y < 13) { tile.tile_class = Snapshot::TileClass::Water; tile.slope = 0; tile.water = Snapshot::WaterClass::River; }
		out.infrastructure.push_back({tile.key, tile.x, tile.y});
	};
	const auto pack = Pack(); const auto ground = Frontend::CatalogGround::Of(pack); REQUIRE(ground);
	const auto wears = [&](const auto &mesh, size_t face, const char *state) {
		/* The whole triangle must lie on one drawn half: beside it the picture only holds padding. */
		const auto &body = pack->State(state)->body;
		for (size_t half = 0; half < body.indices.size(); half += 3) {
			const auto a = body.vertices[body.indices[half]].uv, b = body.vertices[body.indices[half + 1]].uv, d = body.vertices[body.indices[half + 2]].uv; bool inside = true;
			for (size_t c = 0; c < 3; ++c) {
				const auto uv = mesh.vertices[mesh.indices[face * 3 + c]].uv; const float area = (b[1] - d[1]) * (a[0] - d[0]) + (d[0] - b[0]) * (a[1] - d[1]);
				const float u = ((b[1] - d[1]) * (uv[0] - d[0]) + (d[0] - b[0]) * (uv[1] - d[1])) / area, v = ((d[1] - a[1]) * (uv[0] - d[0]) + (a[0] - d[0]) * (uv[1] - d[1])) / area;
				inside = inside && std::min({u, v, 1 - u - v}) > -.01f;
			}
			if (inside) return true;
		}
		return false;
	};
	const std::array<std::array<const char *, 2>, 5> expected{{{"terrain-1-0/0", "terrain-slopes/"}, {"scenery-rough_sprites-0/0", "scenery-rough_sprites-0/"}, {"scenery-rock_sprites-0/0", "scenery-rock_sprites-0/"}, {"scenery-field_sprites-3/0", "scenery-field_sprites-3/"}, {"terrain-6-1/0", "terrain-6-1/"}}};
	constexpr std::array<unsigned, 32> OFFSETS{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 0, 0, 0, 0, 0, 0, 0, 0, 16, 0, 0, 0, 17, 0, 15, 18, 0}; // As the native table of ground sprites.
	for (kind = 0; kind < 5; ++kind) for (const uint8_t slope : {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 23, 27, 29, 30}) {
		CAPTURE(kind, int(slope)); source.slope = slope;
		const auto input = Landscape::AssembleLandscapeChunk(Root(source), {0, 0}); REQUIRE(input); const auto raw = Landscape::BuildTerrain(input->Terrain(), input->Key(), 32, 32, input->Foundations()); REQUIRE(raw);
		const auto parts = ground->Terrain(*input, *raw, 0); REQUIRE(parts); REQUIRE_FALSE(parts->indexed.faces.empty());
		size_t faces = 0;
		for (size_t face = 0; face < parts->indexed.faces.size(); ++face) if (parts->indexed.faces[face].x == 4 && parts->indexed.faces[face].y == 4) {
			const auto name = slope && kind < 4 ? fmt::format("{}{}", expected[kind][1], OFFSETS[slope]) : std::string(expected[kind][0]);
			REQUIRE(pack->State(name)); CHECK(wears(parts->indexed, face, name.c_str())); ++faces;
		}
		CHECK(faces >= 2);
		if (slope) continue;
		const auto built = Frontend::BuildCatalogInfrastructure(*input, *pack); REQUIRE(built);
		CHECK(built->mesh.faces.size() == (kind == 3 ? (pack->State("scenery-fence_sprites-0/0")->body.indices.size() + pack->State("scenery-fence_sprites-1/1")->body.indices.size() + pack->State("scenery-fence_sprites-2/0")->body.indices.size()) / 3 : 0));
	}
	/* Elsewhere than in the temperate climate the flat grass covers slopes, darkened as the drawn ones are. */
	kind = 0;
	for (const auto &[slope, darkest] : std::array<std::pair<uint8_t, int>, 4>{{{0, 255}, {3, 255}, {6, 173}, {12, 186}}}) {
		CAPTURE(int(slope)); source.slope = slope; const auto input = Landscape::AssembleLandscapeChunk(Root(source), {0, 0}); REQUIRE(input); const auto raw = Landscape::BuildTerrain(input->Terrain(), input->Key(), 32, 32, input->Foundations()); REQUIRE(raw);
		const auto parts = ground->Terrain(*input, *raw, 1); REQUIRE(parts);
		for (size_t face = 0; face < parts->indexed.faces.size(); ++face) if (parts->indexed.faces[face].x == 4 && parts->indexed.faces[face].y == 4) { CHECK(wears(parts->indexed, face, "terrain-1-1/0")); CHECK(int(parts->indexed.vertices[parts->indexed.indices[face * 3]].tint[0]) == darkest); }
	}
	kind = 0; source.slope = 0; const auto art = Frontend::ReadWaterAppearance(AssetBytes("m1/water.vox.json")); REQUIRE(art); const auto input = Landscape::AssembleLandscapeChunk(Root(source), {0, 0}); const auto shape = Frontend::BuildVoxelWater(*input, art.Value()); REQUIRE(shape);
	/* Cutting banks divides the tiles of the whole chunk anew, across the halves of the pictures. */
	const auto raw = Landscape::BuildTerrain(input->Terrain(), input->Key(), 32, 32, input->Foundations()); REQUIRE(raw); const auto wet = Frontend::MaskWetTerrain(*input, *raw); REQUIRE(wet);
	const auto banks = ground->Terrain(*input, *wet, 0); REQUIRE(banks); CHECK(banks->indexed.faces.size() + banks->plain.faces.size() > wet->faces.size());
	size_t astray = 0; for (size_t face = 0; face < banks->indexed.faces.size(); ++face) astray += !wears(banks->indexed, face, "terrain-1-0/0");
	CHECK(astray == 0);
	const auto water = ground->Water(*input, *shape); REQUIRE(water); REQUIRE(water->faces.size() >= shape->faces.size());
	for (size_t face = 0; face < water->faces.size(); ++face) if (!water->faces[face].wall) CHECK(wears(*water, face, "water-2/0"));
}

TEST_CASE("Signals show the catalog model of their type and state beside the track")
{
	CatalogSource source; unsigned type = 0, green = 0;
	source.tile = [&](auto &out, auto &tile) {
		Snapshot::InfrastructureRecord f{tile.key, tile.x, tile.y};
		if (tile.x == 4 && tile.y == 4) { tile.tile_class = Snapshot::TileClass::Railway; f.rail_bits = 1; f.rail_type = 0; Snapshot::DeviceRecord d{tile.key, 4, 4}; d.signal_bits = 12; d.signal_states = green ? 12 : 0; d.signal_types = type; out.devices.push_back(d); }
		out.infrastructure.push_back(f);
	};
	const auto pack = Pack();
	for (type = 0; type < 6; ++type) for (green = 0; green < 2; ++green) {
		const auto parts = Frontend::BuildVoxelDevices(*Root(source), {}, 0, pack.get()); REQUIRE(parts); REQUIRE(parts->size() == 2);
		std::array<Vec3, 2> middle;
		for (size_t i = 0; i < 2; ++i) {
			CHECK((*parts)[i].model == pack->State(fmt::format("signal-{}-0/{}", type, green)));
			const auto &m = (*parts)[i].instance.transform; const auto &b = (*parts)[i].model->body.bounds; const Vec3 p{(b.min.x + b.max.x) / 2, b.min.y, (b.min.z + b.max.z) / 2};
			middle[i] = {m[0] * p.x + m[2] * p.z + m[3], p.y + m[7], m[8] * p.x + m[10] * p.z + m[11]};
			CHECK(middle[i].x > 4); CHECK(middle[i].x < 5.1f); CHECK(middle[i].z > 4); CHECK(middle[i].z < 5); CHECK(std::abs(middle[i].y - 1) < .1f);
		}
		CHECK((middle[0].z < 4.45f) != (middle[1].z < 4.45f)); // One on each side of the track.
	}
}

TEST_CASE("Locomotive stands on the rail and points its nose where it goes")
{
	using F = Snapshot::Facing;
	const auto pack = Pack();
	const std::array<std::pair<float, float>, 8> forward{{{-1, -1}, {-1, 0}, {-1, 1}, {0, 1}, {1, 1}, {1, 0}, {1, -1}, {0, -1}}};
	for (uint8_t d = 0; d < 8; ++d) {
		CAPTURE(int(d));
		CatalogSource source; source.vehicles = {Engine(4, F(d))};
		const auto vehicles = Frontend::BuildCatalogVehicles(*Root(source), *pack); REQUIRE(vehicles); REQUIRE(vehicles->size() == 1);
		const auto &vehicle = vehicles->front(); const auto matrix = Scene::BuildObjectMatrix(vehicle.transform); REQUIRE(matrix);
		const auto middle = Scene::TransformPoint(*matrix, {.5f, 0, .5f}); REQUIRE(middle);
		CHECK(Same(*middle, {200 / 16.f, 32 / 8.f * Coordinate::HEIGHT_SCALE + .042f, 104 / 16.f}));
		// The chimney is the only part near the front that is this high.
		Vec3 chimney{}; unsigned count = 0;
		for (const auto &[p, uv] : vehicle.model->body.vertices) if (p.y > .18f) { const auto q = Scene::TransformPoint(*matrix, p); chimney.x += q->x; chimney.z += q->z; ++count; }
		REQUIRE(count > 0);
		const float dx = chimney.x / count - middle->x, dz = chimney.z / count - middle->z, length = std::hypot(forward[d].first, forward[d].second);
		CHECK((dx * forward[d].first + dz * forward[d].second) / length > .1f);
		CHECK(std::abs(dx * forward[d].second - dz * forward[d].first) / length < .01f);
		// Climbing lifts the nose by one level per tile; the rear head of a set looks back but climbs the same way.
		for (const bool reversed : {false, true}) {
			source.vehicles[0].incline = 1; source.vehicles[0].reversed = reversed; source.revision += 1;
			const auto climbing = Frontend::BuildCatalogVehicles(*Root(source), *pack); REQUIRE(climbing); const auto tilted = Scene::BuildObjectMatrix(climbing->front().transform); REQUIRE(tilted);
			const auto centre = Scene::TransformPoint(*tilted, {.5f, 0, .5f}), nose = Scene::TransformPoint(*tilted, {1, 0, .5f}); REQUIRE(nose); CHECK(Same(*centre, *middle));
			const float sign = reversed ? -1.f : 1.f; CHECK(std::abs(sign * (nose->y - centre->y) - .5f * climbing->front().transform.scale.x * std::sin(std::atan(Coordinate::HEIGHT_SCALE))) < 1e-4f);
			CHECK(sign * ((nose->x - centre->x) * forward[d].first + (nose->z - centre->z) * forward[d].second) > .3f);
		}
	}
}

TEST_CASE("Locomotives cover their rails, fit between platforms and are larger than every road vehicle")
{
	const auto pack = Pack();
	const auto size = [&](uint32_t engine, Snapshot::VehicleClass kind) {
		CatalogSource source; source.vehicles = {Engine(engine, Snapshot::Facing(1))}; source.vehicles[0].kind = kind; source.vehicles[0].engine_type = uint16_t(engine);
		const auto vehicles = Frontend::BuildCatalogVehicles(*Root(source), *pack); REQUIRE(vehicles); REQUIRE(vehicles->size() == 1);
		const auto &b = vehicles->front().model->body.bounds; const auto &scale = vehicles->front().transform.scale;
		return Vec3{(b.max.x - b.min.x) * scale.x, b.max.y * scale.y, (b.max.z - b.min.z) * scale.z};
	};
	constexpr float RAILS = .208f, PLATFORMS = .376f; // Outer edges of the rail heads; free width between two platforms.
	Vec3 road{};
	for (const uint32_t engine : {116, 129, 141}) { const auto q = size(engine, Snapshot::VehicleClass::Road); road = {std::max(road.x, q.x), std::max(road.y, q.y), std::max(road.z, q.z)}; }
	for (const uint32_t engine : {0, 7, 24, 54, 84}) {
		CAPTURE(engine); const auto q = size(engine, Snapshot::VehicleClass::Train);
		CHECK(q.z > RAILS); CHECK(q.z < PLATFORMS - .05f); CHECK(q.x <= .5f);
		CHECK(q.x > road.x); CHECK(q.y > road.y * 1.35f); CHECK(q.z > road.z * 1.2f);
		if (engine < 23 || engine > 26) CHECK(q.y / q.z == Approx(1.55f).margin(.12f)); // A real locomotive, without a pantograph.
	}
}

TEST_CASE("Wagons fill half a tile and an engine at an end of its train is longer towards its free end")
{
	const auto pack = Pack();
	const auto ends = [&](uint32_t engine, int8_t free_end, bool reversed) {
		CatalogSource source; source.vehicles = {Engine(engine, Snapshot::Facing(5))}; auto &v = source.vehicles[0]; v.engine_type = uint16_t(engine); v.free_end = free_end; v.reversed = reversed;
		const auto vehicles = Frontend::BuildCatalogVehicles(*Root(source), *pack); REQUIRE(vehicles); REQUIRE(vehicles->size() == 1);
		const auto &b = vehicles->front().model->body.bounds; const auto &at = vehicles->front().transform;
		const auto matrix = Scene::BuildObjectMatrix(at); REQUIRE(matrix); const auto tail = Scene::TransformPoint(*matrix, {b.min.x, 0, .5f}), nose = Scene::TransformPoint(*matrix, {b.max.x, 0, .5f}); REQUIRE(tail); REQUIRE(nose);
		CHECK(tail->z == Approx(104 / 16.f)); CHECK(nose->z == Approx(104 / 16.f));
		return std::array{tail->x - 200 / 16.f, nose->x - 200 / 16.f}; // Travelling along +X, from the place the game gives.
	};
	for (const uint32_t engine : {0u, 14u, 25u, 27u, 30u, 54u, 84u}) {
		CAPTURE(engine); const auto wagon = ends(engine, 0, false);
		CHECK(wagon[1] - wagon[0] == Approx(.495f)); CHECK(std::abs(wagon[0] + wagon[1]) < .05f);
		const auto front = ends(engine, 1, false); CHECK(front[0] == Approx(wagon[0])); CHECK(front[1] - front[0] == Approx(.495f * 1.3f));
		const auto flipped = ends(engine, -1, false); CHECK(flipped[1] == Approx(wagon[1])); CHECK(flipped[1] - flipped[0] == Approx(.495f * 1.3f));
		const auto rear = ends(engine, 1, true); CHECK(rear[0] == Approx(-wagon[0])); CHECK(rear[1] < rear[0]); // The rear head points backwards.
	}
}

TEST_CASE("Pantographs of electric engines touch the wire and every other train passes under it")
{
	const auto pack = Pack();
	size_t trains = 0;
	for (uint32_t engine = 0; engine < 116; ++engine) for (const bool loaded : {false, true}) {
		CatalogSource source; source.vehicles = {Engine(engine, Snapshot::Facing(1))}; source.vehicles[0].loaded = loaded; source.vehicles[0].engine_type = uint16_t(engine);
		const auto vehicles = Frontend::BuildCatalogVehicles(*Root(source), *pack); REQUIRE(vehicles); if (vehicles->empty()) continue;
		const auto &v = vehicles->front(); const float ground = 32.f / 8 * Coordinate::HEIGHT_SCALE, top = v.transform.translation.y + v.model->body.bounds.max.y * v.transform.scale.y - ground;
		CAPTURE(engine, loaded); ++trains;
		const bool rail = engine < 54, wagon = rail ? engine >= 27 : engine < 84 ? engine >= 57 : engine >= 89;
		if (wagon) CHECK(top < (rail ? .36f : .415f)); // No wagon stands above the roofs of the locomotives.
		if (engine == 27 || engine == 57 || engine == 89) CHECK(top > (rail ? .35f : .4f)); // Passengers sit as high as the driver.
		if (engine >= 23 && engine <= 26) CHECK(top == Approx(Frontend::WIRE_HEIGHT).margin(1e-4)); else CHECK(top < Frontend::WIRE_HEIGHT - .01f);
	}
	CHECK(trains == 232);
	// The gate of a depot: nothing hangs into the way of the train over the middle of the track.
	for (const unsigned way : {0u, 1u, 2u, 3u}) {
		const auto &depot = pack->State(fmt::format("rail-depot-{}/0", way))->body; const bool along_x = way % 2 == 0; const float at = way == 0 || way == 3 ? .08f : .92f; float lowest = 1;
		for (size_t i = 0; i < depot.indices.size(); i += 3) {
			const auto p = [&](size_t c) { return depot.vertices[depot.indices[i + c]].position; };
			for (float across = .4f; across <= .6f; across += .02f) for (const auto &[a, b, c] : {std::array{p(0), p(1), p(2)}, std::array{p(0), p(2), p(1)}}) {
				const World3D::Ray3 up{along_x ? Vec3{at, .08f, across} : Vec3{across, .08f, at}, {0, 1, 0}};
				if (const auto hit = World3D::Picking::RayTriangle(up, a, b, c)) lowest = std::min(lowest, float(hit->point.y));
			}
		}
		CAPTURE(way, lowest); CHECK(lowest > Frontend::WIRE_HEIGHT);
	}
	for (const unsigned bits : {5u, 10u}) {
		const auto &tram = pack->State(fmt::format("road-1-{}/0", bits))->body; float lowest = 1;
		for (const auto &p : tram.vertices) if (p.position.y > .5f) lowest = std::min(lowest, Frontend::TramHeight(p.position.y));
		CHECK(lowest > .3f); CHECK(Frontend::TramHeight(.573f) == Approx(Frontend::WIRE_HEIGHT)); CHECK(Frontend::TramHeight(.03f) == .03f);
	}
}

TEST_CASE("Tram tracks lie above every road, pavement and level crossing")
{
	const auto pack = Pack();
	CatalogSource source; Snapshot::InfrastructureRecord way;
	source.tile = [&](auto &out, auto &tile) {
		Snapshot::InfrastructureRecord f{tile.key, tile.x, tile.y};
		if (tile.x == 6 && tile.y == 6) { f = way; f.key = tile.key; f.x = f.y = 6; tile.tile_class = Snapshot::TileClass::Road; }
		out.infrastructure.push_back(f);
	};
	const auto check = [&](const std::string &road, unsigned bits) {
		const auto input = Landscape::AssembleLandscapeChunk(Root(source), {0, 0}); REQUIRE(input);
		const auto built = Frontend::BuildCatalogInfrastructure(*input, *pack); REQUIRE(built); CHECK(built->unsupported.empty());
		const auto &mesh = built->mesh; const auto *surface = pack->State(road), *tram = pack->State(fmt::format("road-1-{}/2", bits)); REQUIRE(surface); REQUIRE(tram);
		// The surface of the road is laid first, the tracks follow.
		const size_t first = surface->body.indices.size(), last = first + tram->body.indices.size(); REQUIRE(mesh.indices.size() >= last); // Wires of electric rails may come after.
		const auto at = [&](size_t i) { return mesh.vertices[mesh.indices[i]].position; };
		size_t all = 0, hidden = 0; const float base = at(first).y - tram->body.vertices[tram->body.indices[0]].position.y;
		for (size_t i = first; i < last; i += 3) {
			const auto a = at(i), b = at(i + 1), c = at(i + 2); if (a.y - base < .01f || a.y - base > .1f || std::abs(a.y - b.y) > 1e-4f || std::abs(a.y - c.y) > 1e-4f) continue; // Neither wires, sides nor the feet of the posts.
			const World3D::Ray3 ray{{(a.x + b.x + c.x) / 3, a.y + .2f, (a.z + b.z + c.z) / 3}, {0, -1, 0}}; ++all;
			for (size_t k = 0; k < first; k += 3) if (const auto hit = World3D::Picking::RayTriangle(ray, at(k), at(k + 1), at(k + 2)); hit && hit->distance < .2f + 1e-5f && hit->distance > .1f) { ++hidden; break; }
		}
		CAPTURE(road, bits, all, hidden); CHECK(all > 0); CHECK(hidden * 20 <= all);
	};
	way.road_type = 0; way.tram_type = 1;
	for (const unsigned road : {5u, 10u, 15u, 3u}) for (const unsigned tram : {5u, 10u, 15u}) for (const int state : {0, 1, 2}) {
		way.road_connections = way.road_bits = uint8_t(road); way.tram_connections = uint8_t(tram); way.roadside = state == 1 ? 2 : 1; way.snow_or_desert = state == 2; source.revision += 1;
		check(fmt::format("road-0-{}/{}", road, state), tram);
	}
	for (const uint8_t type : {0, 1, 2, 3}) for (const unsigned road : {5u, 10u}) {
		way.road_connections = way.road_bits = uint8_t(road); way.tram_connections = uint8_t(road); way.rail_type = type; way.rail_bits = road == 10 ? 2 : 1; way.roadside = 1; way.snow_or_desert = false; source.revision += 1;
		check(fmt::format("crossing-{}-{}/0", type, road == 10 ? 1 : 0), road);
	}
}

TEST_CASE("Shadow and rotor of an aircraft have no direction and do not stop the 3D world")
{
	const auto pack = Pack();
	CatalogSource source; source.vehicles = {Engine(4, Snapshot::Facing(0)), Engine(217, Snapshot::Facing(255)), Engine(217, Snapshot::Facing(255))};
	for (const size_t i : {1, 2}) { source.vehicles[i].key.authoritative_id = uint32_t(100 + i); source.vehicles[i].kind = Snapshot::VehicleClass::Aircraft; source.vehicles[i].subtype = i == 1 ? 4 : 6; }
	const auto vehicles = Frontend::BuildCatalogVehicles(*Root(source), *pack); REQUIRE(vehicles); CHECK(vehicles->size() == 2); // The shadow is not drawn.
}

TEST_CASE("Locomotives share one mesh, differ by company colour and can be picked")
{
	using F = Snapshot::Facing;
	CatalogSource source;
	source.vehicles = {Engine(1, F::E, 0), Engine(2, F::SW, 0), Engine(3, F::N, 1), Engine(4, F::N, 0), Engine(5, F::N, 0)};
	source.vehicles[3].status = 1; source.vehicles[4].engine_type = 300;
	Fixture fixture;
	for (const bool diagnostics : {false, true}) {
		CAPTURE(diagnostics);
		fixture.Show(Root(source), diagnostics);
		const auto one = fixture.View(source.vehicles[0].key), two = fixture.View(source.vehicles[1].key), three = fixture.View(source.vehicles[2].key);
		CHECK(one.actor.geometry == two.actor.geometry); CHECK(Same(fixture.Material(one), fixture.art->materials[7])); CHECK(Same(fixture.Material(three), fixture.art->materials[14]));
		CHECK(one.actor.pick.key == source.vehicles[0].key); CHECK(one.actor.pick.layer == Picking::PickLayer::Vehicle); CHECK(one.actor.pick.tile == Picking::PickTile{12, 6});
		const auto views = fixture.scene->View();
		CHECK(std::ranges::count_if(views, [](const auto &v) { return v.actor.key.category == RenderObjectCategory::Vehicle; }) == (diagnostics ? 5 : 3));
	}
	const auto materials = fixture.scene->PaletteMaterials(); REQUIRE(materials.size() == 2);
	CHECK(std::set{materials[0].palette, materials[1].palette} == std::set<uint8_t>{7, 14});
	CHECK_FALSE(fixture.scene->Capture()); // Presentation needs a colour receipt for every indexed material.

	fixture.Show(Root(source), false);
	const auto meshes = fixture.backend.Meshes()->LiveCount(); const auto object = fixture.View(source.vehicles[0].key).object;
	source.vehicles[0].position.x += 1; source.revision = 2;
	fixture.Show(Root(source), false);
	CHECK(fixture.backend.Meshes()->LiveCount() == meshes); CHECK(fixture.View(source.vehicles[0].key).object == object);
	source.vehicles.clear(); source.revision = 3;
	fixture.Show(Root(source), false); CHECK(fixture.scene->PaletteMaterials().empty());
	REQUIRE(fixture.scene->Clear()); CHECK(fixture.backend.Meshes()->LiveCount() == 0); CHECK(fixture.backend.Materials()->LiveCount() == 0);
}
