/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file package_root.cpp Renderer-neutral candidate package-root resolver. */

#include "package_root.h"

namespace World3D {

bool PackageRootResolver::FromExecutable(std::string_view executable, PackageRootResolver &result, std::string &error)
{
	std::error_code ec;
	const std::filesystem::path resolved = std::filesystem::canonical(std::filesystem::path(executable), ec);
#if defined(_WIN32)
	/* The Windows package is one folder: resources lie next to the program. */
	if (ec || resolved.filename().empty()) {
		error = "candidate executable does not exist";
		return false;
	}
	result.root = resolved.parent_path();
#else
	if (ec || resolved.filename().empty() || resolved.parent_path().filename() != "MacOS" || resolved.parent_path().parent_path().filename() != "Contents") {
		error = "candidate executable is not inside a bundle Contents/MacOS directory";
		return false;
	}
	result.root = resolved.parent_path().parent_path();
#endif
	return true;
}

bool PackageRootResolver::Resolve(std::string_view relative, std::filesystem::path &result, std::string &error) const
{
	const std::filesystem::path requested(relative);
	if (this->root.empty() || requested.empty() || requested.is_absolute()) {
		error = "package resource path must be non-empty and relative";
		return false;
	}
	std::filesystem::path candidate = this->root;
	for (const std::filesystem::path &component : requested) {
		if (component == "." || component == "..") {
			error = "package resource path traversal rejected";
			return false;
		}
		candidate /= component;
		std::error_code ec;
		if (std::filesystem::is_symlink(std::filesystem::symlink_status(candidate, ec)) || ec) {
			error = "package resource symlink rejected";
			return false;
		}
	}
	std::error_code ec;
	if (!std::filesystem::is_regular_file(candidate, ec) || ec) {
		error = "package resource missing or not a regular file";
		return false;
	}
	result = candidate;
	return true;
}

} // namespace World3D
