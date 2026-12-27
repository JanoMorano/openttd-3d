/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it under the GNU General
 * Public License, version 2. See https://www.gnu.org/licenses/old-licenses/gpl-2.0.
 */

/** @file world3d_camera_desktop.cpp Native strategy camera transport contracts. */

#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../video/cocoa/world3d_candidate_bridge_api.h"
#include "../video/cocoa/world3d_runtime_owner.h"
#include "../video/cocoa/world3d_desktop_interaction_probe.h"
#include "../world3d/world3d.h"
#include "../world3d/math/camera_bookmarks.h"
#include "../world3d/backend/coordinates.h"
#include "../world3d/backend/pointer_router.h"
#include "../world3d/backend/keyboard_router.h"
#include "../clear_map.h"
#include "../void_map.h"
#include "../gfx_type.h"
#include "../settings_type.h"

#include <array>
#include <cmath>
#include <cstring>
#include <limits>

static World3DRuntimeCamera ValidCamera()
{
	return {7, {0, 5, 5}, {0, 0, 0}, 45, 0.05f, 100, {10, 20, 790, 580}, {20, 40, 1580, 1160}};
}

static void CheckRejected(World3DRuntimeCamera camera, World3DRuntimeExtent logical = {800, 600}, World3DRuntimeExtent drawable = {1600, 1200}, uint64_t generation = 7)
{
	std::array<unsigned char, sizeof(camera)> before{};
	std::memcpy(before.data(), &camera, sizeof(camera));
	CHECK_FALSE(World3DValidateRuntimeCamera(camera, logical, drawable, generation));
	CHECK(std::memcmp(before.data(), &camera, sizeof(camera)) == 0);
}

TEST_CASE("W06-017 camera transport leaves frozen ABI untouched")
{
	CHECK(sizeof(W3DBridgeApiV1) == 80);
	CHECK(sizeof(W3DBridgeCamera) == 88);
	CHECK(alignof(W3DBridgeCamera) == 8);
	CHECK(offsetof(W3DBridgeCamera, generation) == 8);
	CHECK(offsetof(W3DBridgeCamera, position) == 16);
	CHECK(offsetof(W3DBridgeCamera, target) == 28);
	CHECK(offsetof(W3DBridgeCamera, vertical_fov_degrees) == 40);
	CHECK(offsetof(W3DBridgeCamera, logical_viewport) == 52);
	CHECK(offsetof(W3DBridgeCamera, drawable_viewport) == 68);
	CHECK(sizeof(W3DBridgeCameraApiV1) == 16);
}

TEST_CASE("W06-017 accepts valid pose lens and covering viewport")
{
	World3DRuntimeCamera camera = ValidCamera();
	REQUIRE(World3DValidateRuntimeCamera(camera, {800, 600}, {1600, 1200}, 7));
	for (float fov : {25.0f, 80.0f}) {
		camera.vertical_fov_degrees = fov;
		CHECK(World3DValidateRuntimeCamera(camera, {800, 600}, {1600, 1200}, 7));
	}
	camera = ValidCamera();
	camera.logical_viewport = {1, 1, 799, 599};
	camera.drawable_viewport = {1, 1, 1199, 899};
	CHECK(World3DValidateRuntimeCamera(camera, {800, 600}, {1200, 900}, 7));
	camera.drawable_viewport = camera.logical_viewport;
	CHECK(World3DValidateRuntimeCamera(camera, {800, 600}, {800, 600}, 7));
}

