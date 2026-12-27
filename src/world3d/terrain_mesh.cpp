/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file terrain_mesh.cpp Terrain mesh generation independent of OpenGL. */

#include "../stdafx.h"
#include "terrain_mesh.h"

#include "coordinate.h"

#include "../safeguards.h"

namespace World3D {

static Vec3 TileColour(TileKind kind)
{
	switch (kind) {
		case TileKind::Clear: return {0.22f, 0.58f, 0.20f};
		case TileKind::Water: return {0.10f, 0.35f, 0.78f};
		case TileKind::Road:
		case TileKind::Railway: return {0.22f, 0.52f, 0.18f};
		case TileKind::Other: return {0.85f, 0.12f, 0.72f};
	}
	NOT_REACHED();
}

static void AddTriangle(Mesh &mesh, Vec3 a, Vec3 b, Vec3 c, Vec3 colour)
{
	mesh.vertices.push_back({a, colour});
	mesh.vertices.push_back({b, colour});
	mesh.vertices.push_back({c, colour});
}

static void AddQuad(Mesh &mesh, Vec3 a, Vec3 b, Vec3 c, Vec3 d, Vec3 colour)
{
	AddTriangle(mesh, a, b, c, colour);
	AddTriangle(mesh, a, c, d, colour);
}

static void AddBox(Mesh &mesh, Vec3 minimum, Vec3 maximum, Vec3 colour)
{
	const Vec3 nwl{minimum.x, minimum.y, minimum.z};
	const Vec3 nel{maximum.x, minimum.y, minimum.z};
	const Vec3 sel{maximum.x, minimum.y, maximum.z};
	const Vec3 swl{minimum.x, minimum.y, maximum.z};
	const Vec3 nwh{minimum.x, maximum.y, minimum.z};
	const Vec3 neh{maximum.x, maximum.y, minimum.z};
	const Vec3 seh{maximum.x, maximum.y, maximum.z};
	const Vec3 swh{minimum.x, maximum.y, maximum.z};
	AddQuad(mesh, nwh, swh, seh, neh, colour);
	AddQuad(mesh, nwl, nel, sel, swl, colour);
	AddQuad(mesh, nwl, nwh, neh, nel, colour);
	AddQuad(mesh, nel, neh, seh, sel, colour);
	AddQuad(mesh, sel, seh, swh, swl, colour);
	AddQuad(mesh, swl, swh, nwh, nwl, colour);
}

static Vec3 AtHeight(Vec3 position, float height)
{
	position.y = height;
	return position;
}

static float SurfaceHeight(const TileSample &tile, float x, float z)
{
	if (tile.bridge_ramp) {
		const float deck = tile.bridge_height * Coordinate::HEIGHT_SCALE;
		const float terrain = (tile.has_foundation ? tile.surface_base_height : tile.base_height) * Coordinate::HEIGHT_SCALE;
		if (tile.bridge_axis == 0) {
			return (tile.orientation == 0 ? deck * (1.0f - x) + terrain * x : terrain * (1.0f - x) + deck * x) + 0.025f;
		}
		return (tile.orientation == 3 ? deck * (1.0f - z) + terrain * z : terrain * (1.0f - z) + deck * z) + 0.025f;
	}
	const uint8_t base_height = tile.has_foundation ? tile.surface_base_height : tile.base_height;
	const uint8_t slope = tile.has_foundation ? tile.surface_slope : tile.slope;
	const float north = Coordinate::TileCorner(tile.x, tile.y, base_height, slope, 3).y;
	const float east = Coordinate::TileCorner(tile.x, tile.y, base_height, slope, 2).y;
	const float west = Coordinate::TileCorner(tile.x, tile.y, base_height, slope, 0).y;
	const float south = Coordinate::TileCorner(tile.x, tile.y, base_height, slope, 1).y;
	return north * (1.0f - x) * (1.0f - z) + west * x * (1.0f - z) + east * (1.0f - x) * z + south * x * z + 0.025f;
}

static Vec3 SurfacePosition(const TileSample &tile, float x, float z)
{
	return {tile.x + x, SurfaceHeight(tile, x, z), tile.y + z};
}

static void AddStrip(Mesh &mesh, const TileSample &tile, float ax, float az, float bx, float bz, float width, Vec3 colour)
{
	const float dx = bx - ax;
	const float dz = bz - az;
	const float length = std::hypot(dx, dz);
	const float px = -dz / length * width;
	const float pz = dx / length * width;
	const Vec3 a1 = SurfacePosition(tile, ax + px, az + pz);
	const Vec3 a2 = SurfacePosition(tile, ax - px, az - pz);
	const Vec3 b1 = SurfacePosition(tile, bx + px, bz + pz);
	const Vec3 b2 = SurfacePosition(tile, bx - px, bz - pz);
	AddTriangle(mesh, a1, b1, a2, colour);
	AddTriangle(mesh, a2, b1, b2, colour);
}

Mesh BuildTileMesh(const TileSample &tile)
{
	Mesh mesh;
	mesh.vertices.reserve(12);
	const uint8_t surface_base = tile.has_foundation ? tile.surface_base_height : tile.base_height;
	const uint8_t surface_slope = tile.has_foundation ? tile.surface_slope : tile.slope;
	const Vec3 west = Coordinate::TileCorner(tile.x, tile.y, surface_base, surface_slope, 0);
	const Vec3 south = Coordinate::TileCorner(tile.x, tile.y, surface_base, surface_slope, 1);
	const Vec3 east = Coordinate::TileCorner(tile.x, tile.y, surface_base, surface_slope, 2);
	const Vec3 north = Coordinate::TileCorner(tile.x, tile.y, surface_base, surface_slope, 3);
	const float centre_height = (west.y + south.y + east.y + north.y) / (4.0f * Coordinate::HEIGHT_SCALE);
	const Vec3 centre = Coordinate::TileCentre(tile.x, tile.y, centre_height);
	const Vec3 colour = TileColour(tile.kind);

	if ((surface_slope & 0x20) != 0) {
		const std::array<Vec3, 4> corners = {west, south, east, north};
		const uint8_t half = (surface_slope >> 6) & 3;
		const uint8_t previous = (half + 3) & 3;
		const uint8_t next = (half + 1) & 3;
		const uint8_t opposite = (half + 2) & 3;
		const uint8_t base_slope = surface_slope & 0x1F;
		const float maximum = (surface_base + ((base_slope & 0x10) != 0 ? 2 : (base_slope != 0 ? 1 : 0))) * Coordinate::HEIGHT_SCALE;
		const Vec3 high_previous = AtHeight(corners[previous], maximum);
		const Vec3 high_next = AtHeight(corners[next], maximum);

		AddTriangle(mesh, AtHeight(corners[half], maximum), high_previous, high_next, colour);
		AddTriangle(mesh, corners[opposite], corners[next], corners[previous], colour);
		/* Close the non-continuous diagonal between the two half tiles. */
		AddTriangle(mesh, corners[previous], high_previous, high_next, colour);
		AddTriangle(mesh, corners[previous], high_next, corners[next], colour);
	} else {
		/* A centre fan represents saddle and steep slopes without a chunk-dependent diagonal. */
		AddTriangle(mesh, north, centre, west, colour);
		AddTriangle(mesh, west, centre, south, colour);
		AddTriangle(mesh, south, centre, east, colour);
		AddTriangle(mesh, east, centre, north, colour);
	}

	if (tile.has_foundation) {
		const std::array<Vec3, 4> raw = {
			Coordinate::TileCorner(tile.x, tile.y, tile.base_height, tile.slope, 0),
			Coordinate::TileCorner(tile.x, tile.y, tile.base_height, tile.slope, 1),
			Coordinate::TileCorner(tile.x, tile.y, tile.base_height, tile.slope, 2),
			Coordinate::TileCorner(tile.x, tile.y, tile.base_height, tile.slope, 3),
		};
		const std::array<Vec3, 4> raised = {west, south, east, north};
		for (size_t edge = 0; edge < raw.size(); ++edge) {
			const size_t next = (edge + 1) % raw.size();
			if (raw[edge].y == raised[edge].y && raw[next].y == raised[next].y) continue;
			AddQuad(mesh, raw[edge], raw[next], raised[next], raised[edge], {0.46f, 0.38f, 0.25f});
		}
	}

	if (tile.kind == TileKind::Road) {
		static constexpr std::array<std::pair<float, float>, 4> edges = {{{0.5f, 0.0f}, {0.0f, 0.5f}, {0.5f, 1.0f}, {1.0f, 0.5f}}};
		for (uint8_t bit = 0; bit < edges.size(); ++bit) {
			if ((tile.road_bits & (1U << bit)) == 0) continue;
			AddStrip(mesh, tile, 0.5f, 0.5f, edges[bit].first, edges[bit].second, 0.11f, {0.34f, 0.34f, 0.34f});
		}
	}
	if (tile.kind == TileKind::Railway) {
		static constexpr std::array<std::array<float, 4>, 6> tracks = {{
			{0.0f, 0.0f, 1.0f, 1.0f}, {1.0f, 0.0f, 0.0f, 1.0f},
			{0.0f, 0.25f, 1.0f, 0.25f}, {0.0f, 0.75f, 1.0f, 0.75f},
			{0.25f, 0.0f, 0.25f, 1.0f}, {0.75f, 0.0f, 0.75f, 1.0f},
		}};
		for (uint8_t bit = 0; bit < tracks.size(); ++bit) {
			if ((tile.rail_bits & (1U << bit)) == 0) continue;
			const auto &track = tracks[bit];
			AddStrip(mesh, tile, track[0], track[1], track[2], track[3], 0.035f, {0.20f, 0.12f, 0.06f});
		}
	}

	const float ground = SurfaceHeight(tile, 0.5f, 0.5f);
	if (tile.has_bridge) {
		const float deck = tile.bridge_height * Coordinate::HEIGHT_SCALE;
		const Vec3 bridge_colour = tile.bridge_transport == 0 ? Vec3{0.24f, 0.18f, 0.12f} : Vec3{0.38f, 0.38f, 0.40f};
		if (tile.bridge_ramp && tile.bridge_axis == 0) {
			const bool into_low_x = tile.orientation == 0;
			const float west_height = into_low_x ? deck : ground;
			const float east_height = into_low_x ? ground : deck;
			AddQuad(mesh, {tile.x + 0.02f, west_height, tile.y + 0.35f}, {tile.x + 0.98f, east_height, tile.y + 0.35f}, {tile.x + 0.98f, east_height, tile.y + 0.65f}, {tile.x + 0.02f, west_height, tile.y + 0.65f}, bridge_colour);
		} else if (tile.bridge_ramp) {
			const bool into_low_z = tile.orientation == 3;
			const float north_height = into_low_z ? deck : ground;
			const float south_height = into_low_z ? ground : deck;
			AddQuad(mesh, {tile.x + 0.35f, north_height, tile.y + 0.02f}, {tile.x + 0.35f, south_height, tile.y + 0.98f}, {tile.x + 0.65f, south_height, tile.y + 0.98f}, {tile.x + 0.65f, north_height, tile.y + 0.02f}, bridge_colour);
		} else if (tile.bridge_axis == 0) {
			AddBox(mesh, {static_cast<float>(tile.x), deck, tile.y + 0.35f}, {tile.x + 1.0f, deck + 0.10f, tile.y + 0.65f}, bridge_colour);
		} else {
			AddBox(mesh, {tile.x + 0.35f, deck, static_cast<float>(tile.y)}, {tile.x + 0.65f, deck + 0.10f, tile.y + 1.0f}, bridge_colour);
		}
		if (!tile.bridge_ramp && deck > ground + 0.15f) AddBox(mesh, {tile.x + 0.44f, ground, tile.y + 0.44f}, {tile.x + 0.56f, deck, tile.y + 0.56f}, {0.42f, 0.42f, 0.44f});
	}

	if (tile.structure != StructureKind::None) {
		Vec3 colour{0.66f, 0.48f, 0.30f};
		float height = 0.55f;
		switch (tile.structure) {
			case StructureKind::Station: colour = {0.28f, 0.42f, 0.72f}; height = 0.25f; break;
			case StructureKind::Airport: colour = {0.30f, 0.32f, 0.36f}; height = 0.16f; break;
			case StructureKind::House: colour = {0.72f, 0.40f, 0.28f}; height = 0.35f + 0.12f * tile.construction_state; break;
			case StructureKind::Industry: colour = {0.52f, 0.44f, 0.32f}; height = 0.30f + 0.10f * tile.construction_state; break;
			case StructureKind::Object: colour = {0.56f, 0.34f, 0.62f}; break;
			case StructureKind::RailDepot: colour = {0.42f, 0.30f, 0.20f}; height = 0.38f; break;
			case StructureKind::RoadDepot: colour = {0.46f, 0.46f, 0.48f}; height = 0.38f; break;
			case StructureKind::TunnelPortal: colour = {0.34f, 0.30f, 0.28f}; height = 0.42f; break;
			case StructureKind::None: break;
		}
		const float type_tint = (tile.type_id % 5) * 0.025f;
		colour.x = std::min(colour.x + type_tint, 1.0f);
		if (tile.structure == StructureKind::TunnelPortal) {
			const bool along_x = tile.orientation == 0 || tile.orientation == 2;
			if (along_x) {
				AddBox(mesh, {tile.x + 0.12f, ground, tile.y + 0.12f}, {tile.x + 0.88f, ground + height, tile.y + 0.28f}, colour);
				AddBox(mesh, {tile.x + 0.12f, ground, tile.y + 0.72f}, {tile.x + 0.88f, ground + height, tile.y + 0.88f}, colour);
			} else {
				AddBox(mesh, {tile.x + 0.12f, ground, tile.y + 0.12f}, {tile.x + 0.28f, ground + height, tile.y + 0.88f}, colour);
				AddBox(mesh, {tile.x + 0.72f, ground, tile.y + 0.12f}, {tile.x + 0.88f, ground + height, tile.y + 0.88f}, colour);
			}
			AddBox(mesh, {tile.x + 0.12f, ground + height, tile.y + 0.12f}, {tile.x + 0.88f, ground + height + 0.12f, tile.y + 0.88f}, colour);
		} else {
			float min_x = tile.x + 0.08f;
			float max_x = tile.x + tile.footprint_x - 0.08f;
			float min_z = tile.y + 0.08f;
			float max_z = tile.y + tile.footprint_y - 0.08f;
			if (tile.structure == StructureKind::Station && (tile.orientation & 1) != 0) {
				min_x += 0.08f;
				max_x -= 0.08f;
			} else if (tile.structure == StructureKind::Station) {
				min_z += 0.08f;
				max_z -= 0.08f;
			}
			AddBox(mesh, {min_x, ground, min_z}, {max_x, ground + height, max_z}, colour);
			if (tile.structure == StructureKind::Airport) {
				if ((tile.orientation & 1) == 0) {
					AddBox(mesh, {tile.x + 0.06f, ground + height, tile.y + 0.44f}, {tile.x + 0.94f, ground + height + 0.02f, tile.y + 0.56f}, {0.86f, 0.86f, 0.80f});
				} else {
					AddBox(mesh, {tile.x + 0.44f, ground + height, tile.y + 0.06f}, {tile.x + 0.56f, ground + height + 0.02f, tile.y + 0.94f}, {0.86f, 0.86f, 0.80f});
				}
			}
		}
	}

	for (uint8_t signal = 0; signal < 4; ++signal) {
		if ((tile.signal_bits & (1U << signal)) == 0) continue;
		const float offset = 0.18f + signal * 0.20f;
		const Vec3 colour = (tile.signal_states & (1U << signal)) != 0 ? Vec3{0.12f, 0.82f, 0.18f} : Vec3{0.86f, 0.12f, 0.10f};
		AddBox(mesh, {tile.x + offset, ground, tile.y + 0.12f}, {tile.x + offset + 0.05f, ground + 0.30f, tile.y + 0.17f}, colour);
	}
	if (tile.crossing) {
		const Vec3 colour = tile.crossing_barred ? Vec3{0.88f, 0.10f, 0.08f} : Vec3{0.92f, 0.82f, 0.18f};
		const float bar_height = tile.crossing_barred ? ground + 0.10f : ground + 0.28f;
		AddBox(mesh, {tile.x + 0.12f, bar_height, tile.y + 0.18f}, {tile.x + 0.88f, bar_height + 0.04f, tile.y + 0.23f}, colour);
	}
	return mesh;
}

std::vector<Instance> BuildTileInstances(const TileSample &tile)
{
	std::vector<Instance> instances;
	const float ground = SurfaceHeight(tile, 0.5f, 0.5f);
	for (uint8_t tree = 0; tree < tile.tree_count; ++tree) {
		const float x = 0.22f + 0.28f * (tree & 1);
		const float z = 0.22f + 0.28f * ((tree >> 1) & 1);
		instances.push_back({{tile.x + x, ground + 0.18f, tile.y + z}, {0.12f, 0.36f, 0.12f}, {0.08f, 0.42f, 0.10f}});
	}
	if (tile.field_type != 0) {
		for (uint8_t row = 0; row < 4; ++row) instances.push_back({{tile.x + 0.5f, ground + 0.025f, tile.y + 0.16f + row * 0.22f}, {0.88f, 0.05f, 0.05f}, {0.76f, 0.62f, 0.16f}});
	}
	for (uint8_t edge = 0; edge < 4; ++edge) {
		if ((tile.fence_edges & (1U << edge)) == 0) continue;
		const bool along_x = edge == 1 || edge == 3;
		const float x = edge == 0 ? 0.04f : edge == 2 ? 0.96f : 0.5f;
		const float z = edge == 1 ? 0.96f : edge == 3 ? 0.04f : 0.5f;
		instances.push_back({{tile.x + x, ground + 0.08f, tile.y + z}, along_x ? Vec3{0.92f, 0.16f, 0.04f} : Vec3{0.04f, 0.16f, 0.92f}, {0.48f, 0.30f, 0.12f}});
	}
	if (tile.coast) instances.push_back({{tile.x + 0.5f, ground + 0.015f, tile.y + 0.5f}, {0.90f, 0.03f, 0.90f}, {0.82f, 0.72f, 0.42f}});
	return instances;
}

} // namespace World3D
