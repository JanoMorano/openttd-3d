/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file package_root.h Renderer-neutral candidate package-root resolver. */

#ifndef WORLD3D_PACKAGE_ROOT_H
#define WORLD3D_PACKAGE_ROOT_H

#include <filesystem>
#include <string>
#include <string_view>

namespace World3D {

/** Resolves only regular, relative files below an app bundle's Contents directory. */
class PackageRootResolver {
public:
	static bool FromExecutable(std::string_view executable, PackageRootResolver &result, std::string &error);
	bool Resolve(std::string_view relative, std::filesystem::path &result, std::string &error) const;

private:
	std::filesystem::path root;
};

} // namespace World3D

#endif /* WORLD3D_PACKAGE_ROOT_H */
