/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_camera_properties.cpp Seeded camera API composition and numeric invariants. */

#include "../world3d/math/camera_animator.h"
#include "../world3d/math/camera_bookmarks.h"
#include "../world3d/math/camera_limits.h"
#include "../world3d/math/camera_modes.h"
#include "../world3d/math/camera_navigation.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/backend/camera_keyboard.h"
#include "../world3d/backend/camera_pan.h"
#include "../world3d/backend/camera_zoom.h"
#include <random>

using namespace World3D;
using namespace World3D::Backend;

static std::array<float, 9> PropertyScalars(const CameraState &state)
{
	return {state.target.x, state.target.y, state.target.z, state.yaw, state.pitch, state.distance, state.fov, state.near_plane, state.far_plane};
}

static void CheckCameraRanges(const CameraState &state, const CameraDomain &domain)
{
	for (float value : PropertyScalars(state)) REQUIRE(std::isfinite(value));
	CHECK(state.target.x >= domain.bounds.min.x); CHECK(state.target.x <= domain.bounds.max.x);
	CHECK(state.target.y >= domain.bounds.min.y); CHECK(state.target.y <= domain.bounds.max.y);
	CHECK(state.target.z >= domain.bounds.min.z); CHECK(state.target.z <= domain.bounds.max.z);
	CHECK(state.yaw >= 0); CHECK(state.yaw < 360);
	CHECK(state.pitch >= 20); CHECK(state.pitch <= 85);
	CHECK(state.fov >= 25); CHECK(state.fov <= 80);
	CHECK(state.distance >= 1); CHECK(state.near_plane == 0.05f); CHECK(state.far_plane > state.distance);
	const double diagonal = std::hypot(static_cast<double>(domain.bounds.max.x) - domain.bounds.min.x,
		static_cast<double>(domain.bounds.max.y) - domain.bounds.min.y, static_cast<double>(domain.bounds.max.z) - domain.bounds.min.z);
	const double vertical = state.fov * (3.14159265358979323846 / 360.0);
	const float maximum = static_cast<float>(std::max(1.0, diagonal * 0.5 / std::sin(std::min(vertical, std::atan(std::tan(vertical) * domain.aspect)))));
	CHECK(state.distance <= maximum);
	CHECK(state.mode == CameraMode::Strategy);
}

