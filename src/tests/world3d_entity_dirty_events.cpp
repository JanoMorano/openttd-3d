/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_entity_dirty_events.cpp Owned lifetime batches and real native pool fixtures. */

#include "../world3d/snapshot/entity_dirty_events.h"
#include "../world3d/snapshot/openttd_entity_events.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../train.h"
#include "../effectvehicle_base.h"
#include "../effectvehicle_func.h"
#include "../station_base.h"
#include "../town.h"
#include "../industry.h"
#include "../object_base.h"

using namespace World3D::Snapshot;
using World3D::RenderObjectCategory;
using World3D::RenderObjectKey;

TEST_CASE("W07-008 registrations distinguish six native categories and reused IDs")
{
	EntityDirtyEvents events;
	for (auto category : {RenderObjectCategory::Town, RenderObjectCategory::Station, RenderObjectCategory::Industry,
		RenderObjectCategory::Object, RenderObjectCategory::Vehicle, RenderObjectCategory::Effect}) {
		const auto first = events.Create(category, 0);
		CHECK(first == RenderObjectKey{category, 0, 1});
		events.Delete(category, 0);
		const auto second = events.Create(category, 0);
		CHECK(second == RenderObjectKey{category, 0, 2});
		CHECK(events.Key(category, 0) == second);
	}
	const auto batch = events.Drain();
	REQUIRE(batch.size() == 18);
	for (size_t i = 0; i < batch.size(); i += 3) {
		CHECK(batch[i].kind == EntityEventKind::Created);
		CHECK(batch[i + 1].kind == EntityEventKind::Deleted);
		CHECK(batch[i + 2].kind == EntityEventKind::Created);
		CHECK(batch[i].key.generation == 1);
		CHECK(batch[i + 1].key == batch[i].key);
		CHECK(batch[i + 2].key.generation == 2);
	}
	CHECK(events.Drain().empty());
	CHECK_FALSE(events.Key(RenderObjectCategory::Vehicle, 9).IsValid());
}

TEST_CASE("W07-008 changes keep first previous and last current world bounds")
{
	EntityDirtyEvents events;
	const auto key = events.Create(RenderObjectCategory::Vehicle, 7);
	VehicleRecord vehicle;
	vehicle.key = key; vehicle.kind = VehicleClass::Train;
	const SourceBounds a{{-4, 8, 0}, {4, 16, 5}};
	const SourceBounds b{{12, 8, 0}, {20, 16, 5}};
	const SourceBounds c{{28, 8, 0}, {36, 16, 5}};
	events.Observe(key, {a, vehicle});
	auto created = events.Drain();
	REQUIRE(created.size() == 1);
	CHECK_FALSE(created[0].previous.has_value());
	CHECK(std::get<SourceBounds>(*created[0].current) == a);
	vehicle.position.x = 16;
	events.Observe(key, {b, vehicle});
	vehicle.position.x = 32; vehicle.status = 8;
	events.Observe(key, {c, vehicle});
	const auto changed = events.Drain();
	REQUIRE(changed.size() == 1);
	CHECK(changed[0].kind == EntityEventKind::Changed);
	CHECK(std::get<SourceBounds>(*changed[0].previous) == a);
	CHECK(std::get<SourceBounds>(*changed[0].current) == c);
	events.Observe(key, {c, vehicle});
	CHECK(events.Drain().empty());
	vehicle.engine_type = 3;
	events.Observe(key, {c, vehicle});
	REQUIRE(events.Drain().size() == 1);
	events.Delete(RenderObjectCategory::Vehicle, 7);
	const auto deleted = events.Drain();
	REQUIRE(deleted.size() == 1);
	CHECK(deleted[0].kind == EntityEventKind::Deleted);
	CHECK(std::get<SourceBounds>(*deleted[0].previous) == c);
	CHECK_FALSE(deleted[0].current.has_value());
	CHECK(std::get<SourceBounds>(*created[0].current) == a);
	const auto replacement = events.Create(RenderObjectCategory::Vehicle, 7);
	events.Observe(replacement, {a, vehicle});
	REQUIRE(events.Drain().size() == 1);
	events.Observe(key, {c, vehicle}); // Late observation from a retired generation.
	CHECK(events.Drain().empty());
	events.Observe(replacement, {b, vehicle});
	events.Delete(RenderObjectCategory::Vehicle, 7);
	const auto changed_then_deleted = events.Drain();
	REQUIRE(changed_then_deleted.size() == 1);
	CHECK(changed_then_deleted[0].kind == EntityEventKind::Deleted);
	CHECK(std::get<SourceBounds>(*changed_then_deleted[0].previous) == a);
	CHECK_FALSE(changed_then_deleted[0].current.has_value());
}

