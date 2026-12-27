/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file openttd_entity_events.h Source-scoped lifetime observer and late-tick owned capture. */

#ifndef WORLD3D_SNAPSHOT_OPENTTD_ENTITY_EVENTS_H
#define WORLD3D_SNAPSHOT_OPENTTD_ENTITY_EVENTS_H

#include "entity_dirty_events.h"
#include "openttd_world_source.h"

namespace World3D::Snapshot {

/** Copied lifetime metadata only; input thread may read without capturing pools. */
RenderObjectKey ReadLiveEntityKey(RenderObjectCategory category,uint32_t id);

/** Exactly one game-thread observer; no renderer ownership or borrowed native data. */
class OpenTTDEntityEvents {
public:
	OpenTTDEntityEvents();
	~OpenTTDEntityEvents();
	OpenTTDEntityEvents(const OpenTTDEntityEvents &) = delete;
	OpenTTDEntityEvents &operator=(const OpenTTDEntityEvents &) = delete;
	bool IsSourceThread() const;
	std::vector<EntityDirtyEvent> CaptureAndDrain();
	SourceCaptureContext CaptureContext(uint64_t revision) const;
	RenderObjectKey Key(RenderObjectCategory category, uint32_t id) const;

private:
	friend RenderObjectKey ReadLiveEntityKey(RenderObjectCategory category,uint32_t id);
	friend void NotifyEntityCreated(RenderObjectCategory category, uint32_t id);
	friend void NotifyEntityDeleted(RenderObjectCategory category, uint32_t id);
	void Capture();
	const std::thread::id source_thread;
	EntityDirtyEvents events;
};

} // namespace World3D::Snapshot

#endif /* WORLD3D_SNAPSHOT_OPENTTD_ENTITY_EVENTS_H */
