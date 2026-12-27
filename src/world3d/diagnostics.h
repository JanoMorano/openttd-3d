/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file diagnostics.h Renderer-neutral backend identity for crash logs and support dumps. */

#ifndef WORLD3D_DIAGNOSTICS_H
#define WORLD3D_DIAGNOSTICS_H

#include <optional>
#include <string>

namespace World3D {

/** What the active render backend reports about itself; every field is plain text. */
struct BackendDiagnostics {
	std::string name; ///< Backend name, e.g. "OGRE-Next".
	std::string version; ///< Backend version, e.g. "3.0.0".
	std::string commit; ///< Upstream revision the backend was built from.
	std::string api; ///< Active GPU API, e.g. "Metal".
	std::string adapter; ///< Adapter/device the API selected.
	bool validation = false; ///< Whether GPU API validation is enabled.
	std::string presentation; ///< W04-013/W04-014: the active vsync mode and whether presentation is suspended.
};

/** Publishes the identity of the backend that just became active. */
void SetBackendDiagnostics(const BackendDiagnostics &diagnostics);
/** Forgets the backend identity, e.g. when the renderer is torn down. */
void ClearBackendDiagnostics();
/** The identity of the active backend, if one is active. */
std::optional<BackendDiagnostics> GetBackendDiagnostics();

} // namespace World3D

#endif /* WORLD3D_DIAGNOSTICS_H */
