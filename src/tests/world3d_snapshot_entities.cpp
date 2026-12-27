/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */
/** @file world3d_snapshot_entities.cpp Real vehicle/effect pools and exact owned lifetime contracts. */
#include "../world3d/snapshot/openttd_entity_events.h"
#include "../world3d/snapshot/content_hash.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../train.h"
#include "../roadveh.h"
#include "../ship.h"
#include "../aircraft.h"
#include "../disaster_vehicle.h"
#include "../effectvehicle_base.h"
#include "../effectvehicle_func.h"

using namespace World3D::Snapshot;
using World3D::RenderObjectCategory;
using World3D::RenderObjectKey;

struct EntityContractCleanup { ~EntityContractCleanup() { _vehicle_pool.CleanPool(); } };

template <typename Record>
static void CheckEntityRecords(const std::vector<Record> &actual, const std::vector<Record> &expected)
{
	REQUIRE(actual.size() == expected.size());
	for (const auto &want : expected) {
		CAPTURE(want.key.authoritative_id);
		const auto found = std::ranges::find(actual, want.key, &Record::key);
		REQUIRE(found != actual.end());
		CHECK(ContentFields(*found) == ContentFields(want));
	}
}

TEST_CASE("W07-018 all native entity classes preserve full values visibility and reused lifetimes")
{
	// Catches field loss, skipped hidden/depot parts, effect misclassification and reused-ID aliasing.
	REQUIRE(Vehicle::GetNumItems() == 0);
	EntityContractCleanup cleanup;
	Map::Allocate(64, 64);
	OpenTTDEntityEvents observer;
	REQUIRE(Vehicle::CanAllocateItem()); auto *engine = Vehicle::Create<Train>(); engine->SetFrontEngine(); engine->SetEngine();
	REQUIRE(Vehicle::CanAllocateItem()); auto *wagon = Vehicle::Create<Train>(); wagon->SetWagon();
	REQUIRE(Vehicle::CanAllocateItem()); auto *part = Vehicle::Create<Train>(); part->SetArticulatedPart(); part->track = Track::Depot;
	REQUIRE(Vehicle::CanAllocateItem()); auto *road = Vehicle::Create<RoadVehicle>(); road->SetFrontEngine(); road->state = RVSB_IN_DEPOT;
	REQUIRE(Vehicle::CanAllocateItem()); auto *ship = Vehicle::Create<Ship>(); ship->state = Track::Depot;
	REQUIRE(Vehicle::CanAllocateItem()); auto *air = Vehicle::Create<Aircraft>(); air->subtype = AIR_AIRCRAFT;
	REQUIRE(Vehicle::CanAllocateItem()); auto *disaster = Vehicle::Create<DisasterVehicle>(); disaster->subtype = ST_BIG_UFO;
	struct Fixture { Vehicle *native; VehicleClass kind; uint8_t subtype; Facing facing; uint8_t status; };
	const Fixture fixtures[] = {{engine, VehicleClass::Train, 9, Facing::NW, 130},
		{wagon, VehicleClass::Train, 4, Facing::W, 0}, {part, VehicleClass::Train, 2, Facing::S, 1},
		{road, VehicleClass::Road, 1, Facing::E, 3}, {ship, VehicleClass::Ship, 0, Facing::SE, 1},
		{air, VehicleClass::Aircraft, 2, Facing::N, 4}, {disaster, VehicleClass::Disaster, 9, Facing::NE, 32}};
	EntitySnapshot expected;
	for (const auto &f : fixtures) {
		f.native->x_pos = 16777217; f.native->y_pos = -2; f.native->z_pos = 32;
		f.native->engine_type = EngineID{23}; f.native->owner = Owner{4};
		f.native->direction = static_cast<Direction>(f.facing); f.native->vehstatus = VehStates{f.status};
		f.native->bounds = SpriteBounds({-1, -2, -3}, {4, 5, 6}, {});
		expected.vehicles.push_back({{RenderObjectCategory::Vehicle, f.native->index.base(), 1}, f.kind, f.subtype,
			{16777217, -2, 32}, f.facing, 23, 4, f.status});
	}
	CHECK(part->IsInDepot()); CHECK(road->IsInDepot()); CHECK(ship->IsInDepot());
	std::vector<EffectVehicle *> effects;
	for (uint8_t type = 0; type < 12; ++type) {
		REQUIRE(Vehicle::CanAllocateItem()); auto *effect = Vehicle::Create<EffectVehicle>(); effects.push_back(effect);
		effect->subtype = type; effect->x_pos = -128; effect->y_pos = 256; effect->z_pos = -1;
		effect->direction = Direction::SE; effect->animation_state = 513; effect->animation_substate = 7;
		effect->vehstatus = VehStates{static_cast<uint8_t>(type == 9 ? 1 : 0)};
		expected.effects.push_back({{RenderObjectCategory::Effect, effect->index.base(), 1}, static_cast<EffectClass>(type),
			{-128, 256, -1}, Facing::SE, 513, 7, static_cast<uint8_t>(type == 9 ? 1 : 0)});
	}
	const auto created = observer.CaptureAndDrain(); REQUIRE(created.size() == 19);
	for (const auto &e : created) { CHECK(e.kind == EntityEventKind::Created); CHECK(e.key.generation == 1); CHECK(e.current.has_value()); }
	OpenTTDWorldSource source(observer.CaptureContext(91));
	const auto captured = source.ReadEntities();
	CheckEntityRecords(captured.vehicles, expected.vehicles); CheckEntityRecords(captured.effects, expected.effects);
	uint32_t vehicle_classes = 0, effect_classes = 0;
	for (const auto &v : captured.vehicles) vehicle_classes |= 1U << static_cast<uint8_t>(v.kind);
	for (const auto &e : captured.effects) effect_classes |= 1U << static_cast<uint8_t>(e.kind);
	CHECK(vehicle_classes == 0x1f); CHECK(effect_classes == 0xfff);
	engine->x_pos = 0; effects[9]->animation_state = 0;
	const auto changed = observer.CaptureAndDrain(); REQUIRE(changed.size() == 2);
	CHECK(changed[0].kind == EntityEventKind::Changed); CHECK(changed[0].key == expected.vehicles[0].key);
	CHECK(changed[1].kind == EntityEventKind::Changed); CHECK(changed[1].key == expected.effects[9].key);
	CHECK(observer.CaptureAndDrain().empty());
	const auto current = source.ReadEntities(); CHECK(current.vehicles[0].position.x == 0); CHECK(current.effects[9].animation_state == 0);
	const auto old_key = expected.vehicles[0].key;
	_vehicle_pool.CleanPool();
	const auto deleted = observer.CaptureAndDrain(); REQUIRE(deleted.size() == 19);
	for (const auto &e : deleted) { CHECK(e.kind == EntityEventKind::Deleted); CHECK(e.previous.has_value()); CHECK_FALSE(e.current.has_value()); }
	CHECK(source.ReadEntities().vehicles.empty()); CHECK(source.ReadEntities().effects.empty());
	CheckEntityRecords(captured.vehicles, expected.vehicles); CheckEntityRecords(captured.effects, expected.effects);
	REQUIRE(Vehicle::CanAllocateItem()); auto *replacement = Vehicle::Create<Train>();
	CHECK(replacement->index.base() == old_key.authoritative_id);
	observer.CaptureAndDrain();
	const auto replacement_key = observer.Key(RenderObjectCategory::Vehicle, replacement->index.base());
	CHECK(replacement_key == RenderObjectKey{RenderObjectCategory::Vehicle, old_key.authoritative_id, 2});
	CHECK(replacement_key != old_key);
	const auto reused = OpenTTDWorldSource(observer.CaptureContext(92)).ReadEntities();
	REQUIRE(reused.vehicles.size() == 1); CHECK(reused.vehicles.front().key == replacement_key);
}
