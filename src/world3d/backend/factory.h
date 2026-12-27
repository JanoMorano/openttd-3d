/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file factory.h Chooses and creates the render backend of this build (W04-007). */

#ifndef WORLD3D_BACKEND_FACTORY_H
#define WORLD3D_BACKEND_FACTORY_H

#include "backend.h"
#include "config.h"
#include "result.h"

#include <memory>

namespace World3D::Backend {

/**
 * Which backend this build would use for @p requested, without creating
 * anything. `Auto` resolves to the platform's supported backend: Metal on the
 * version 1.0 target (ADR-007). Any other value resolves to itself, so asking
 * for a backend this build does not have stays an error the caller can see
 * rather than a silent substitution.
 */
BackendApi ResolveBackendApi(BackendApi requested);

/** Whether a creator for @p api is compiled into and registered in this build. */
bool IsBackendRegistered(BackendApi api);

/**
 * Creates the backend @p config asks for, after validating the configuration.
 *
 * Failures are categorised: an out-of-range setting is `invalid-data`; a
 * backend this build never compiled in is `unsupported`; a backend that
 * exists but cannot run here, including one that is compiled in but has not
 * registered itself, is `unavailable`. Nothing is partially constructed: the
 * error comes back before any backend object exists.
 *
 * The returned backend is uninitialised; the caller drives the W04-002
 * lifecycle from `Initialize`.
 */
Result<std::unique_ptr<IRenderBackend>> CreateRenderBackend(const RendererConfig &config);

/** How a backend implementation makes itself creatable. */
using BackendCreator = Result<std::unique_ptr<IRenderBackend>> (*)(const RendererConfig &config);

/**
 * Registers @p creator for @p api, replacing any previous one. A backend
 * implementation calls this once, from the translation unit that is only
 * compiled when that backend is part of the build, which is what keeps an
 * absent backend absent rather than merely unreachable.
 *
 * Registering the null backend is refused in every build: a test that wants
 * it constructs NullRenderBackend directly, so no shipped code path can
 * select it.
 */
Status RegisterBackendCreator(BackendApi api, BackendCreator creator);

/** Removes the creator for @p api; returns whether one was registered. */
bool UnregisterBackendCreator(BackendApi api);

}

#endif /* WORLD3D_BACKEND_FACTORY_H */