TEST_CASE("W07-008 static footprint changes are owned and deletion stays explicit")
{
	EntityDirtyEvents events;
	const auto key = events.Create(RenderObjectCategory::Object, 2);
	events.Observe(key, {TileDirtyRectangle{3, 4, 2, 1}, StaticEntityState{1, 0, 255, 0}});
	REQUIRE(events.Drain().size() == 1);
	events.Observe(key, {TileDirtyRectangle{6, 4, 2, 1}, StaticEntityState{1, 0, 255, 0}});
	events.Observe(key, {TileDirtyRectangle{8, 4, 3, 2}, StaticEntityState{2, 1, 255, 3}});
	const auto changed = events.Drain();
	REQUIRE(changed.size() == 1);
	const auto old = std::get<TileDirtyRectangle>(*changed[0].previous);
	const auto current = std::get<TileDirtyRectangle>(*changed[0].current);
	CHECK(old.x == 3); CHECK(old.y == 4); CHECK(old.width == 2); CHECK(old.height == 1);
	CHECK(current.x == 8); CHECK(current.y == 4); CHECK(current.width == 3); CHECK(current.height == 2);
	events.Delete(RenderObjectCategory::Object, 2);
	CHECK_FALSE(events.Key(RenderObjectCategory::Object, 2).IsValid());
	CHECK(changed[0].key == key);
}

struct NativeEntityCleanup {
	~NativeEntityCleanup() {
		_vehicle_pool.CleanPool(); _object_pool.CleanPool(); _station_pool.CleanPool();
		_industry_pool.CleanPool(); _town_pool.CleanPool();
	}
};

TEST_CASE("W07-008 real lifetimes and tick capture observe all six native pools")
{
	NativeEntityCleanup cleanup;
	Map::Allocate(64, 64);
	OpenTTDEntityEvents source;
	CHECK(source.IsSourceThread());
	REQUIRE(Vehicle::CanAllocateItem(2));
	REQUIRE(Town::CanAllocateItem());
	REQUIRE(Station::CanAllocateItem());
	REQUIRE(Industry::CanAllocateItem());
	REQUIRE(Object::CanAllocateItem());
	auto *train = Vehicle::Create<Train>();
	auto *effect = Vehicle::Create<EffectVehicle>();
	auto *town = Town::Create(TileXY(2, 3));
	auto *station = Station::Create(TileXY(4, 5));
	auto *industry = Industry::Create(TileXY(6, 7));
	auto *object = Object::Create();
	const EntityIdentity identities[] = {{RenderObjectCategory::Vehicle, train->index.base()},
		{RenderObjectCategory::Effect, effect->index.base()}, {RenderObjectCategory::Town, town->index.base()},
		{RenderObjectCategory::Station, station->index.base()}, {RenderObjectCategory::Industry, industry->index.base()},
		{RenderObjectCategory::Object, object->index.base()}};
	for (const auto &[category, id] : identities) CHECK(source.Key(category, id) == RenderObjectKey{category, id, 1});
	train->x_pos = -2; train->y_pos = 16; train->z_pos = 32;
	train->bounds = SpriteBounds({-1, -2, -3}, {4, 5, 6}, {});
	effect->subtype = EV_BUBBLE; effect->animation_state = 13;
	station->spread = TileArea(TileXY(4, 5), 3, 3);
	industry->location.w = 2; industry->location.h = 1;
	object->location = TileArea(TileXY(8, 9), 2, 3); object->type = 1;
	const auto batch = source.CaptureAndDrain();
	REQUIRE(batch.size() == 6);
	for (const auto &event : batch) {
		CHECK(event.kind == EntityEventKind::Created); CHECK(event.key.IsValid());
		CHECK(event.key.generation == 1); CHECK_FALSE(event.previous.has_value());
		REQUIRE(event.current.has_value());
	}
	const auto train_key = source.Key(RenderObjectCategory::Vehicle, train->index.base());
	const auto found = std::ranges::find_if(batch, [&](const auto &e) { return e.key == train_key; });
	REQUIRE(found != batch.end());
	CHECK(std::get<SourceBounds>(*found->current) == SourceBounds{{-3, 14, 29}, {1, 19, 35}});
	const std::pair<EntityIdentity, TileDirtyRectangle> footprints[] = {
		{{RenderObjectCategory::Town, town->index.base()}, {2, 3, 1, 1}},
		{{RenderObjectCategory::Station, station->index.base()}, {4, 5, 3, 3}},
		{{RenderObjectCategory::Industry, industry->index.base()}, {6, 7, 2, 1}},
		{{RenderObjectCategory::Object, object->index.base()}, {8, 9, 2, 3}},
	};
	for (const auto &[identity, expected] : footprints) {
		const auto event = std::ranges::find_if(batch, [&](const auto &e) { return e.key.category == identity.first && e.key.authoritative_id == identity.second; });
		REQUIRE(event != batch.end());
		const auto rectangle = std::get<TileDirtyRectangle>(*event->current);
		CHECK(rectangle.x == expected.x); CHECK(rectangle.y == expected.y);
		CHECK(rectangle.width == expected.width); CHECK(rectangle.height == expected.height);
	}
	const auto context = source.CaptureContext(123);
	const auto records = OpenTTDWorldSource(context).ReadEntities();
	REQUIRE(records.vehicles.size() == 1); REQUIRE(records.effects.size() == 1);
	CHECK(records.vehicles[0].key == train_key); CHECK(context.revision == 123);
	CHECK(source.CaptureAndDrain().empty());
	train->x_pos = 48; train->engine_type = EngineID{5}; train->vehstatus.Set(VehState::Hidden);
	effect->animation_state = 42; town->cache.population = 123;
	station->owner = Owner{2}; industry->type = 3; object->view = 2;
	const auto changed = source.CaptureAndDrain();
	REQUIRE(changed.size() == 6);
	for (const auto &event : changed) CHECK(event.kind == EntityEventKind::Changed);
	CHECK(source.CaptureAndDrain().empty());
	_vehicle_pool.CleanPool(); _object_pool.CleanPool(); _station_pool.CleanPool();
	_industry_pool.CleanPool(); _town_pool.CleanPool();
	const auto deleted = source.CaptureAndDrain();
	REQUIRE(deleted.size() == 6);
	for (const auto &event : deleted) {
		CHECK(event.kind == EntityEventKind::Deleted); CHECK_FALSE(event.current.has_value());
		CHECK(event.previous.has_value());
	}
	REQUIRE(Vehicle::CanAllocateItem());
	const auto *reused = Vehicle::Create<Train>();
	CHECK(source.Key(RenderObjectCategory::Vehicle, reused->index.base()) == RenderObjectKey{RenderObjectCategory::Vehicle, train_key.authoritative_id, 2});
}

