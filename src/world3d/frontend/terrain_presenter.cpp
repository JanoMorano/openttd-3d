/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "terrain_presenter.h"
#include "../coordinate.h"
#include "../../3rdparty/nlohmann/json.hpp"
namespace World3D::Frontend {
namespace {
using Colour = std::array<float, 3>;
constexpr uint32_t VoxelBaseRegion = 1u << 30; ///< Render-only tag; strip our base before repainting cached geometry.
void Require(bool condition) { if (!condition) throw std::runtime_error("invalid M1 terrain appearance"); }
TerrainAppearance::Colour ReadColour(const nlohmann::json &value)
{
	Require(value.is_array() && value.size() == 4);
	for (const auto &c : value) Require(c.is_number_integer() && c >= 0 && c <= 255);
	Require(value[3] == 255); return value.get<TerrainAppearance::Colour>();
}
Colour Linear(const TerrainAppearance::Colour &bytes)
{
	Colour out; for (size_t i = 0; i < 3; ++i) { const float v = bytes[i] / 255.f; out[i] = v <= .04045f ? v / 12.92f : std::pow((v + .055f) / 1.055f, 2.4f); } return out;
}
Colour Blend(Colour a, Colour b, float t) { for (size_t i = 0; i < 3; ++i) a[i] = a[i] * (1 - t) + b[i] * t; return a; }
std::optional<std::array<uint8_t, 4>> Tint(const Snapshot::TerrainRecord &tile, uint8_t climate, bool wall, const TerrainAppearance &art)
{
	using namespace Landscape;
	auto key = ClassifyTerrainMaterial(tile, climate, wall);
	if (tile.tile_class == Snapshot::TileClass::Water && !tile.coast) key = {TerrainGround::Shore, climate, 3, 0, false, wall};
	if (key.ground == TerrainGround::Diagnostic) return {};
	const auto soil = Linear(art.soil[climate]), grass = Linear(art.grass[climate]); Colour colour = grass;
	switch (key.ground) {
		case TerrainGround::Grass: colour = Blend(soil, grass, key.density / 3.f); break;
		case TerrainGround::Rough: for (auto &v : colour) v *= .8f; break;
		case TerrainGround::Rocks: colour = Linear(art.rock); break;
		case TerrainGround::Fields: colour = Linear(art.fields[key.field_type - 1]); break;
		case TerrainGround::Desert: colour = Blend(grass, Linear(art.sand), (key.density + 1) / 4.f); break;
		case TerrainGround::Shore: colour = Blend(soil, Linear(art.sand), .75f); break;
		default: return {};
	}
	if (key.snow) colour = Blend(colour, Linear(art.snow), (key.density + 1) / 4.f);
	if (wall) { colour = key.ground == TerrainGround::Rocks ? Linear(art.rock) : soil; for (auto &v : colour) v *= .8f; }
	return std::array<uint8_t, 4>{uint8_t(std::lround(colour[0] * 255)), uint8_t(std::lround(colour[1] * 255)), uint8_t(std::lround(colour[2] * 255)), 255};
}
}
Backend::Result<TerrainAppearance> ReadTerrainAppearance(std::string_view bytes)
{
	try {
		Require(bytes.size() <= 65536); const auto json = nlohmann::json::parse(bytes);
		Require(json.is_object() && json.size() == 12);
		Require(json.at("schema_version") == 1 && json.at("kind") == "m1-terrain-volume" && json.at("tile_size") == 1 &&
			json.at("height_step") == World3D::Coordinate::HEIGHT_SCALE && json.at("voxel_size") == .125 && json.at("base_depth") == .5);
		TerrainAppearance out;
		Require(json.at("grass").is_array() && json.at("grass").size() == 4 && json.at("soil").is_array() && json.at("soil").size() == 4);
		for (size_t i = 0; i < 4; ++i) { out.grass[i] = ReadColour(json.at("grass")[i]); out.soil[i] = ReadColour(json.at("soil")[i]); }
		out.rock = ReadColour(json.at("rock")); out.sand = ReadColour(json.at("sand")); out.snow = ReadColour(json.at("snow"));
		Require(json.at("fields").is_array() && json.at("fields").size() == 9);
		for (size_t i = 0; i < 9; ++i) out.fields[i] = ReadColour(json.at("fields")[i]); return out;
	} catch (const std::exception &e) { return Backend::Error(Backend::ErrorCategory::InvalidData, e.what()); }
}
std::optional<Landscape::TerrainMesh> PaintVoxelTerrain(const Landscape::LandscapeChunkInput &input,
	const Landscape::TerrainMesh &source, uint8_t climate, const TerrainAppearance &art)
{
	using namespace Landscape;
	if (climate > 3 || source.faces.size() * 3 != source.indices.size()) return {};
	std::map<RenderObjectKey, const Snapshot::TerrainRecord *> tiles;
	std::map<std::pair<uint32_t, uint32_t>, const Snapshot::TerrainRecord *> positions;
	for (const auto &t : input.Terrain()) { tiles.emplace(t.key, &t); positions.emplace(std::pair{t.x, t.y}, &t); }
	TerrainMesh out;
	std::map<std::pair<uint32_t, std::array<uint8_t, 4>>, uint32_t> vertices;
	for (size_t f = 0; f < source.faces.size(); ++f) {
		for (size_t c = 0; c < 3; ++c) if (source.indices[f * 3 + c] >= source.vertices.size()) return {};
		if (source.vertices[source.indices[f * 3]].material & VoxelBaseRegion) continue;
		const auto tile = tiles.find(source.faces[f].owner); if (tile == tiles.end()) return {};
		const auto tint = Tint(*tile->second, climate, source.faces[f].wall, art); if (!tint) return {};
		out.faces.push_back(source.faces[f]);
		for (size_t c = 0; c < 3; ++c) {
			const auto index = source.indices[f * 3 + c]; if (index >= source.vertices.size()) return {};
			const auto [at, added] = vertices.emplace(std::pair{index, *tint}, uint32_t(out.vertices.size()));
			if (added) { auto v = source.vertices[index]; v.tint = *tint; out.vertices.push_back(v); } out.indices.push_back(at->second);
		}
	}
	const auto quad = [&](const Snapshot::TerrainRecord &t, std::array<Vec3, 4> points, Vec3 normal, const std::array<uint8_t, 4> &tint) {
		const uint32_t start = uint32_t(out.vertices.size());
		for (const auto p : points) { TerrainVertex v; v.position = p; v.normal = *PackTerrainNormal(normal); v.tint = tint; v.material = VoxelBaseRegion; out.vertices.push_back(v); }
		for (uint32_t c : {0u, 1u, 2u, 0u, 2u, 3u}) out.indices.push_back(start + c);
		out.faces.push_back({t.key, t.x, t.y, true}); out.faces.push_back({t.key, t.x, t.y, true});
	};
	const auto bounds = BuildChunkBounds(input.Key(), input.Width(), input.Height())->core;
	constexpr std::array<Vec3, 4> offsets{{{1,0,0},{1,0,1},{0,0,1},{0,0,0}}}, normals{{{1,0,0},{0,0,1},{-1,0,0},{0,0,-1}}};
	constexpr int dx[]{1,0,-1,0}, dy[]{0,1,0,-1};
	for (const auto &t : input.Terrain()) if (bounds.Contains(t.x, t.y) && t.tile_class != Snapshot::TileClass::Void) {
		const auto tint = Tint(t, climate, true, art); if (!tint) return {};
		std::array<Vec3, 4> bottom; for (size_t c = 0; c < 4; ++c) bottom[c] = {t.x + offsets[c].x, -art.base_depth, t.y + offsets[c].z};
		quad(t, bottom, {0,-1,0}, *tint);
		for (size_t edge = 0; edge < 4; ++edge) {
			const int64_t x = int64_t(t.x) + dx[edge], y = int64_t(t.y) + dy[edge];
			const auto neighbor = positions.find({uint32_t(x), uint32_t(y)});
			if (!IsVoidNeighbor(x, y, input.Width(), input.Height()) && neighbor != positions.end() && neighbor->second->tile_class != Snapshot::TileClass::Void) continue;
			const auto a = bottom[edge], b = bottom[(edge + 1) & 3];
			quad(t, {{{a.x,0,a.z},{b.x,0,b.z},b,a}}, normals[edge], *tint);
		}
	}
	return out;
}
}
