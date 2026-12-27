/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_desktop_interaction_probe.h The scripted desktop interaction run (W05-020). */

#ifndef WORLD3D_DESKTOP_INTERACTION_PROBE_H
#define WORLD3D_DESKTOP_INTERACTION_PROBE_H

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/** Passive W06 observer; it never runs the W05 input script. */
bool World3DStrategyProbeAdmission(std::string_view mode, std::string_view output);
std::optional<double> World3DStrategyProbeElapsed(double started, double now);
bool World3DStrategyCopyBgra(std::span<const uint8_t> rgba, uint32_t source_width, uint32_t source_height,
	std::span<uint8_t> bgra, uint32_t width, uint32_t height, size_t pitch_bytes);
bool IsWorld3DStrategyProbeEnabled();
struct World3DStrategyNativeEvent {
	double monotonic_seconds;
	std::string action;
	bool accepted;
	int x, y, value;
};
void ObserveWorld3DStrategyNativeEvent(std::string_view action, bool accepted, int x = 0, int y = 0, int value = 0);
std::vector<World3DStrategyNativeEvent> TakeWorld3DStrategyNativeEvents();

/**
 * Whether the desktop interaction probe is armed: `OPENTTD_W05_020=desktop-v1`
 * plus an `OUTPUT` directory to write the record into.
 *
 * The probe drives the game's own input entry points — `HandleMouseEvents` and
 * `HandleKeypress` — rather than calling window methods directly, so what it
 * exercises is the routing W05-012 and W05-014 describe rather than a private
 * path only the test knows about. Every effect it claims is read back from
 * OpenTTD's own state: the window list, a window's own position, the company's
 * stored name, the camera's position.
 */
bool IsWorld3DDesktopInteractionProbeEnabled();

/**
 * Advances the script by one step. Called once per frame from the driver's
 * loop, between frames, so each step is observed by a complete game frame
 * before the next one runs.
 *
 * Writes `result.json` into `OUTPUT` and exits the process when the script
 * finishes or fails.
 */
void TickWorld3DDesktopInteractionProbe();

#endif /* WORLD3D_DESKTOP_INTERACTION_PROBE_H */
