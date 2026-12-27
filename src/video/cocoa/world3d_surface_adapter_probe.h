/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_surface_adapter_probe.h Windowed evidence run for the Cocoa surface adapter (W04-010). */

#ifndef WORLD3D_SURFACE_ADAPTER_PROBE_H
#define WORLD3D_SURFACE_ADAPTER_PROBE_H

/**
 * Whether the windowed adapter probe is armed: `OPENTTD_W04_010=surface-v1`
 * for the W04-010 presentation run, or `OPENTTD_W04_010=resize-v1` for the
 * W04-012 resize stress, plus an `OUTPUT` directory to write the record and
 * captures into. The probe replaces the ordinary World3D runtime for that
 * run, because both would otherwise present to the same borrowed view.
 */
bool IsWorld3DSurfaceAdapterProbeEnabled();

/**
 * Drives OgreRenderBackend over the Cocoa engine session on @p host_view:
 * describes the surface, initialises, presents a few frames, captures the
 * window, shuts down and records the teardown order. Writes `result.json` and
 * `window.png` into `OUTPUT` and exits the process.
 *
 * Main thread only; the caller passes the same borrowed view the ordinary
 * runtime would have used.
 */
void RunWorld3DSurfaceAdapterProbe(void *host_view, void *window, const char *executable);

#endif /* WORLD3D_SURFACE_ADAPTER_PROBE_H */
