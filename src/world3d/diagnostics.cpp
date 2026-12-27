/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file diagnostics.cpp Renderer-neutral backend identity for crash logs and support dumps. */

#include "diagnostics.h"

#include <mutex>

namespace World3D {

namespace {

/* A crash log may be written from another thread while the renderer is being
 * set up or torn down, so the identity is guarded. */
std::mutex _diagnostics_mutex;
std::optional<BackendDiagnostics> _diagnostics;

} // namespace

void SetBackendDiagnostics(const BackendDiagnostics &diagnostics)
{
	std::lock_guard<std::mutex> lock(_diagnostics_mutex);
	_diagnostics = diagnostics;
}

void ClearBackendDiagnostics()
{
	std::lock_guard<std::mutex> lock(_diagnostics_mutex);
	_diagnostics.reset();
}

std::optional<BackendDiagnostics> GetBackendDiagnostics()
{
	std::lock_guard<std::mutex> lock(_diagnostics_mutex);
	return _diagnostics;
}

} // namespace World3D
