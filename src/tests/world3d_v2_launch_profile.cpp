/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/frontend/launch_profile.h"
#include <fstream>
using namespace World3D::Frontend;
namespace {
constexpr std::string_view VALID = R"({"schema_version":1,"frontend":"voxel-native-v2","pack_id":"m1","renderer_profile":"release"})";
struct Fixture {
	std::filesystem::path root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() /
		"build/v2/W35-006/tmp" / ("profile-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
	std::filesystem::path exe = root / "Test.app/Contents/MacOS/openttd";
	std::filesystem::path profile = root / "Test.app/Contents" / LAUNCH_PROFILE_PATH;
	Fixture() { std::filesystem::create_directories(exe.parent_path()); std::filesystem::create_directories(profile.parent_path()); std::ofstream(exe) << "fixture"; }
	~Fixture() { std::error_code ignored; std::filesystem::remove_all(root, ignored); }
	void Write(std::string_view value) { std::ofstream(profile) << value; }
};
}

TEST_CASE("W35-006 profile admits the bounded M1 identity")
{
	const auto profile = ParseLaunchProfile(VALID); REQUIRE(profile);
	CHECK(profile.Value().pack_id == "m1"); CHECK(profile.Value().renderer_profile == "release");
}

TEST_CASE("W39-001 explicit original GUI profile selects only the GUI policy")
{
	const auto profile = ParseLaunchProfile(R"({"schema_version":1,"frontend":"original-ui-voxel-world","pack_id":"m1","renderer_profile":"release"})");
	REQUIRE(profile); CHECK(profile.Value().original_gui);
	const auto old = ParseLaunchProfile(VALID); REQUIRE(old); CHECK_FALSE(old.Value().original_gui);
	Fixture files; files.Write(R"({"schema_version":1,"frontend":"original-ui-voxel-world","pack_id":"m1","renderer_profile":"release"})");
	const auto installed = SelectLaunchProfile(files.exe, false);
	REQUIRE(installed); REQUIRE(installed.Value()); CHECK(installed.Value()->original_gui);
}

TEST_CASE("W35-006 malformed unknown duplicate nested and oversized profiles reject")
{
	for (auto text : {"", "[]", "{}", "null", "{", "{}{}",
		R"({"schema_version":true,"frontend":"voxel-native-v2","pack_id":"m1","renderer_profile":"release"})",
		R"({"schema_version":2,"frontend":"voxel-native-v2","pack_id":"m1","renderer_profile":"release"})",
		R"({"schema_version":1,"frontend":"classic","pack_id":"m1","renderer_profile":"release"})",
		R"({"schema_version":1,"frontend":"voxel-native-v2","pack_id":"m1","renderer_profile":"other"})",
		R"({"schema_version":1,"schema_version":1,"frontend":"voxel-native-v2","pack_id":"m1","renderer_profile":"release"})",
		R"({"schema_version":1,"frontend":"voxel-native-v2","pack_id":{"path":"m1"},"renderer_profile":"release"})",
		R"({"schema_version":1,"frontend":"voxel-native-v2","pack_id":"m1","renderer_profile":"release","extra":0})"}) CHECK_FALSE(ParseLaunchProfile(text));
	CHECK_FALSE(ParseLaunchProfile(std::string(4097, ' ')));
	CHECK_FALSE(ParseLaunchProfile(std::string(VALID) + std::string("\0extra", 6)));
}

TEST_CASE("W35-006 pack identifiers cannot become paths or unknown M1 packs")
{
	for (const auto id : {"", "../m1", "/m1", "a/b", "a\\b", "m1%2f", "other", "M1"}) {
		auto text = std::string(VALID); text.replace(text.find("\"m1\""), 4, "\"" + std::string(id) + "\"");
		CHECK_FALSE(ParseLaunchProfile(text));
	}
}

TEST_CASE("W35-006 absent unrequested profile preserves Classic but explicit V2 fails")
{
	Fixture files;
	const auto classic = SelectLaunchProfile(files.exe, false); REQUIRE(classic); CHECK_FALSE(classic.Value());
	CHECK_FALSE(SelectLaunchProfile(files.exe, true));
	const auto outside = SelectLaunchProfile(files.root / "unbundled", false); REQUIRE(outside); CHECK_FALSE(outside.Value());
	CHECK_FALSE(SelectLaunchProfile(files.root / "unbundled", true));
}

TEST_CASE("W35-006 installed profile and developer request select identical V2")
{
	Fixture files; files.Write(VALID);
	for (bool requested : {false, true}) {
		const auto result = SelectLaunchProfile(files.exe, requested); REQUIRE(result); REQUIRE(result.Value());
		CHECK(result.Value()->pack_id == "m1"); CHECK(result.Value()->renderer_profile == "release");
	}
	files.Write("{}"); CHECK_FALSE(SelectLaunchProfile(files.exe, false));
	files.Write(std::string(4097, ' ')); CHECK_FALSE(SelectLaunchProfile(files.exe, false));
}

TEST_CASE("W35-006 installed symlink directory and dangling profile never fall back")
{
	Fixture files;
	std::filesystem::create_symlink(files.root / "absent", files.profile);
	CHECK_FALSE(SelectLaunchProfile(files.exe, false));
	std::filesystem::remove(files.profile);
	std::filesystem::create_directory(files.profile);
	CHECK_FALSE(SelectLaunchProfile(files.exe, false));
}

TEST_CASE("W38-008 existing V2 package marker forbids Classic when its activation profile is lost")
{
	Fixture files;
	const auto marker = files.profile.parent_path()/"package-manifest.json";
	std::ofstream(marker) << R"({"schema_version":1,"kind":"voxel-m1-local-preview"})";
	const auto missing = SelectLaunchProfile(files.exe, false);
	REQUIRE_FALSE(missing); CHECK(missing.GetError().Category() == World3D::Backend::ErrorCategory::MissingResource);
	CHECK(missing.GetError().Message() == "V2 frontend-v2.json is missing");
	files.Write(VALID); const auto valid = SelectLaunchProfile(files.exe, false); REQUIRE(valid); REQUIRE(valid.Value());
	CHECK(valid.Value()->pack_id == "m1");
}

TEST_CASE("W38-008 a dangling existing V2 marker cannot disguise a missing activation profile")
{
	Fixture files; std::filesystem::create_symlink(files.root/"absent", files.profile.parent_path()/"package-manifest.json");
	CHECK_FALSE(SelectLaunchProfile(files.exe, false));
}

#if defined(WORLD3D_V2_LAUNCH_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include "../openttd.h"
#include "../map_func.h"
#include "../window_func.h"
#include "../window_type.h"
#include "../video/cocoa/cocoa_v.h"
#include "../world3d/frontend/render_guard.h"
#include "../world3d/snapshot/openttd_snapshot_runtime.h"
#include <thread>

namespace {
void NativeBoot(bool requested, bool classic = false)
{
	const char *scratch = std::getenv("TMPDIR"); REQUIRE(scratch);
	std::vector<std::string> values{[NSBundle.mainBundle.executablePath fileSystemRepresentation],
		"-x", "-Q", "-c", std::string(scratch) + "/native-boot.cfg", "-r", "800x600", "-v", "cocoa:no_threads",
		"-b", "32bpp-simple", "-s", "null", "-m", "null", "-I", "OpenGFX", "-S", "NoSound", "-M", "NoMusic"};
	if (requested) values.emplace_back("--voxel-native");
	std::vector<std::string_view> arguments; for (const auto &value : values) arguments.push_back(value);
	std::atomic<bool> done{false}; bool observed = false, no_map = false, no_gui = false, native = false;
	World3DRuntimeFrameWitness witness{};
	std::thread closer([&] {
		const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
		while (!done.load()) {
			const auto trace = ProcessRenderGuard().Trace();
			if (trace.native_presents >= 3 || (classic && trace.native_ticks >= 3) || (trace.native_ticks > 0 && std::chrono::steady_clock::now() >= deadline)) {
				VideoDriver::GetInstance()->QueueOnMainThread([&] {
					observed = true; no_map = Map::Size() == 0 && !World3D::Snapshot::LatestTickSnapshot();
					no_gui = FindWindowById(WindowClass::MainWindow, 0) == nullptr;
					auto *driver = static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance());
					std::string error;
					native = driver->world3d_frontend != nullptr && driver->world3d_frontend->Resources().GetLastPresentWitness(witness, error);
					HandleExitGameRequest();
				}); return;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	});
	const int result = openttd_main(arguments); done.store(true); closer.join();
	CHECK(result == 0); REQUIRE(observed);
	if (classic) {
		CHECK_FALSE(no_map); CHECK_FALSE(no_gui); CHECK_FALSE(native);
		CHECK_FALSE(ProcessRenderGuard().VoxelEnabled()); CHECK(ClassicIntroPresentations() >= 1);
		CHECK(ProcessRenderGuard().Trace().classic[size_t(ClassicWork::GuiUpload)] > 0);
		return;
	}
	CHECK(no_map); CHECK(no_gui); CHECK(native);
	CHECK(witness.engine == 1); CHECK(witness.native_windows == 1); CHECK(witness.upload_sequence == 0);
	CHECK(witness.present_sequence >= 3); CHECK(ClassicIntroPresentations() == 0);
	CHECK(ProcessRenderGuard().ValidateNativeRun());
}
}
TEST_CASE("native W35-006 installed profile boots original loop without Classic", "[.world3d-native]") { NativeBoot(false); }
TEST_CASE("native W35-006 developer flag boots the same original loop", "[.world3d-native]") { NativeBoot(true); }
TEST_CASE("reference W35-006 absent profile preserves Classic startup", "[.world3d-native]") { NativeBoot(false, true); }

TEST_CASE("native W38-008 missing branded activation profile exits before any Classic startup", "[.world3d-native]")
{
	const std::filesystem::path executable = [NSBundle.mainBundle.executablePath fileSystemRepresentation];
	const auto profile = executable.parent_path().parent_path()/LAUNCH_PROFILE_PATH;
	REQUIRE_FALSE(std::filesystem::exists(profile));
	REQUIRE(std::filesystem::is_regular_file(profile.parent_path()/"package-manifest.json"));
	const std::string value = executable.string();
	std::array<std::string_view, 1> arguments{value}; // Ordinary zero-argument launch, no explicit V2 flag.
	const int result = openttd_main(arguments); const auto trace = ProcessRenderGuard().Trace();
	CHECK(result == 1); CHECK(LaunchFailed()); CHECK(ClassicIntroPresentations() == 0);
	CHECK((trace.classic == std::array<uint64_t,4>{0,0,0,0})); CHECK(trace.native_ticks == 0); CHECK(trace.native_presents == 0);
	CHECK(Map::Size() == 0); CHECK(FindWindowById(WindowClass::MainWindow, 0) == nullptr);
	std::printf("W38-008 game_exit=%d Classic_intro=%llu ticks=%llu presents=%llu\n", result,
		static_cast<unsigned long long>(ClassicIntroPresentations()), static_cast<unsigned long long>(trace.native_ticks), static_cast<unsigned long long>(trace.native_presents));
}
#endif