TEST_CASE("W07-008 an entity created and deleted before capture keeps both lifetime events")
{
	NativeEntityCleanup cleanup;
	OpenTTDEntityEvents source;
	REQUIRE(Vehicle::CanAllocateItem());
	Vehicle::Create<Train>();
	_vehicle_pool.CleanPool();
	const auto batch = source.CaptureAndDrain();
	REQUIRE(batch.size() == 2);
	CHECK(batch[0].kind == EntityEventKind::Created);
	CHECK(batch[1].kind == EntityEventKind::Deleted);
	CHECK(batch[0].key == batch[1].key);
	CHECK(source.CaptureAndDrain().empty());
}

TEST_CASE("W07-008 worker source capture is rejected before live pool access")
{
	OpenTTDEntityEvents source;
	bool admitted = true;
	std::vector<EntityDirtyEvent> events;
	SourceCaptureContext context;
	std::thread worker([&] {
		admitted = source.IsSourceThread();
		events = source.CaptureAndDrain();
		context = source.CaptureContext(123);
	});
	worker.join();
	CHECK_FALSE(admitted);
	CHECK(events.empty());
	CHECK(context.generations.empty());
}

TEST_CASE("W07-008 observer seeds actual pre-existing native lifetimes")
{
	NativeEntityCleanup cleanup;
	REQUIRE(Vehicle::CanAllocateItem());
	const auto *train = Vehicle::Create<Train>();
	OpenTTDEntityEvents source;
	const auto key = source.Key(RenderObjectCategory::Vehicle, train->index.base());
	CHECK(key == RenderObjectKey{RenderObjectCategory::Vehicle, train->index.base(), 1});
	const auto batch = source.CaptureAndDrain();
	REQUIRE(batch.size() == 1);
	CHECK(batch[0].kind == EntityEventKind::Created);
	CHECK(batch[0].key == key);
	CHECK(batch[0].current.has_value());
	CHECK(source.CaptureAndDrain().empty());
}
