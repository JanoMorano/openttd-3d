/* Renderer-neutral data for the macOS candidate package closure. */
#ifndef WORLD3D_CANDIDATE_PACKAGE_H
#define WORLD3D_CANDIDATE_PACKAGE_H

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace World3D {

struct CandidatePackageClosure {
	std::filesystem::path bridge_library;
	std::filesystem::path renderer_plugin;
	std::filesystem::path hlms_media_root;
	std::filesystem::path pbs_disk_cache;
	std::filesystem::path unlit_disk_cache;
	std::vector<std::filesystem::path> hlms_media;
};

bool ValidateCandidatePackage(std::string_view executable, std::string_view expected_profile, CandidatePackageClosure &result, std::string &error);

/* Temporary compatibility overload until the runtime owner supplies its selected profile. */
inline bool ValidateCandidatePackage(std::string_view, CandidatePackageClosure &result, std::string &error)
{
	result = {};
	error = "candidate profile must be explicit";
	return false;
}

} // namespace World3D

#endif
