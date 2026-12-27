/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file resource_locator.h Renderer-neutral lookup of the packaged World3D backend media. */

#ifndef WORLD3D_RESOURCE_LOCATOR_H
#define WORLD3D_RESOURCE_LOCATOR_H

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace World3D {

/** Where a media root was found. */
enum class ResourceSource {
	Override, ///< Explicit development override (command line).
	Installed, ///< One of OpenTTD's installed data search paths.
	Bundle, ///< The application bundle's resources.
};

/** Candidate roots, in the order the locator consults them. */
struct ResourceLocatorInputs {
	std::optional<std::filesystem::path> override_media; ///< Media directory given explicitly for development; used alone when set.
	std::vector<std::filesystem::path> installed_data; ///< OpenTTD data directories; each is probed at <dir>/World3D/Media.
	std::optional<std::filesystem::path> bundle_resources; ///< Bundle resources directory; probed at <dir>/World3D/Media.
};

/** A validated media root. */
struct ResourceLocation {
	std::filesystem::path media_root; ///< Directory containing World3DMedia.manifest.
	ResourceSource source; ///< Which input it came from.
	size_t files; ///< Number of media files the manifest lists.
};

/**
 * Finds the backend media root without consulting the current directory.
 *
 * Order: the explicit override, then each installed data path, then the bundle
 * resources. Every path must be absolute; a relative path is an error rather
 * than something resolved against the working directory. A root is accepted
 * only when its World3DMedia.manifest is well formed and every listed file is a
 * regular, non-symlinked file inside the root. An explicit override that fails
 * validation is an error; the locator never silently falls back from it.
 */
class ResourceLocator {
public:
	static bool Locate(const ResourceLocatorInputs &inputs, ResourceLocation &result, std::string &error);
	static bool Validate(const std::filesystem::path &media_root, size_t &files, std::string &error);
};

/** The media directory below an installed data path or bundle resources directory. */
inline constexpr const char *MEDIA_SUBDIRECTORY = "World3D/Media";
/** The manifest file name inside a media root. */
inline constexpr const char *MEDIA_MANIFEST = "World3DMedia.manifest";

} // namespace World3D

#endif /* WORLD3D_RESOURCE_LOCATOR_H */
