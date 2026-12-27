/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "water_presenter.h"
#include "../coordinate.h"
#include "../landscape/water_surface_inputs.h"
#include "../../3rdparty/nlohmann/json.hpp"
namespace World3D::Frontend {
namespace {
using namespace Landscape;
using Tile = Snapshot::TerrainRecord;
using Point = std::array<float, 3>;
void Require(bool condition) { if (!condition) throw std::runtime_error("invalid M1 water appearance"); }
bool WaterBearing(const Tile &t)
{
	return t.tile_class == Snapshot::TileClass::Water ||
		(t.tile_class == Snapshot::TileClass::Trees && t.tree_ground == Snapshot::TreeGroundClass::Shore);
}
bool Supported(const Tile &t,bool lock=false)
{
	if (t.water != Snapshot::WaterClass::Sea && t.water != Snapshot::WaterClass::River && t.water != Snapshot::WaterClass::Canal) return false;
	if (t.coast) { constexpr std::array<uint8_t, 16> legal{1,2,3,4,6,7,8,9,11,12,13,14,23,27,29,30}; return t.water == Snapshot::WaterClass::Sea && std::find(legal.begin(), legal.end(), t.slope) != legal.end(); }
	return t.slope == 0 || ((t.water == Snapshot::WaterClass::River || lock) && (t.slope == 3 || t.slope == 6 || t.slope == 9 || t.slope == 12));
}
float WaterHeight(const Tile &t, Vec3 p)
{
	const float base = t.base_height * World3D::Coordinate::HEIGHT_SCALE, x = p.x - t.x, z = p.z - t.y;
	if (t.coast) return base;
	switch (t.slope) { case 3: return base + x * World3D::Coordinate::HEIGHT_SCALE; case 6: return base + z * World3D::Coordinate::HEIGHT_SCALE; case 9: return base + (1-z) * World3D::Coordinate::HEIGHT_SCALE; case 12: return base + (1-x) * World3D::Coordinate::HEIGHT_SCALE; default: return base; }
}
bool WetCorner(const Tile &t, Vec3 p)
{
	if (t.coast && t.slope != 1 && t.slope != 2 && t.slope != 4 && t.slope != 8) return false;
	for (uint8_t c = 0; c < 4; ++c) {
		const auto corner = WorldTransform::TileCorner(t.x, t.y, t.base_height, t.slope, c);
		if (corner.x == p.x && corner.z == p.z && corner.y == p.y && (!t.coast || corner.y == t.base_height * World3D::Coordinate::HEIGHT_SCALE)) return true;
	}
	return false;
}
std::array<uint8_t, 4> Linear(const WaterAppearance::Colour &bytes)
{
	std::array<uint8_t, 4> out{0,0,0,255};
	for (size_t i = 0; i < 3; ++i) { const float v = bytes[i] / 255.f; out[i] = uint8_t(std::lround(255 * (v <= .04045f ? v / 12.92f : std::pow((v+.055f)/1.055f, 2.4f)))); } return out;
}
/** Clipped ground triangles may collapse to a covered line; no zero-area face is emitted. */
void Emit(TerrainMesh &mesh, TerrainFace face, std::array<TerrainVertex, 3> vertices)
{
	const auto a = vertices[0].position, b = vertices[1].position, c = vertices[2].position;
	const auto normal = PackTerrainNormal({(b.y-a.y)*(c.z-a.z)-(b.z-a.z)*(c.y-a.y), (b.z-a.z)*(c.x-a.x)-(b.x-a.x)*(c.z-a.z), (b.x-a.x)*(c.y-a.y)-(b.y-a.y)*(c.x-a.x)});
	if (!normal) return; mesh.faces.push_back(face);
	for (auto v : vertices) { v.normal = *normal; mesh.indices.push_back(uint32_t(mesh.vertices.size())); mesh.vertices.push_back(v); }
}
}
Backend::Result<WaterAppearance> ReadWaterAppearance(std::string_view bytes)
{
	try {
		Require(bytes.size() <= 65536); const auto json = nlohmann::json::parse(bytes);
		Require(json.is_object() && json.size() == 12 && json.at("schema_version") == 1 && json.at("kind") == "m1-water-volume" &&
			json.at("tile_size") == 1 && json.at("height_step") == World3D::Coordinate::HEIGHT_SCALE && json.at("voxel_size") == .125 && json.at("depth") == .25);
		const auto colour = [&](const char *key) {
			const auto &v = json.at(key); Require(v.is_array() && v.size() == 4);
			for (const auto &c : v) Require(c.is_number_integer() && c >= 0 && c <= 255);
			Require(v[3] == 255); return v.get<WaterAppearance::Colour>();
		};
		WaterAppearance out; out.sea = colour("sea"); out.river = colour("river"); out.shallow = colour("shallow");
		out.side = colour("side"); out.bank = colour("bank"); out.bed = colour("bed"); return out;
	} catch (const std::exception &e) { return Backend::Error(Backend::ErrorCategory::InvalidData, e.what()); }
}
std::optional<TerrainMesh> BuildVoxelWater(const LandscapeChunkInput &input, const WaterAppearance &art)
{
	std::map<std::pair<uint32_t, uint32_t>, Tile> positions;
	for (const auto &[position,record] : BuildWaterSurfaceInputs(input.Terrain(),input.Structures())) {const auto &t=record.tile;if(WaterBearing(t) && !Supported(t,record.lock))return {};positions.emplace(position,t);}
	const auto bounds = BuildChunkBounds(input.Key(),input.Width(),input.Height()); if (!bounds) return {};
	struct Edge { Vec3 a, b; const Tile *tile; size_t count; };
	std::map<std::pair<Point, Point>, Edge> edges; TerrainMesh out;
	const auto triangle = [&](const Tile &t, Vec3 a, Vec3 b, Vec3 c, bool wall, const WaterAppearance::Colour &colour) {
		std::array<TerrainVertex, 3> vertices; size_t i = 0;
		for (const auto p : {a,b,c}) { auto &v = vertices[i++]; v.position = p; v.uv = {p.x,p.z}; v.tint = Linear(colour); }
		Emit(out, {t.key,t.x,t.y,wall}, vertices);
	};
	const auto surface = [&](const Tile &t, std::array<Vec3,3> p) {
		for (auto &v : p) v.y = WaterHeight(t,v);
		triangle(t,p[0],p[1],p[2],false,t.coast?art.shallow:t.water==Snapshot::WaterClass::River?art.river:art.sea);
		auto bed = p; for (auto &v : bed) v.y -= art.depth; triangle(t,bed[0],bed[2],bed[1],true,art.bed);
		for (size_t c = 0; c < 3; ++c) {
			const auto a = p[c], b = p[(c+1)%3]; Point aa{a.x,a.y,a.z}, bb{b.x,b.y,b.z}; if (bb < aa) std::swap(aa,bb);
			const auto [at, added] = edges.emplace(std::pair{aa,bb}, Edge{a,b,&t,0}); ++at->second.count; (void)added;
		}
	};
	for (const auto &[position,t] : positions) if (WaterBearing(t) && bounds->core.Contains(t.x,t.y)) {
		if (t.coast) {
			const auto ground = BuildTerrain({&t,1},input.Key(),input.Width(),input.Height()); if (!ground) return {};
			for (size_t f = 0; f < ground->faces.size(); ++f) {
				std::array<Vec3,3> p; for (size_t c = 0; c < 3; ++c) p[c] = ground->vertices[ground->indices[f*3+c]].position;
				if (std::all_of(p.begin(),p.end(),[&](Vec3 v) { return v.y == t.base_height*World3D::Coordinate::HEIGHT_SCALE; })) surface(t,p);
			}
		} else {
			std::array<Vec3,4> p; for (uint8_t c = 0; c < 4; ++c) p[c] = WorldTransform::TileCorner(t.x,t.y,t.base_height,t.slope,c);
			surface(t,{p[0],p[2],p[1]}); surface(t,{p[0],p[3],p[2]});
		}
	}
	for (const auto &[key, edge] : edges) if (edge.count == 1) {
		const auto &t = *edge.tile; int64_t x = t.x, y = t.y; bool axis = true, bank = true;
		if (edge.a.x == edge.b.x && edge.a.x == t.x) --x;
		else if (edge.a.x == edge.b.x && edge.a.x == t.x+1) ++x;
		else if (edge.a.z == edge.b.z && edge.a.z == t.y) --y;
		else if (edge.a.z == edge.b.z && edge.a.z == t.y+1) ++y;
		else axis = false;
		if (axis) {
			bank = false;
			if (!IsVoidNeighbor(x,y,input.Width(),input.Height())) {
				const auto at = positions.find({uint32_t(x),uint32_t(y)}); if (at == positions.end()) return {};
				const auto &neighbor = at->second;
				if (WaterBearing(neighbor) && WetCorner(neighbor,edge.a) && WetCorner(neighbor,edge.b)) continue;
				bank = neighbor.tile_class != Snapshot::TileClass::Void && (!WaterBearing(neighbor) || neighbor.coast);
			}
		}
		auto a = edge.a, b = edge.b; a.y -= art.depth; b.y -= art.depth;
		triangle(t,edge.a,a,b,true,bank?art.bank:art.side); triangle(t,edge.a,b,edge.b,true,bank?art.bank:art.side);
	}
	return out;
}
std::optional<TerrainMesh> MaskWetTerrain(const LandscapeChunkInput &input, const TerrainMesh &source)
{
	if (source.faces.size() * 3 != source.indices.size()) return {};
	const auto normalized=BuildWaterSurfaceInputs(input.Terrain(),input.Structures());
	std::map<RenderObjectKey, const Landscape::WaterSurfaceInput *> tiles;for(const auto &[position,t]:normalized)tiles.emplace(t.tile.key,&t);
	TerrainMesh out;
	for (size_t f = 0; f < source.faces.size(); ++f) {
		const auto at = tiles.find(source.faces[f].owner); if (at == tiles.end()) return {};
		const auto &t=at->second->tile; std::array<TerrainVertex, 3> vertices;
		for (size_t c = 0; c < 3; ++c) { const auto index = source.indices[f*3+c]; if (index >= source.vertices.size() || !IsFinite(source.vertices[index].position)) return {}; vertices[c] = source.vertices[index]; }
		if (WaterBearing(t)) {
			if (!Supported(t,at->second->lock)) return {};
			if (!source.faces[f].wall && (!t.coast || std::all_of(vertices.begin(),vertices.end(),[&](const auto &v) { return v.position.y == t.base_height*World3D::Coordinate::HEIGHT_SCALE; }))) continue;
			if (source.faces[f].wall) {
				const auto normal = UnpackTerrainNormal(vertices[0].normal); if (!normal) return {};
				bool wet_side = !t.coast;
				if (t.coast && normal->y == 0) {
					const uint8_t edge = normal->x > .5f ? 0 : normal->z > .5f ? 1 : normal->x < -.5f ? 2 : 3;
					auto a = WorldTransform::TileCorner(t.x,t.y,t.base_height,0,edge), b = WorldTransform::TileCorner(t.x,t.y,t.base_height,0,(edge+1)&3);
					wet_side = WetCorner(t,a) && WetCorner(t,b);
				}
				if (wet_side && normal->y == 0) for (auto &v : vertices) {
					const float bed = WaterHeight(t,v.position)-.25f;
					if (v.material & (1u<<30)) { if (v.position.y == 0) v.position.y = bed; }
					else v.position.y = std::min(v.position.y,bed);
				}
			}
		}
		Emit(out,source.faces[f],vertices);
	}
	return out;
}
Scene::MaterialDescriptor VoxelWaterMaterial()
{
	Scene::MaterialDescriptor out; out.roughness = .25f; out.cast_shadows = out.receive_shadows = false; return out;
}
}
