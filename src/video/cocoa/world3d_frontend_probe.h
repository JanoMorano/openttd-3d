/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_PROBE_H
#define WORLD3D_FRONTEND_PROBE_H
#include <array>
#include <cstdint>
struct World3DProbeFrame {
	bool focused = false;
	uint64_t ticks = 0, presents = 0;
	std::array<uint64_t,4> classic{};
};
inline bool World3DProbeCanAct(bool enabled, const World3DProbeFrame &frame)
{
	if (!enabled || !frame.focused || !frame.ticks || !frame.presents) return false;
	for (const auto count : frame.classic) if (count) return false;
	return true;
}
inline bool World3DProbeAllowsControl(uint32_t id, bool construction = false)
{
	if (construction && id == 8301) return true;
	switch (id) { case 200: case 204: case 205: case 501: case 504: case 505: case 507: case 407: return true; default: return false; }
}
class VideoDriver_Cocoa;
void TickWorld3DFrontendProbe(VideoDriver_Cocoa &);
#endif
