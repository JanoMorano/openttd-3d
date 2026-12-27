/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */

/** @file win32_candidate_package.cpp Finds the renderer's files in the Windows package. */

#include "../stdafx.h"
#include "cocoa/world3d_candidate_package.h"
#include "../world3d/package_root.h"

#include "../safeguards.h"

namespace World3D {

/**
 * The engine is part of the program here, so only its shader templates have to
 * be present. The program path stands in for the library paths of the bundle.
 */
bool ValidateCandidatePackage(std::string_view executable, std::string_view expected_profile, CandidatePackageClosure &result, std::string &error)
{
	result = {};
	error.clear();
	if (expected_profile != "release") {
		error = "the Windows package holds the release profile only";
		return false;
	}

	PackageRootResolver root;
	if (!PackageRootResolver::FromExecutable(executable, root, error)) return false;
	CandidatePackageClosure closure;
	for (const char *relative : {
			"Resources/Media/Hlms/Common/HLSL/CrossPlatformSettings_piece_all.hlsl",
			"Resources/Media/Hlms/Pbs/HLSL/PixelShader_ps.hlsl",
			"Resources/Media/Hlms/Pbs/HLSL/VertexShader_vs.hlsl",
			"Resources/Media/Hlms/Unlit/HLSL/PixelShader_ps.hlsl",
			"Resources/Media/Hlms/Unlit/HLSL/VertexShader_vs.hlsl"}) {
		std::filesystem::path file;
		if (!root.Resolve(relative, file, error)) {
			error = std::string(relative) + ": " + error;
			return false;
		}
		closure.hlms_media.push_back(std::move(file));
	}
	closure.bridge_library = closure.renderer_plugin = std::filesystem::path(std::string(executable));
	closure.hlms_media_root = closure.hlms_media.front().parent_path().parent_path().parent_path().parent_path();
	result = std::move(closure);
	return true;
}

} // namespace World3D