TEST_CASE("W06-016 10000 seeded camera compositions remain finite bounded and invertible")
{
	std::mt19937 random{0x060016};
	// Explicit 24-bit mapping keeps generated inputs reproducible across standard libraries.
	const auto sample = [&](float low, float high) { return low + (high - low) * static_cast<float>(random() >> 8) / 16777215.0f; };
	constexpr std::array<float, 4> sizes{64, 128, 1024, 4096};
	for (int iteration = 0; iteration < 10000; ++iteration) {
		INFO("seed=0x060016 case=" << iteration);
		const float size = sizes[iteration % sizes.size()];
		const float aspect = iteration % 10 == 0 ? 0.25f : iteration % 10 == 1 ? 4.0f : sample(0.25f, 4);
		const CameraDomain domain{{{0, 0, 0}, {size, 63.75f, size}}, aspect};
		const auto initial = InitialCameraState(domain);
		REQUIRE(initial.has_value());
		CheckCameraRanges(*initial, domain);
		CameraState state{{sample(-size, size * 2), sample(-20, 80), sample(-size, size * 2)},
			sample(-1080, 1080), sample(0, 110), iteration % 11 == 0 ? 1e6f : sample(0.2f, size * 2),
			iteration % 10 == 0 ? 25.0f : iteration % 10 == 1 ? 80.0f : sample(25, 80)};
		REQUIRE(ValidateCameraState(state, domain));
		CheckCameraRanges(state, domain);
		const uint32_t width = static_cast<uint32_t>(512 * aspect);
		const float scale = iteration % 3 == 0 ? 1 : iteration % 3 == 1 ? 1.5f : 2;
		const SurfaceExtent extent{width, 512, static_cast<uint32_t>(width * scale), static_cast<uint32_t>(512 * scale)};
		const LogicalPoint center{width * 0.5, 256};
		for (ClipDepth depth : {ClipDepth::ZeroToOne, ClipDepth::MinusOneToOne}) {
			const auto matrices = BuildCameraMatrices(state, domain, depth);
			REQUIRE(matrices.has_value());
			CHECK(IsFinite(matrices->position)); CHECK(IsFinite(matrices->view_projection));
			for (LogicalPoint point : {center, LogicalPoint{0, 0}, LogicalPoint{static_cast<double>(width - 1), 511}}) {
				const auto ray = ScreenPointToRay(*matrices, point, extent, depth);
				REQUIRE(ray.has_value()); // requires successful homogeneous near/far inverse solve
				CHECK(IsFinite(ray->origin)); CHECK(IsFinite(ray->direction));
				CHECK(std::hypot(ray->direction.x, ray->direction.y, ray->direction.z) == Approx(1).margin(1e-5));
			}
		}

		PointerCaptureController capture;
		WorldViewportEventRouter router; router.SetEligibleViewport({0, 0, static_cast<int32_t>(width), 512});
		TransientOverlay transients;
		const auto route = router.Route(static_cast<int32_t>(width / 2), 256, {}, transients);
		CameraPanController pan;
		REQUIRE(pan.Begin(state, domain, extent, center, route, true, capture));
		REQUIRE(pan.Update(state, domain, extent, {center.x + sample(-10, 10), center.y + sample(-10, 10)}, capture));
		pan.End(capture); CHECK_FALSE(capture.IsHeld());
		CheckCameraRanges(state, domain);
		REQUIRE(ZoomCamera(state, domain, extent, center, iteration % 2 == 0 ? 1 : -1));
		CheckCameraRanges(state, domain);
		CameraRotateController rotate;
		REQUIRE(rotate.Begin(state, domain, extent, center, route, true, capture));
		REQUIRE(rotate.Update(state, domain, extent, {center.x + sample(-800, 800), center.y + sample(-400, 400)}, capture));
		rotate.End(capture); CHECK_FALSE(capture.IsHeld());
		REQUIRE(RotateCameraSteps(state, domain, iteration % 73 - 36, iteration % 27 - 13));
		CheckCameraRanges(state, domain);
		CameraKeyboardController keyboard;
		const KeyboardFocus focus{false, false, true};
		REQUIRE(keyboard.KeyDown(state, domain, KeyPress{U'W'}, true, false, focus));
		REQUIRE(keyboard.KeyDown(state, domain, KeyPress{U'E'}, true, false, focus));
		REQUIRE(keyboard.Advance(state, domain, 1.0 / (iteration % 2 == 0 ? 30 : 144), true, focus));
		keyboard.KeyUp(U'W'); keyboard.KeyUp(U'E'); keyboard.Cancel();
		CheckCameraRanges(state, domain);
		CameraState desired = state;
		const Bounds3 bounds{{size * 0.4f, 0, size * 0.4f}, {size * 0.6f, 20, size * 0.6f}};
		REQUIRE(CenterCameraOnBounds(desired, domain, bounds));
		CheckCameraRanges(desired, domain);
		CameraAnimator animator;
		REQUIRE(animator.Advance(state, desired, domain, sample(0, 2), iteration % 2 == 0));
		CheckCameraRanges(state, domain);
		const auto encoded = EncodeCameraBookmark({state.target, state.yaw, state.pitch, state.distance});
		REQUIRE(encoded.has_value());
		const auto bookmark = DecodeCameraBookmark(*encoded);
		REQUIRE(bookmark.has_value());
		CameraState restored;
		restored.fov = state.fov;
		REQUIRE(RestoreCameraBookmark(restored, domain, *bookmark));
		CHECK(restored.target.x == state.target.x); CHECK(restored.target.y == state.target.y); CHECK(restored.target.z == state.target.z);
		CHECK(restored.yaw == state.yaw); CHECK(restored.pitch == state.pitch); CHECK(restored.distance == state.distance);
		CameraModeController modes;
		const auto saved = PropertyScalars(state);
#ifndef NDEBUG
		REQUIRE(modes.SetFreeFly(state, true));
		state.target.x += 10;
#else
		CHECK_FALSE(modes.SetFreeFly(state, true));
#endif
		REQUIRE(modes.SetFreeFly(state, false));
		CHECK(PropertyScalars(state) == saved);
		CheckCameraRanges(state, domain);
		const float ground = iteration % 3 == 0 ? 63.75f : 0;
		const auto apron = LimitStrategyCamera(state, domain, [ground](float, float) -> std::optional<float> { return ground; });
		REQUIRE(apron.has_value());
		CheckCameraRanges(state, *apron);
		const auto limited = BuildCameraMatrices(state, *apron);
		REQUIRE(limited.has_value());
		CHECK(limited->position.y >= static_cast<double>(ground) + 0.05);
		REQUIRE(ScreenPointToRay(*limited, center, extent).has_value());
	}
}
