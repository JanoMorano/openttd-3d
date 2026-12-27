/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file entity_dirty_events.cpp Generational lifetime and exact source-state batches. */

#include "entity_dirty_events.h"
#include <tuple>

namespace World3D::Snapshot {

static bool SameBounds(const EntityBounds &a, const EntityBounds &b)
{
	if (a.index() != b.index()) return false;
	if (const auto *rectangle = std::get_if<TileDirtyRectangle>(&a)) {
		const auto &other = std::get<TileDirtyRectangle>(b);
		return std::tie(rectangle->x, rectangle->y, rectangle->width, rectangle->height) ==
			std::tie(other.x, other.y, other.width, other.height);
	}
	return std::get<SourceBounds>(a) == std::get<SourceBounds>(b);
}

static auto StateFields(const VehicleRecord &v)
{
	return std::tie(v.key, v.kind, v.subtype, v.position.x, v.position.y, v.position.z,
		v.direction, v.engine_type, v.owner, v.status);
}

static auto StateFields(const EffectRecord &v)
{
	return std::tie(v.key, v.kind, v.position.x, v.position.y, v.position.z,
		v.direction, v.animation_state, v.animation_substate, v.status);
}

static bool SameState(const EntityObservation &a, const EntityObservation &b)
{
	if (!SameBounds(a.bounds, b.bounds) || a.state.index() != b.state.index()) return false;
	if (const auto *state = std::get_if<StaticEntityState>(&a.state)) return *state == std::get<StaticEntityState>(b.state);
	if (const auto *state = std::get_if<VehicleRecord>(&a.state)) return StateFields(*state) == StateFields(std::get<VehicleRecord>(b.state));
	return StateFields(std::get<EffectRecord>(a.state)) == StateFields(std::get<EffectRecord>(b.state));
}

RenderObjectKey EntityDirtyEvents::Create(RenderObjectCategory category, uint32_t id)
{
	const EntityIdentity identity{category, id};
	const RenderObjectKey key{category, id, ++this->counters[identity]};
	this->live[identity] = {key, std::nullopt};
	this->pending_index[key] = this->pending.size();
	this->pending.push_back({EntityEventKind::Created, key, std::nullopt, std::nullopt});
	return key;
}

void EntityDirtyEvents::Observe(RenderObjectKey key, EntityObservation observation)
{
	const auto found = this->live.find({key.category, key.authoritative_id});
	if (found == this->live.end() || found->second.key != key) return;
	auto &previous = found->second.observation;
	if (previous && SameState(*previous, observation)) return;
	const auto pending = this->pending_index.find(key);
	if (pending != this->pending_index.end()) {
		this->pending[pending->second].current = observation.bounds;
	} else {
		this->pending_index[key] = this->pending.size();
		this->pending.push_back({EntityEventKind::Changed, key,
			previous ? std::optional<EntityBounds>(previous->bounds) : std::nullopt, observation.bounds});
	}
	previous = std::move(observation);
}

void EntityDirtyEvents::Delete(RenderObjectCategory category, uint32_t id)
{
	const auto found = this->live.find({category, id});
	if (found == this->live.end()) return;
	const auto &entry = found->second;
	const auto pending = this->pending_index.find(entry.key);
	if (pending != this->pending_index.end() && this->pending[pending->second].kind == EntityEventKind::Changed) {
		auto &event = this->pending[pending->second];
		event.kind = EntityEventKind::Deleted;
		event.current.reset();
	} else {
		this->pending.push_back({EntityEventKind::Deleted, entry.key,
			entry.observation ? std::optional<EntityBounds>(entry.observation->bounds) : std::nullopt, std::nullopt});
	}
	this->live.erase(found);
}

RenderObjectKey EntityDirtyEvents::Key(RenderObjectCategory category, uint32_t id) const
{
	const auto found = this->live.find({category, id});
	return found == this->live.end() ? RenderObjectKey{} : found->second.key;
}

std::map<EntityIdentity, uint64_t> EntityDirtyEvents::Generations() const
{
	std::map<EntityIdentity, uint64_t> result;
	for (const auto &[identity, entry] : this->live) result.emplace(identity, entry.key.generation);
	return result;
}

std::vector<EntityDirtyEvent> EntityDirtyEvents::Drain()
{
	auto result = std::move(this->pending);
	this->pending.clear();
	this->pending_index.clear();
	return result;
}

} // namespace World3D::Snapshot
