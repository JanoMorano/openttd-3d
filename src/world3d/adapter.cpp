/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file adapter.cpp Read-only boundary between OpenTTD map state and World3D. */

#include "../stdafx.h"
#include "adapter.h"

#include "../bridge_map.h"
#include "../clear_map.h"
#include "../house.h"
#include "../industry.h"
#include "../industry_map.h"
#include "../landscape.h"
#include "../map_func.h"
#include "../object_base.h"
#include "../object_map.h"
#include "../rail_map.h"
#include "../road_map.h"
#include "../station_map.h"
#include "../tile_map.h"
#include "../town.h"
#include "../town_map.h"
#include "../tree_map.h"
#include "../tunnelbridge_map.h"
#include "../vehicle_base.h"
#include "../water_map.h"

#include "coordinate.h"

#include "../safeguards.h"

namespace World3D {

uint32_t OpenTTDMapAdapter::Width() const { return Map::SizeX(); }
uint32_t OpenTTDMapAdapter::Height() const { return Map::SizeY(); }

TileSample OpenTTDMapAdapter::Read(uint32_t x, uint32_t y) const
{
	TileSample result{x, y};
	if (x >= Map::SizeX() || y >= Map::SizeY()) return result;

	const TileIndex tile = TileXY(x, y);
	auto [slope, height] = GetTileSlopeZ(tile);
	result.base_height = static_cast<uint8_t>(height);
	result.slope = static_cast<uint8_t>(slope);
	auto [surface_slope, surface_height] = GetFoundationSlope(tile);
	/* Like in the original picture, a dock stands on piles over the natural shore. */
	if (IsDockTile(tile)) {
		surface_slope = slope;
		surface_height = height;
	}
	result.surface_base_height = static_cast<uint8_t>(surface_height);
	result.surface_slope = static_cast<uint8_t>(surface_slope);
	result.has_foundation = surface_height != height || surface_slope != slope;
	result.coast = IsCoastTile(tile);

	if (IsBridgeAbove(tile)) {
		const TileIndex ramp = GetNorthernBridgeEnd(tile);
		result.has_bridge = true;
		result.bridge_axis = to_underlying(GetBridgeAxis(tile));
		result.bridge_height = static_cast<uint8_t>(GetBridgeHeight(ramp));
		result.bridge_transport = to_underlying(GetTunnelBridgeTransportType(ramp));
	}

	switch (GetTileType(tile)) {
		case TileType::Clear:
			if (GetClearGround(tile) == ClearGround::Fields) {
				result.field_type = static_cast<uint8_t>(GetFieldType(tile) + 1);
				for (DiagDirection direction : {DiagDirection::NE, DiagDirection::SE, DiagDirection::SW, DiagDirection::NW}) {
					if (GetFence(tile, direction) != 0) SetBit(result.fence_edges, to_underlying(direction));
				}
			}
			result.kind = TileKind::Clear;
			break;
		case TileType::Trees:
			result.kind = TileKind::Clear;
			result.tree_count = static_cast<uint8_t>(GetTreeCount(tile));
			break;
		case TileType::Water:
			result.kind = TileKind::Water;
			break;
		case TileType::Road:
			result.kind = TileKind::Road;
			if (IsNormalRoad(tile)) {
				result.road_bits = GetAllRoadBits(tile).base();
			} else if (IsLevelCrossing(tile)) {
				result.road_bits = GetCrossingRoadBits(tile).base();
				result.rail_bits = TrackBits{GetCrossingRailTrack(tile)}.base();
				result.crossing = true;
				result.crossing_barred = IsCrossingBarred(tile);
			} else if (IsRoadDepot(tile)) {
				result.structure = StructureKind::RoadDepot;
				result.orientation = to_underlying(GetRoadDepotDirection(tile));
			}
			break;
		case TileType::Railway:
			result.kind = TileKind::Railway;
			if (IsPlainRailTile(tile)) {
				result.rail_bits = GetTrackBits(tile).base();
				if (HasSignals(tile)) {
					result.signal_bits = static_cast<uint8_t>(GetPresentSignals(tile));
					result.signal_states = static_cast<uint8_t>(GetSignalStates(tile));
				}
			} else if (IsRailDepot(tile)) {
				result.structure = StructureKind::RailDepot;
				result.orientation = to_underlying(GetRailDepotDirection(tile));
			}
			break;
		case TileType::Station:
			result.logical_id = GetStationIndex(tile).base();
			result.type_id = to_underlying(GetStationType(tile));
			result.orientation = static_cast<uint8_t>(GetStationGfx(tile));
			result.structure = IsAirport(tile) ? StructureKind::Airport : StructureKind::Station;
			if (IsRailStation(tile)) {
				result.kind = TileKind::Railway;
				result.rail_bits = TrackBits{AxisToTrack(GetRailStationAxis(tile))}.base();
			}
			break;
		case TileType::House: {
			HouseID house = GetHouseType(tile);
			const TileIndex anchor = tile + GetHouseNorthPart(house);
			result.logical_id = anchor.base();
			result.type_id = house;
			result.construction_state = GetHouseBuildingStage(tile);
			if (tile == anchor) {
				const BuildingFlags flags = HouseSpec::Get(house)->building_flags;
				result.structure = StructureKind::House;
				result.orientation = static_cast<uint8_t>(TileHash2Bit(TileX(tile) * TILE_SIZE, TileY(tile) * TILE_SIZE)); // Native house draw variant, not rotation.
				result.footprint_x = flags.Any(BUILDING_2_TILES_X) ? 2 : 1;
				result.footprint_y = flags.Any(BUILDING_2_TILES_Y) ? 2 : 1;
			}
			break;
		}
		case TileType::Industry:
			result.structure = StructureKind::Industry;
			result.logical_id = GetIndustryIndex(tile).base();
			result.type_id = GetIndustryType(tile);
			result.construction_state = GetIndustryConstructionStage(tile);
			result.industry_gfx = GetIndustryGfx(tile);
			result.animation_frame = GetAnimationFrame(tile);
			result.random_colour = to_underlying(Industry::GetByTile(tile)->random_colour);
			break;
		case TileType::Object: {
			result.logical_id = GetObjectIndex(tile).base();
			const Object *object = Object::GetIfValid(GetObjectIndex(tile));
			if (object != nullptr && tile == object->location.tile) {
				result.structure = StructureKind::Object;
				result.type_id = object->type;
				result.orientation = object->view;
				result.owner = GetTileOwner(tile).base();
				result.animation_frame = GetAnimationFrame(tile);
				result.footprint_x = static_cast<uint8_t>(object->location.w);
				result.footprint_y = static_cast<uint8_t>(object->location.h);
			}
			break;
		}
		case TileType::TunnelBridge:
			result.orientation = to_underlying(GetTunnelBridgeDirection(tile));
			if (GetTunnelBridgeTransportType(tile) == TransportType::Road) {
				result.kind = TileKind::Road;
				result.road_bits = AxisToRoadBits(DiagDirToAxis(GetTunnelBridgeDirection(tile))).base();
			} else if (GetTunnelBridgeTransportType(tile) == TransportType::Rail) {
				result.kind = TileKind::Railway;
				result.rail_bits = TrackBits{DiagDirToDiagTrack(GetTunnelBridgeDirection(tile))}.base();
			}
			if (IsTunnel(tile)) {
				result.structure = StructureKind::TunnelPortal;
			} else {
				result.has_bridge = true;
				result.bridge_ramp = true;
				result.bridge_axis = to_underlying(DiagDirToAxis(GetTunnelBridgeDirection(tile)));
				result.bridge_height = static_cast<uint8_t>(GetBridgeHeight(tile));
				result.bridge_transport = to_underlying(GetTunnelBridgeTransportType(tile));
			}
			break;
		default:
			result.kind = TileKind::Other;
			break;
	}

	return result;
}

std::vector<MovingObjectSample> OpenTTDMapAdapter::ReadMovingObjects() const
{
	std::vector<MovingObjectSample> result;
	result.reserve(Vehicle::GetNumItems());
	for (const Vehicle *vehicle : Vehicle::Iterate()) {
		result.push_back({vehicle->index.base(), Coordinate::WorldPosition(vehicle->x_pos, vehicle->y_pos, vehicle->z_pos), to_underlying(vehicle->direction)});
	}
	return result;
}

} // namespace World3D
