/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file openttd_presentation_events.h Source-thread setting capture boundary. */

#ifndef WORLD3D_SNAPSHOT_OPENTTD_PRESENTATION_EVENTS_H
#define WORLD3D_SNAPSHOT_OPENTTD_PRESENTATION_EVENTS_H

#include "presentation_events.h"
#include <thread>

namespace World3D::Backend { struct RendererConfig; }

namespace World3D::Snapshot {
class OpenTTDPresentationEvents {
public:
	OpenTTDPresentationEvents() : source_thread(std::this_thread::get_id()) {}
	PresentationBatch Capture(const Backend::RendererConfig &config);
private:
	const std::thread::id source_thread;
	PresentationEvents events;
};
} // namespace World3D::Snapshot

#endif /* WORLD3D_SNAPSHOT_OPENTTD_PRESENTATION_EVENTS_H */
