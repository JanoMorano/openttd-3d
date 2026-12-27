/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_factory.cpp Tests for backend selection (W04-007). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/factory.h"
#include "../world3d/backend/null_backend.h"

#include <memory>

#include "../safeguards.h"

using World3D::Backend::BackendApi;
using World3D::Backend::CreateRenderBackend;
using World3D::Backend::ErrorCategory;
using World3D::Backend::IRenderBackend;
using World3D::Backend::IsBackendRegistered;
using World3D::Backend::NullRenderBackend;
using World3D::Backend::RegisterBackendCreator;
using World3D::Backend::RendererConfig;
using World3D::Backend::ResolveBackendApi;
using World3D::Backend::Result;
using World3D::Backend::Status;
using World3D::Backend::UnregisterBackendCreator;

namespace {

/** How many times the registered creator ran, and what it last received. */
int creator_calls = 0;
RendererConfig creator_config;

Result<std::unique_ptr<IRenderBackend>> MakeStandIn(const RendererConfig &config)
{
	++creator_calls;
	creator_config = config;
	return std::unique_ptr<IRenderBackend>(new NullRenderBackend(config));
}

Result<std::unique_ptr<IRenderBackend>> RefuseToMake(const RendererConfig &)
{
	++creator_calls;
	return World3D::Backend::Error(ErrorCategory::Unavailable, "no device on this machine");
}

Result<std::unique_ptr<IRenderBackend>> MakeNothing(const RendererConfig &)
{
	++creator_calls;
	return std::unique_ptr<IRenderBackend>();
}

/** Leaves the process-wide registry exactly as it was found. */
struct RegistryRestore {
	~RegistryRestore() { UnregisterBackendCreator(BackendApi::Metal); }
};

/** The API this platform's Auto resolves to. */
constexpr BackendApi PLATFORM_API =
#if defined(__APPLE__)
	BackendApi::Metal;
#else
	BackendApi::Auto;
#endif

}

TEST_CASE("W04-007 auto resolves to this platform's backend")
{
	CHECK(ResolveBackendApi(BackendApi::Auto) == PLATFORM_API);
#if defined(__APPLE__)
	CHECK(ResolveBackendApi(BackendApi::Auto) == BackendApi::Metal);
#endif
	/* An explicit request resolves to itself: the factory never substitutes a
	 * different backend for the one that was asked for. */
	for (BackendApi api : {BackendApi::Metal, BackendApi::Direct3D11, BackendApi::OpenGL3Plus, BackendApi::Null}) {
		CHECK(ResolveBackendApi(api) == api);
	}
}

TEST_CASE("W04-007 a backend that is not part of this build is unsupported")
{
	for (BackendApi api : {BackendApi::Direct3D11, BackendApi::OpenGL3Plus}) {
		RendererConfig config;
		config.api = api;
		const auto created = CreateRenderBackend(config);
		REQUIRE_FALSE(created.IsOk());
		CHECK(created.GetError().Category() == ErrorCategory::Unsupported);
		CHECK_FALSE(IsBackendRegistered(api));
		/* The identifiers stay reserved, so they may be named, and refused. */
		const Status registration = RegisterBackendCreator(api, MakeStandIn);
		REQUIRE_FALSE(registration.IsOk());
		CHECK(registration.GetError().Category() == ErrorCategory::Unsupported);
	}
}

TEST_CASE("W04-007 the null backend cannot be selected through the factory")
{
	RendererConfig config;
	config.api = BackendApi::Null;
	const auto created = CreateRenderBackend(config);
	REQUIRE_FALSE(created.IsOk());
	CHECK(created.GetError().Category() == ErrorCategory::Unsupported);

	const Status registration = RegisterBackendCreator(BackendApi::Null, MakeStandIn);
	REQUIRE_FALSE(registration.IsOk());
	CHECK(registration.GetError().Category() == ErrorCategory::Unsupported);
	CHECK_FALSE(IsBackendRegistered(BackendApi::Null));
}

TEST_CASE("W04-007 a compiled-in backend that never registered is unavailable")
{
	RegistryRestore restore;
	UnregisterBackendCreator(BackendApi::Metal);
	RendererConfig config;
	const auto created = CreateRenderBackend(config);
#if defined(__APPLE__)
	REQUIRE_FALSE(created.IsOk());
	CHECK(created.GetError().Category() == ErrorCategory::Unavailable);
	CHECK(created.GetError().Message().find("metal") != std::string::npos);
#else
	REQUIRE_FALSE(created.IsOk());
	CHECK(created.GetError().Category() == ErrorCategory::Unsupported);
#endif
}

