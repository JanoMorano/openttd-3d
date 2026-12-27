/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file factory.cpp Backend selection for the version 1.0 runtime (W04-007). */

#include "../../stdafx.h"

#include "factory.h"

#include "../../core/format.hpp"

#include <array>

#include "../../safeguards.h"

namespace World3D::Backend {

namespace {

/** One creator per API; a null entry means "nothing registered". */
std::array<BackendCreator, 5> &Creators()
{
	static std::array<BackendCreator, 5> creators{};
	return creators;
}

size_t CreatorSlot(BackendApi api)
{
	switch (api) {
		case BackendApi::Auto: return 0;
		case BackendApi::Metal: return 1;
		case BackendApi::Direct3D11: return 2;
		case BackendApi::OpenGL3Plus: return 3;
		case BackendApi::Null: return 4;
	}
	return 0;
}

/**
 * Whether this build could ever hold @p api. Version 1.0 builds macOS/Metal
 * only (ADR-007); the two port identifiers stay reserved so that settings and
 * saves keep their meaning, but nothing implements them, and the null backend
 * belongs to test builds.
 */
bool IsBackendCompiledIn(BackendApi api)
{
	switch (api) {
		case BackendApi::Metal:
#if defined(__APPLE__)
			return true;
#else
			return false;
#endif
		case BackendApi::Null:
			/* The null backend is never reachable through the factory: a test
			 * that wants it constructs NullRenderBackend directly, so no
			 * shipped code path can select it and the shipped binary carries
			 * none of it. */
			return false;
		case BackendApi::Auto:
		case BackendApi::Direct3D11:
		case BackendApi::OpenGL3Plus:
			return false;
	}
	return false;
}

}

BackendApi ResolveBackendApi(BackendApi requested)
{
	if (requested != BackendApi::Auto) return requested;
	/* The version 1.0 target; a port adds its own branch here (ADR-007). */
#if defined(__APPLE__)
	return BackendApi::Metal;
#else
	return BackendApi::Auto;
#endif
}

bool IsBackendRegistered(BackendApi api)
{
	const BackendApi resolved = ResolveBackendApi(api);
	return Creators()[CreatorSlot(resolved)] != nullptr;
}

Status RegisterBackendCreator(BackendApi api, BackendCreator creator)
{
	if (creator == nullptr) return Failure(ErrorCategory::InvalidData, "a backend creator must not be null");
	if (api == BackendApi::Auto) return Failure(ErrorCategory::InvalidData, "auto is a request, not a backend that can register itself");
	if (!IsBackendCompiledIn(api)) {
		return Failure(ErrorCategory::Unsupported, fmt::format("the {} backend is not part of this build", BackendApiName(api)));
	}
	Creators()[CreatorSlot(api)] = creator;
	return Status::Ok();
}

bool UnregisterBackendCreator(BackendApi api)
{
	BackendCreator &slot = Creators()[CreatorSlot(api)];
	const bool registered = slot != nullptr;
	slot = nullptr;
	return registered;
}

Result<std::unique_ptr<IRenderBackend>> CreateRenderBackend(const RendererConfig &config)
{
	/* The configuration decides before anything exists, so an impossible
	 * setting can never leave a half-built backend behind. */
	const Status valid = config.Validate();
	if (!valid) return valid.GetError();

	const BackendApi resolved = ResolveBackendApi(config.api);
	if (resolved == BackendApi::Auto) {
		return Error(ErrorCategory::Unsupported, "this platform has no World3D backend in version 1.0 (ADR-007)");
	}
	if (!IsBackendCompiledIn(resolved)) {
		return Error(ErrorCategory::Unsupported, fmt::format("the {} backend is not part of this build", BackendApiName(resolved)));
	}

	const BackendCreator creator = Creators()[CreatorSlot(resolved)];
	if (creator == nullptr) {
		return Error(ErrorCategory::Unavailable, fmt::format("the {} backend is compiled in but did not register itself", BackendApiName(resolved)));
	}

	RendererConfig resolved_config = config;
	resolved_config.api = resolved;
	Result<std::unique_ptr<IRenderBackend>> created = creator(resolved_config);
	if (!created.IsOk()) return created;
	if (created.Value() == nullptr) {
		return Error(ErrorCategory::Internal, fmt::format("the {} backend reported success without producing a backend", BackendApiName(resolved)));
	}
	return created;
}

}
