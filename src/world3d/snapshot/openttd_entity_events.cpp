/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file openttd_entity_events.cpp Native lifetime registration and complete tick state capture. */

#include "../../stdafx.h"
#include "openttd_entity_events.h"
#include "../../vehicle_base.h"
#include "../../station_base.h"
#include "../../town.h"
#include "../../industry.h"
#include "../../object_base.h"
#include <mutex>

#include "../../safeguards.h"

namespace World3D::Snapshot {

static std::mutex _observer_mutex;
static OpenTTDEntityEvents *_observer = nullptr;

RenderObjectKey ReadLiveEntityKey(RenderObjectCategory category,uint32_t id) {
	std::lock_guard lock(_observer_mutex);
	return _observer?_observer->events.Key(category,id):RenderObjectKey{};
}

OpenTTDEntityEvents::OpenTTDEntityEvents() : source_thread(std::this_thread::get_id())
{
	std::lock_guard lock(_observer_mutex);
	assert(_observer == nullptr);
	_observer = this;
	this->Capture();
}

OpenTTDEntityEvents::~OpenTTDEntityEvents()
{
	std::lock_guard lock(_observer_mutex);
	_observer = nullptr;
}

bool OpenTTDEntityEvents::IsSourceThread() const { return this->source_thread == std::this_thread::get_id(); }

static TileDirtyRectangle Anchor(TileIndex tile, uint32_t width = 1, uint32_t height = 1)
{
	return tile == INVALID_TILE ? TileDirtyRectangle{} : TileDirtyRectangle{TileX(tile), TileY(tile), width, height};
}

static SourceBounds Bounds(const Vehicle &v)
{
	const auto &b = v.bounds;
	const std::array<int64_t, 3> minimum{int64_t(v.x_pos) + b.origin.x, int64_t(v.y_pos) + b.origin.y, int64_t(v.z_pos) + b.origin.z};
	return {minimum, {minimum[0] + b.extent.x, minimum[1] + b.extent.y, minimum[2] + b.extent.z}};
}

void OpenTTDEntityEvents::Capture()
{
	const auto key = [&](RenderObjectCategory category, uint32_t id) {
		const auto existing = this->events.Key(category, id);
		return existing.IsValid() ? existing : this->events.Create(category, id);
	};
	for (const Vehicle *v : Vehicle::Iterate()) key(v->type == VehicleType::Effect ? RenderObjectCategory::Effect : RenderObjectCategory::Vehicle, v->index.base());
	const auto entities = OpenTTDWorldSource({0, this->events.Generations()}).ReadEntities();
	for (const auto &v : entities.vehicles) this->events.Observe(v.key, {Bounds(*Vehicle::Get(VehicleID{v.key.authoritative_id})), v});
	for (const auto &v : entities.effects) this->events.Observe(v.key, {Bounds(*Vehicle::Get(VehicleID{v.key.authoritative_id})), v});
	for (const Town *town : Town::Iterate()) {
		this->events.Observe(key(RenderObjectCategory::Town, town->index.base()),
			{Anchor(town->xy), StaticEntityState{to_underlying(town->layout), town->cache.population}});
	}
	for (const BaseStation *station : BaseStation::Iterate()) {
		const auto &r = station->spread;
		const auto bounds = r.IsEmpty() ? Anchor(station->xy) : TileDirtyRectangle{TileX(r.tile), TileY(r.tile), r.w, r.h};
		this->events.Observe(key(RenderObjectCategory::Station, station->index.base()),
			{bounds, StaticEntityState{station->facilities.base(), 0, station->owner.base()}});
	}
	for (const Industry *industry : Industry::Iterate()) {
		this->events.Observe(key(RenderObjectCategory::Industry, industry->index.base()),
			{Anchor(industry->location.tile, industry->location.w, industry->location.h),
			StaticEntityState{industry->type, to_underlying(industry->construction_type), industry->founder.base(), industry->selected_layout}});
	}
	for (const Object *object : Object::Iterate()) {
		this->events.Observe(key(RenderObjectCategory::Object, object->index.base()),
			{Anchor(object->location.tile, object->location.w, object->location.h),
			StaticEntityState{object->type, object->recolour_offset, 255, object->view}});
	}
}

std::vector<EntityDirtyEvent> OpenTTDEntityEvents::CaptureAndDrain()
{
	if (!this->IsSourceThread()) return {};
	std::lock_guard lock(_observer_mutex);
	this->Capture();
	return this->events.Drain();
}

SourceCaptureContext OpenTTDEntityEvents::CaptureContext(uint64_t revision) const
{
	if (!this->IsSourceThread()) return {};
	std::lock_guard lock(_observer_mutex);
	return {revision, this->events.Generations()};
}

RenderObjectKey OpenTTDEntityEvents::Key(RenderObjectCategory category, uint32_t id) const
{
	if (!this->IsSourceThread()) return {};
	std::lock_guard lock(_observer_mutex);
	return this->events.Key(category, id);
}

void NotifyEntityCreated(RenderObjectCategory category, uint32_t id)
{
	std::lock_guard lock(_observer_mutex);
	if (_observer != nullptr) _observer->events.Create(category, id);
}

void NotifyEntityDeleted(RenderObjectCategory category, uint32_t id)
{
	std::lock_guard lock(_observer_mutex);
	if (_observer != nullptr) _observer->events.Delete(category, id);
}

} // namespace World3D::Snapshot