TEST_CASE("W04-007 a registered backend is created with the resolved API")
{
	if (PLATFORM_API != BackendApi::Metal) return;
	RegistryRestore restore;
	creator_calls = 0;
	REQUIRE(RegisterBackendCreator(BackendApi::Metal, MakeStandIn));
	CHECK(IsBackendRegistered(BackendApi::Metal));
	CHECK(IsBackendRegistered(BackendApi::Auto));

	RendererConfig config;
	config.anisotropy = 4;
	auto created = CreateRenderBackend(config);
	REQUIRE(created.IsOk());
	REQUIRE(created.Value() != nullptr);
	CHECK(creator_calls == 1);
	/* The creator sees the resolved API, never the caller's `auto`. */
	CHECK(creator_config.api == BackendApi::Metal);
	CHECK(creator_config.anisotropy == 4);
	/* The backend comes back uninitialised, ready for the W04-002 lifecycle. */
	CHECK(created.Value()->State() == World3D::Backend::LifecycleState::Uninitialised);
	REQUIRE(created.Value()->Initialize({800, 600, 800, 600}));
	REQUIRE(created.Value()->Shutdown());
}

TEST_CASE("W04-007 an invalid configuration is rejected before any backend exists")
{
	if (PLATFORM_API != BackendApi::Metal) return;
	RegistryRestore restore;
	creator_calls = 0;
	REQUIRE(RegisterBackendCreator(BackendApi::Metal, MakeStandIn));

	RendererConfig config;
	config.msaa_samples = 3;
	const auto created = CreateRenderBackend(config);
	REQUIRE_FALSE(created.IsOk());
	CHECK(created.GetError().Category() == ErrorCategory::InvalidData);
	/* The creator never ran, so nothing was partially initialised. */
	CHECK(creator_calls == 0);
}

TEST_CASE("W04-007 a failing creator's error reaches the caller unchanged")
{
	if (PLATFORM_API != BackendApi::Metal) return;
	RegistryRestore restore;
	creator_calls = 0;
	REQUIRE(RegisterBackendCreator(BackendApi::Metal, RefuseToMake));
	const auto refused = CreateRenderBackend(RendererConfig{});
	REQUIRE_FALSE(refused.IsOk());
	CHECK(refused.GetError().Category() == ErrorCategory::Unavailable);
	CHECK(refused.GetError().Message() == "no device on this machine");
	CHECK(creator_calls == 1);

	/* A creator that reports success without a backend is a defect. */
	REQUIRE(RegisterBackendCreator(BackendApi::Metal, MakeNothing));
	const auto empty = CreateRenderBackend(RendererConfig{});
	REQUIRE_FALSE(empty.IsOk());
	CHECK(empty.GetError().Category() == ErrorCategory::Internal);
	CHECK(creator_calls == 2);
}

TEST_CASE("W04-007 registration replaces and unregistration removes")
{
	if (PLATFORM_API != BackendApi::Metal) return;
	RegistryRestore restore;
	creator_calls = 0;
	REQUIRE(RegisterBackendCreator(BackendApi::Metal, RefuseToMake));
	REQUIRE(RegisterBackendCreator(BackendApi::Metal, MakeStandIn));
	const auto created = CreateRenderBackend(RendererConfig{});
	CHECK(created.IsOk());
	CHECK(creator_calls == 1);

	CHECK(UnregisterBackendCreator(BackendApi::Metal));
	CHECK_FALSE(UnregisterBackendCreator(BackendApi::Metal));
	CHECK_FALSE(IsBackendRegistered(BackendApi::Metal));

	/* A null creator is caller data, not an unsupported backend. */
	const Status null_creator = RegisterBackendCreator(BackendApi::Metal, nullptr);
	REQUIRE_FALSE(null_creator.IsOk());
	CHECK(null_creator.GetError().Category() == ErrorCategory::InvalidData);
	/* Auto is a request, not a backend that can register itself. */
	const Status auto_registration = RegisterBackendCreator(BackendApi::Auto, MakeStandIn);
	REQUIRE_FALSE(auto_registration.IsOk());
	CHECK(auto_registration.GetError().Category() == ErrorCategory::InvalidData);
}
