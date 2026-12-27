/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "launch_profile.h"
#include "render_guard.h"
#include "../package_root.h"
#include "../../3rdparty/nlohmann/json.hpp"
#include <fstream>
#include <set>
namespace World3D::Frontend {
namespace {
std::optional<LaunchProfile> active_profile;
std::atomic<uint64_t> intro_presentations{0};
std::atomic<bool> launch_failed{false};
Backend::Error InvalidProfile() { return {Backend::ErrorCategory::InvalidData, "V2 frontend profile is malformed, unsupported or exceeds 4096 bytes"}; }
}

Backend::Result<LaunchProfile> ParseLaunchProfile(std::string_view text)
{
	if (text.empty() || text.size() > 4096 || text.find('\0') != std::string_view::npos) return InvalidProfile();
	try {
		std::set<std::string> keys;
		const auto data = nlohmann::json::parse(text, [&](int depth, nlohmann::json::parse_event_t event, nlohmann::json &value) {
			if (depth > 1 || (event == nlohmann::json::parse_event_t::key && !keys.insert(value.get<std::string>()).second))
				throw std::runtime_error("nested or duplicate V2 profile field");
			return true;
		});
		if (!data.is_object() || data.size() != 4 || !data.contains("schema_version") || !data.contains("frontend") ||
			!data.contains("pack_id") || !data.contains("renderer_profile") || !data["schema_version"].is_number_integer() ||
			data["schema_version"] != 1 || (data["frontend"] != "voxel-native-v2" && data["frontend"] != "original-ui-voxel-world") || data["pack_id"] != "m1" ||
			(data["renderer_profile"] != "debug" && data["renderer_profile"] != "release")) return InvalidProfile();
		return LaunchProfile{data["pack_id"].get<std::string>(), data["renderer_profile"].get<std::string>(), data["frontend"] == "original-ui-voxel-world"};
	} catch (const std::exception &) { return InvalidProfile(); }
}

Backend::Result<std::optional<LaunchProfile>> SelectLaunchProfile(const std::filesystem::path &executable, bool requested)
{
	PackageRootResolver root; std::string error;
	if (!PackageRootResolver::FromExecutable(executable.string(), root, error)) {
		if (!requested) return std::optional<LaunchProfile>{};
		return Backend::Error(Backend::ErrorCategory::MissingResource, "V2 requires a packaged native executable and frontend-v2.json");
	}
	std::error_code ec;
#if defined(_WIN32)
	const auto candidate = std::filesystem::canonical(executable, ec).parent_path() / LAUNCH_PROFILE_PATH;
#else
	const auto candidate = std::filesystem::canonical(executable, ec).parent_path().parent_path() / LAUNCH_PROFILE_PATH;
#endif
	const auto status = std::filesystem::symlink_status(candidate, ec);
	if (status.type() == std::filesystem::file_type::not_found && (!ec || ec == std::errc::no_such_file_or_directory)) {
		// This existing file is reserved for the V2 distribution. Its loss of
		// activation data must not turn a damaged V2 package into Classic.
		std::error_code marker_error;
		const auto marker = std::filesystem::symlink_status(candidate.parent_path()/"package-manifest.json", marker_error);
		const bool unbranded = marker.type() == std::filesystem::file_type::not_found &&
			(!marker_error || marker_error == std::errc::no_such_file_or_directory);
		if (!requested && unbranded) return std::optional<LaunchProfile>{};
		return Backend::Error(Backend::ErrorCategory::MissingResource, "V2 frontend-v2.json is missing");
	}
	std::filesystem::path profile;
	if (ec || !root.Resolve(LAUNCH_PROFILE_PATH, profile, error)) return Backend::Error(Backend::ErrorCategory::InvalidData, "V2 profile is unreadable, linked or outside the package");
	std::ifstream input(profile, std::ios::binary);
	std::array<char, 4097> bytes{}; input.read(bytes.data(), bytes.size());
	if (input.bad()) return Backend::Error(Backend::ErrorCategory::MissingResource, "V2 profile read failed");
	const auto parsed = ParseLaunchProfile(std::string_view(bytes.data(), size_t(input.gcount())));
	if (!parsed) return parsed.GetError();
	return std::optional<LaunchProfile>{parsed.Value()};
}

Backend::Status ActivateLaunchProfile(LaunchProfile profile)
{
	if (active_profile || profile.pack_id != "m1" || (profile.renderer_profile != "debug" && profile.renderer_profile != "release"))
		return Backend::Failure(Backend::ErrorCategory::InvalidData, "V2 launch profile is invalid or already selected");
	active_profile = std::move(profile);
	return ProcessRenderGuard().EnableVoxelMode(active_profile->original_gui);
}
const std::optional<LaunchProfile> &ActiveLaunchProfile() { return active_profile; }
bool AdmitClassicIntro() { ++intro_presentations; return !ProcessRenderGuard().VoxelUiEnabled(); }
uint64_t ClassicIntroPresentations() { return intro_presentations.load(); }
void RecordLaunchFailure(std::string_view message) { launch_failed.store(true); std::fprintf(stderr, "V2 frontend: %.*s\n", int(std::min<size_t>(message.size(), 4096)), message.data()); }
bool LaunchFailed() { return launch_failed.load(); }
}
