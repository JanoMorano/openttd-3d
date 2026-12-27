/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it under the GNU General
 * Public License, version 2. See https://www.gnu.org/licenses/old-licenses/gpl-2.0.
 */

/** @file conversion.h Explicit source-byte classifications without simulation/backend types. */

#ifndef WORLD3D_SNAPSHOT_CONVERSION_H
#define WORLD3D_SNAPSHOT_CONVERSION_H

#include "schema.h"

namespace World3D::Snapshot {

/** Source TileType, not the reduced prototype TileKind. */
constexpr TileClass FromTileType(uint8_t value)
{
	switch (value) {
		case 0: return TileClass::Clear;
		case 1: return TileClass::Railway;
		case 2: return TileClass::Road;
		case 3: return TileClass::House;
		case 4: return TileClass::Trees;
		case 5: return TileClass::Station;
		case 6: return TileClass::Water;
		case 7: return TileClass::Void;
		case 8: return TileClass::Industry;
		case 9: return TileClass::TunnelBridge;
		case 10: return TileClass::Object;
		default: return TileClass::Unknown;
	}
}

constexpr GroundClass FromClearGround(uint8_t value)
{
	switch (value) {
		case 0: return GroundClass::Grass;
		case 1: return GroundClass::Rough;
		case 2: return GroundClass::Rocks;
		case 3: return GroundClass::Fields;
		case 5: return GroundClass::Desert; // Source code4 is reserved,neutral Desert is4.
		default: return GroundClass::Unknown;
	}
}

constexpr TreeGroundClass FromTreeGround(uint8_t value)
{
	switch (value) {
		case 0: return TreeGroundClass::Grass;
		case 1: return TreeGroundClass::Rough;
		case 2: return TreeGroundClass::SnowOrDesert;
		case 3: return TreeGroundClass::Shore;
		case 4: return TreeGroundClass::RoughSnow;
		default: return TreeGroundClass::Unknown;
	}
}

constexpr WaterClass FromWaterClass(uint8_t value)
{
	switch (value) {
		case 0: return WaterClass::Sea;
		case 1: return WaterClass::Canal;
		case 2: return WaterClass::River;
		default: return WaterClass::Unknown;
	}
}

/** Source is the existing World3D::StructureKind classification,not a tile enum. */
constexpr StructureClass FromStructureKind(uint8_t value)
{
	switch (value) {
		case 0: return StructureClass::None;
		case 1: return StructureClass::Station;
		case 2: return StructureClass::Airport;
		case 3: return StructureClass::House;
		case 4: return StructureClass::Industry;
		case 5: return StructureClass::Object;
		case 6: return StructureClass::RailDepot;
		case 7: return StructureClass::RoadDepot;
		case 8: return StructureClass::TunnelPortal;
		default: return StructureClass::Unknown;
	}
}

constexpr VehicleClass FromVehicleType(uint8_t value)
{
	switch (value) {
		case 0: return VehicleClass::Train;
		case 1: return VehicleClass::Road;
		case 2: return VehicleClass::Ship;
		case 3: return VehicleClass::Aircraft;
		case 5: return VehicleClass::Disaster; // Source4 belongs to the separate effect domain.
		default: return VehicleClass::Unknown;
	}
}

constexpr Facing FromDirection(uint8_t value)
{
	switch (value) {
		case 0: return Facing::N;
		case 1: return Facing::NE;
		case 2: return Facing::E;
		case 3: return Facing::SE;
		case 4: return Facing::S;
		case 5: return Facing::SW;
		case 6: return Facing::W;
		case 7: return Facing::NW;
		default: return Facing::Unknown;
	}
}

constexpr EffectClass FromEffectType(uint8_t value)
{
	switch (value) {
		case 0: return EffectClass::ChimneySmoke;
		case 1: return EffectClass::SteamSmoke;
		case 2: return EffectClass::DieselSmoke;
		case 3: return EffectClass::ElectricSpark;
		case 4: return EffectClass::CrashSmoke;
		case 5: return EffectClass::ExplosionLarge;
		case 6: return EffectClass::BreakdownSmoke;
		case 7: return EffectClass::ExplosionSmall;
		case 8: return EffectClass::Bulldozer;
		case 9: return EffectClass::Bubble;
		case 10: return EffectClass::BreakdownSmokeAircraft;
		case 11: return EffectClass::CopperMineSmoke;
		default: return EffectClass::Unknown;
	}
}

} // namespace World3D::Snapshot

#endif /* WORLD3D_SNAPSHOT_CONVERSION_H */