TEST_CASE("W06-017 rejects nonfinite camera scalars without mutation")
{
	for (float invalid : {NAN, std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
		for (int scalar = 0; scalar < 9; ++scalar) {
			auto camera = ValidCamera();
			if (scalar < 3) camera.position[scalar] = invalid;
			else if (scalar < 6) camera.target[scalar - 3] = invalid;
			else if (scalar == 6) camera.vertical_fov_degrees = invalid;
			else if (scalar == 7) camera.near_plane = invalid;
			else camera.far_plane = invalid;
			CheckRejected(camera);
		}
	}
}

TEST_CASE("W06-017 rejects invalid pose lens and generation")
{
	for (float fov : {0.0f, 24.0f, 81.0f}) {
		auto camera = ValidCamera(); camera.vertical_fov_degrees = fov; CheckRejected(camera);
	}
	for (float near_plane : {0.0f, -0.05f, 100.0f, 101.0f}) {
		auto camera = ValidCamera(); camera.near_plane = near_plane; CheckRejected(camera);
	}
	for (float far_plane : {0.0f, -1.0f, 0.05f}) {
		auto camera = ValidCamera(); camera.far_plane = far_plane; CheckRejected(camera);
	}
	auto camera = ValidCamera();
	std::copy(std::begin(camera.position), std::end(camera.position), std::begin(camera.target));
	CheckRejected(camera);
	CheckRejected(ValidCamera(), {800, 600}, {1600, 1200}, 8);
	camera = ValidCamera(); camera.generation = 0; CheckRejected(camera, {800, 600}, {1600, 1200}, 0);
}

TEST_CASE("W06-017 rejects stale or mismatched viewport geometry")
{
	for (World3DRuntimeDirtyRect rect : {World3DRuntimeDirtyRect{10, 20, 10, 580}, {790, 20, 10, 580}, {10, 580, 790, 20}, {10, 20, 801, 580}, {10, 20, 790, 601}}) {
		auto camera = ValidCamera(); camera.logical_viewport = rect; CheckRejected(camera);
	}
	for (World3DRuntimeDirtyRect rect : {World3DRuntimeDirtyRect{20, 40, 20, 1160}, {1580, 40, 20, 1160}, {20, 1160, 1580, 40}, {20, 40, 1601, 1160}, {20, 40, 1580, 1201}, {21, 40, 1580, 1160}, {20, 40, 1579, 1160}}) {
		auto camera = ValidCamera(); camera.drawable_viewport = rect; CheckRejected(camera);
	}
	CheckRejected(ValidCamera(), {0, 600});
	CheckRejected(ValidCamera(), {800, 0});
	CheckRejected(ValidCamera(), {800, 600}, {0, 1200});
	CheckRejected(ValidCamera(), {800, 600}, {1600, 0});
}

using namespace World3D;

struct DesktopCameraFixture {
	bool smoothing = _settings_client.gui.world3d_camera_smoothing;
	DesktopCameraFixture()
	{
		_settings_client.gui.world3d_camera_smoothing = true;
		SetRendererAvailable(false);
		Invalidate();
		Map::Allocate(64, 64);
		for (auto tile : Map::Iterate()) {
			if (IsInnerTile(tile)) { MakeClear(tile, ClearGround::Grass, 3); } else { MakeVoid(tile); }
			SetTileHeight(tile, 0);
		}
		REQUIRE(SetDebugFreeFly(false));
		SetRendererAvailable(true);
		REQUIRE(HandleKeypress(WKC_CTRL | WKC_F3));
	}
	~DesktopCameraFixture() { SetRendererAvailable(false); Invalidate(); _settings_client.gui.world3d_camera_smoothing = this->smoothing; }
};

static StrategyViewport DesktopViewport()
{
	return {{800, 600, 800, 600}, {100, 40, 600, 500}, 7};
}

struct ApronBookmarkCleanup {
	std::array<std::string, 10> bookmarks = _settings_client.gui.world3d_camera_bookmarks;
	~ApronBookmarkCleanup() { _settings_client.gui.world3d_camera_bookmarks = this->bookmarks; }
};

TEST_CASE("W06-021 presented apron pan survives getter and bookmark round trip")
{
	ApronBookmarkCleanup cleanup;
	DesktopCameraFixture fixture;
	_settings_client.gui.world3d_camera_smoothing = false;
	const auto viewport = DesktopViewport();
	REQUIRE(CenterOnOpenTTDPosition(0, 32 * TILE_SIZE, 0, 1.2f));
	REQUIRE(HandleStrategyPointer(StrategyPointerAction::PanBegin, {400, 290}, viewport, {Backend::PointerConsumer::World}));
	REQUIRE(HandleStrategyPointer(StrategyPointerAction::Drag, {380, 290}, viewport, {Backend::PointerConsumer::World}));
	REQUIRE(HandleStrategyPointer(StrategyPointerAction::End, {}, viewport, {}));
	AdvanceStrategyNavigation(0.016, false, {false, false, true}, viewport);
	const auto frame = GetStrategyFrameCamera(viewport);
	REQUIRE(frame.has_value());
	REQUIRE(frame->camera.target.x < 0);
	const auto reported = GetStrategyCameraState(1.2f);
	REQUIRE(reported.has_value());
	CHECK(reported->target.x == Approx(frame->camera.target.x).margin(1e-5));
	CHECK(reported->target.z == Approx(frame->camera.target.z).margin(1e-5));
	REQUIRE(HandleBookmarkKeypress(WKC_CTRL | WKC_ALT | WKC_SHIFT | '0', 1.2f, false));
	const auto bookmark = DecodeCameraBookmark(_settings_client.gui.world3d_camera_bookmarks[0]);
	REQUIRE(bookmark.has_value());
	CHECK(bookmark->target.x == Approx(frame->camera.target.x).margin(1e-5));
	CHECK(bookmark->target.z == Approx(frame->camera.target.z).margin(1e-5));
	REQUIRE(CenterOnOpenTTDPosition(32 * TILE_SIZE, 32 * TILE_SIZE, 0, 1.2f));
	REQUIRE(HandleBookmarkKeypress(WKC_CTRL | WKC_ALT | '0', 1.2f, false));
	AdvanceStrategyNavigation(0.016, false, {false, false, true}, viewport);
	const auto restored = GetStrategyFrameCamera(viewport);
	REQUIRE(restored.has_value());
	CHECK(restored->camera.target.x == Approx(frame->camera.target.x).margin(1e-5));
	CHECK(restored->camera.target.y == Approx(frame->camera.target.y).margin(1e-5));
	CHECK(restored->camera.target.z == Approx(frame->camera.target.z).margin(1e-5));
	CHECK(restored->camera.yaw == frame->camera.yaw);
	CHECK(restored->camera.pitch == frame->camera.pitch);
	CHECK(restored->camera.distance == Approx(frame->camera.distance).margin(1e-5));
}

TEST_CASE("W06-021 bookmark restore uses restored pose apron at all four map edges")
{
	ApronBookmarkCleanup cleanup;
	DesktopCameraFixture fixture;
	_settings_client.gui.world3d_camera_smoothing = false;
	const auto viewport = DesktopViewport();
	for (const Vec3 target : {Vec3{-4, 0, 32}, {68, 0, 32}, {32, 0, -4}, {32, 0, 68}}) {
		CAPTURE(target.x, target.z);
		REQUIRE(CenterOnOpenTTDPosition(32 * TILE_SIZE, 32 * TILE_SIZE, 0, 1.2f));
		for (int notch = 0; notch < 50; ++notch) REQUIRE(HandleStrategyPointer(StrategyPointerAction::Wheel, {400, 290}, viewport, {Backend::PointerConsumer::World}, 1));
		REQUIRE(GetStrategyCameraState(1.2f)->distance == Approx(1));
		const auto encoded = EncodeCameraBookmark({target, 0, 45, 32});
		REQUIRE(encoded.has_value());
		_settings_client.gui.world3d_camera_bookmarks[0] = *encoded;
		REQUIRE(HandleBookmarkKeypress(WKC_CTRL | WKC_ALT | '0', 1.2f, false));
		AdvanceStrategyNavigation(0.016, false, {false, false, true}, viewport);
		const auto frame = GetStrategyFrameCamera(viewport);
		REQUIRE(frame.has_value());
		CHECK(frame->camera.target.x == Approx(target.x).margin(1e-5));
		CHECK(frame->camera.target.z == Approx(target.z).margin(1e-5));
		CHECK(frame->camera.distance == Approx(32).margin(1e-5));
		CHECK(GetStrategyCameraState(1.2f)->target.x == Approx(target.x).margin(1e-5));
		CHECK(GetStrategyCameraState(1.2f)->target.z == Approx(target.z).margin(1e-5));
		CHECK_FALSE(HandleBookmarkKeypress(WKC_CTRL | WKC_ALT | WKC_SHIFT | '1', 1.2f, true));
		_settings_client.gui.world3d_camera_bookmarks[0] = "1 nan 0 32 0 45 32";
		CHECK_FALSE(HandleBookmarkKeypress(WKC_CTRL | WKC_ALT | '0', 1.2f, false));
		CHECK(GetStrategyCameraState(1.2f)->target.x == Approx(target.x).margin(1e-5));
		CHECK(GetStrategyCameraState(1.2f)->target.z == Approx(target.z).margin(1e-5));
	}
}

TEST_CASE("W06-017 production pointer route and exclusive capture")
{
	DesktopCameraFixture fixture;
	const auto viewport = DesktopViewport();
	const auto before = GetStrategyCameraState(1.2f);
	REQUIRE(before.has_value());
	for (auto consumer : {Backend::PointerConsumer::Window, Backend::PointerConsumer::Transient, Backend::PointerConsumer::None}) {
		CHECK_FALSE(HandleStrategyPointer(StrategyPointerAction::PanBegin, {400, 290}, viewport, {consumer}));
		CHECK_FALSE(HandleStrategyPointer(StrategyPointerAction::Wheel, {400, 290}, viewport, {consumer}, 1));
		CHECK_FALSE(IsMouseCaptured());
		CHECK(GetStrategyCameraState(1.2f)->distance == before->distance);
	}
	REQUIRE(HandleStrategyPointer(StrategyPointerAction::RotateBegin, {400, 290}, viewport, {Backend::PointerConsumer::World}));
	CHECK(IsMouseCaptured());
	CHECK_FALSE(HandleStrategyPointer(StrategyPointerAction::PanBegin, {400, 290}, viewport, {Backend::PointerConsumer::World}));
	REQUIRE(HandleStrategyPointer(StrategyPointerAction::Drag, {440, 310}, viewport, {Backend::PointerConsumer::Window}));
	CHECK(GetStrategyCameraState(1.2f)->yaw == Approx(std::fmod(before->yaw - 10, 360)));
	CHECK(GetStrategyCameraState(1.2f)->pitch == Approx(before->pitch - 5));
	CHECK(HandleStrategyPointer(StrategyPointerAction::End, {}, viewport, {}));
	CHECK_FALSE(IsMouseCaptured());
	REQUIRE(HandleStrategyPointer(StrategyPointerAction::PanBegin, {400, 290}, viewport, {Backend::PointerConsumer::World}));
	REQUIRE(HandleStrategyPointer(StrategyPointerAction::Drag, {420, 300}, viewport, {Backend::PointerConsumer::World}));
	CHECK(GetStrategyCameraState(1.2f)->target.x != before->target.x);
	CancelStrategyNavigation();
	CHECK_FALSE(IsMouseCaptured());
}

TEST_CASE("W06-017 production held key uses bounded dt and keyup stops desired motion")
{
	DesktopCameraFixture fixture;
	const auto viewport = DesktopViewport();
	const Backend::KeyboardFocus focus{false, false, true};
	const auto before = GetStrategyCameraState(1.2f)->target;
	REQUIRE(HandleStrategyKeyDown({U'W'}, true, false, focus, viewport));
	CHECK(GetStrategyHeldKeys() == 1);
	CHECK(AdvanceStrategyNavigation(1.0, true, focus, viewport) == Approx(0.05));
	CHECK(GetStrategyCameraState(1.2f)->target.x != before.x);
	HandleStrategyKeyUp(U'W');
	CHECK(GetStrategyHeldKeys() == 0);
	const auto stopped = GetStrategyCameraState(1.2f)->target;
	AdvanceStrategyNavigation(0.05, true, focus, viewport);
	CHECK(GetStrategyCameraState(1.2f)->target.x == stopped.x);
	CHECK(GetStrategyCameraState(1.2f)->target.z == stopped.z);
	const auto presented = GetStrategyPresentationCamera(1.2f);
	REQUIRE(presented.has_value());
	CHECK(presented->target.x != stopped.x);
	for (double invalid : {double(NAN), -1.0, std::numeric_limits<double>::infinity()}) {
		CHECK(AdvanceStrategyNavigation(invalid, true, focus, viewport) == 0);
		CHECK(GetStrategyCameraState(1.2f)->target.x == stopped.x);
		CHECK(GetStrategyPresentationCamera(1.2f)->target.x == presented->target.x);
	}
}

TEST_CASE("W06-017 production focus shift geometry and generation cancel held input")
{
	for (int reason = 0; reason < 6; ++reason) {
		DesktopCameraFixture fixture;
		auto viewport = DesktopViewport();
		Backend::KeyboardFocus focus{false, false, true};
		REQUIRE(HandleStrategyKeyDown({U'W'}, true, false, focus, viewport));
		REQUIRE(HandleStrategyPointer(StrategyPointerAction::RotateBegin, {400, 290}, viewport, {Backend::PointerConsumer::World}));
		bool shift = true;
		if (reason == 0) focus.edit_box_focused = true;
		if (reason == 1) focus.modal_open = true;
		if (reason == 2) focus.viewport_active = false;
		if (reason == 3) shift = false;
		if (reason == 4) ++viewport.extent.drawable_width;
		if (reason == 5) ++viewport.generation;
		const auto before = GetStrategyCameraState(1.2f)->target;
		AdvanceStrategyNavigation(0.05, shift, focus, viewport);
		CHECK_FALSE(IsMouseCaptured());
		CHECK(GetStrategyCameraState(1.2f)->target.x == before.x);
		focus = {false, false, true};
		CHECK_FALSE(HandleStrategyKeyDown({U'W'}, true, true, focus, viewport));
		AdvanceStrategyNavigation(0.05, true, focus, viewport);
		CHECK(GetStrategyCameraState(1.2f)->target.x == before.x);
	}
}

TEST_CASE("W44 initial strategy camera targets actual terrain instead of theoretical maximum height")
{
	DesktopCameraFixture fixture;
	const auto camera=GetStrategyCameraState(1.2f);REQUIRE(camera);
	CHECK(camera->target.y==0);
}
TEST_CASE("W06-017 viewport origin subtraction and HiDPI do not change pan")
{
	std::optional<Vec3> reference;
	for (double scale : {1.0, 1.5, 2.0}) {
		for (bool offset : {false, true}) {
			DesktopCameraFixture fixture;
			auto viewport = DesktopViewport();
			viewport.extent.drawable_width = uint32_t(800 * scale);
			viewport.extent.drawable_height = uint32_t(600 * scale);
			if (!offset) { viewport.logical.left = 0; viewport.logical.top = 0; }
			const Backend::LogicalPoint point{double(viewport.logical.left + 300), double(viewport.logical.top + 250)};
			REQUIRE(HandleStrategyPointer(StrategyPointerAction::PanBegin, point, viewport, {Backend::PointerConsumer::World}));
			REQUIRE(HandleStrategyPointer(StrategyPointerAction::Drag, {point.x + 20, point.y + 10}, viewport, {Backend::PointerConsumer::World}));
			const auto target = GetStrategyCameraState(1.2f)->target;
			if (!reference) reference = target;
			CHECK(target.x == Approx(reference->x).margin(0.002));
			CHECK(target.z == Approx(reference->z).margin(0.002));
		}
	}
}

TEST_CASE("W06-017 pointer navigation does not require Shift")
{
	DesktopCameraFixture fixture;
	const auto viewport = DesktopViewport();
	REQUIRE(HandleStrategyPointer(StrategyPointerAction::PanBegin, {400, 290}, viewport, {Backend::PointerConsumer::World}));
	AdvanceStrategyNavigation(0.016, false, {false, false, true}, viewport);
	CHECK(IsMouseCaptured());
	CHECK(HandleStrategyPointer(StrategyPointerAction::Drag, {420, 300}, viewport, {Backend::PointerConsumer::World}));
}

TEST_CASE("W06-017 frame snapshot binds immutable pose and viewport generation")
{
	DesktopCameraFixture fixture;
	auto viewport = DesktopViewport();
	const auto snapshot = GetStrategyFrameCamera(viewport);
	REQUIRE(snapshot.has_value());
	CHECK(snapshot->viewport.generation == 7);
	CHECK(snapshot->viewport.logical.left == 100);
	CHECK(snapshot->position.y > snapshot->camera.target.y);
	const auto position = snapshot->position;
	REQUIRE(HandleStrategyPointer(StrategyPointerAction::Wheel, {450, 300}, viewport, {Backend::PointerConsumer::World}, 1));
	AdvanceStrategyNavigation(0.05, false, {false, false, true}, viewport);
	CHECK(snapshot->position.x == position.x);
	CHECK(snapshot->position.y == position.y);
	for (int invalid = 0; invalid < 3; ++invalid) {
		auto changed = viewport;
		if (invalid == 0) changed.generation = 0;
		if (invalid == 1) changed.logical.width = 0;
		if (invalid == 2) changed.extent.drawable_height = 0;
		CHECK_FALSE(GetStrategyFrameCamera(changed).has_value());
	}
	SetRendererAvailable(false);
	CHECK_FALSE(GetStrategyFrameCamera(viewport).has_value());
}

TEST_CASE("W06-017 production honors disabled smoothing setting")
{
	DesktopCameraFixture fixture;
	_settings_client.gui.world3d_camera_smoothing = false;
	const auto viewport = DesktopViewport();
	REQUIRE(HandleStrategyPointer(StrategyPointerAction::Wheel, {450, 300}, viewport, {Backend::PointerConsumer::World}, 1));
	AdvanceStrategyNavigation(0.016, false, {false, false, true}, viewport);
	const auto desired = GetStrategyCameraState(1.2f);
	const auto presented = GetStrategyPresentationCamera(1.2f);
	REQUIRE(desired.has_value());
	REQUIRE(presented.has_value());
	CHECK(presented->distance == desired->distance);
	CHECK(presented->target.x == desired->target.x);
	CHECK(presented->target.z == desired->target.z);
}

TEST_CASE("W06-017 strategy probe requires distinct mode and absolute output")
{
	CHECK(World3DStrategyProbeAdmission("strategy-v1", "/Volumes/PROJECTS_FILES/SOURCE_CODE/OpenTTD-3D/build/W06-017/desktop"));
	for (std::string_view mode : {"", "desktop-v1", "pointer-review-v1", "strategy-v2"}) CHECK_FALSE(World3DStrategyProbeAdmission(mode, "/output"));
	CHECK_FALSE(World3DStrategyProbeAdmission("strategy-v1", ""));
	CHECK_FALSE(World3DStrategyProbeAdmission("strategy-v1", "relative/output"));
	CHECK_FALSE(World3DStrategyProbeAdmission("strategy-v1", "/"));
}

TEST_CASE("W06-017 strategy clock retains wall elapsed across focus gaps")
{
	REQUIRE(World3DStrategyProbeElapsed(100, 160.25).has_value());
	CHECK(*World3DStrategyProbeElapsed(100, 160.25) == 60.25);
	CHECK(*World3DStrategyProbeElapsed(100, 100) == 0);
	for (auto times : {std::array<double, 2>{NAN, 160}, {100, NAN}, {100, 99}, {100, std::numeric_limits<double>::infinity()}}) {
		CHECK_FALSE(World3DStrategyProbeElapsed(times[0], times[1]).has_value());
	}
}

TEST_CASE("W06-017 recorder preserves channels orientation and letterbox on resize")
{
	const std::array<uint8_t, 8> rgba{255, 0, 0, 255, 0, 0, 255, 255};
	std::array<uint8_t, 80> bgra;
	bgra.fill(77);
	REQUIRE(World3DStrategyCopyBgra(rgba, 2, 1, bgra, 4, 4, 20));
	for (size_t y = 0; y < 4; ++y) {
		for (size_t x = 0; x < 4; ++x) {
			const size_t i = y * 20 + x * 4;
			CHECK(bgra[i] == ((y == 1 || y == 2) && x >= 2 ? 255 : 0));
			CHECK(bgra[i + 1] == 0);
			CHECK(bgra[i + 2] == ((y == 1 || y == 2) && x < 2 ? 255 : 0));
			CHECK(bgra[i + 3] == 255);
		}
		CHECK(bgra[y * 20 + 16] == 77);
	}
	const std::array<uint8_t, 8> vertical{1, 2, 3, 255, 4, 5, 6, 255};
	std::array<uint8_t, 8> output{};
	REQUIRE(World3DStrategyCopyBgra(vertical, 1, 2, output, 1, 2, 4));
	CHECK(output == std::array<uint8_t, 8>{3, 2, 1, 255, 6, 5, 4, 255});
	CHECK_FALSE(World3DStrategyCopyBgra(rgba, 0, 1, bgra, 4, 4, 20));
	CHECK_FALSE(World3DStrategyCopyBgra(rgba, 2, 2, bgra, 4, 4, 20));
	CHECK_FALSE(World3DStrategyCopyBgra(rgba, 2, 1, bgra, 4, 4, 15));
}
