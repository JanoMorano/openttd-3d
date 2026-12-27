/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_LAUNCH_PROFILE_H
#define WORLD3D_FRONTEND_LAUNCH_PROFILE_H
#include "../backend/result.h"
#include <filesystem>
#include <optional>
#include <string>

namespace World3D::Frontend {
struct LaunchProfile { std::string pack_id, renderer_profile; bool original_gui = false; };
inline constexpr std::string_view LAUNCH_PROFILE_PATH = "Resources/World3D/frontend-v2.json";
Backend::Result<LaunchProfile> ParseLaunchProfile(std::string_view text);
/** No installed profile and no explicit request selects the separate Classic reference. */
Backend::Result<std::optional<LaunchProfile>> SelectLaunchProfile(const std::filesystem::path &executable, bool requested);
Backend::Status ActivateLaunchProfile(LaunchProfile profile);
const std::optional<LaunchProfile> &ActiveLaunchProfile();
bool AdmitClassicIntro();
uint64_t ClassicIntroPresentations();
void RecordLaunchFailure(std::string_view message);
bool LaunchFailed();
}
#endif
