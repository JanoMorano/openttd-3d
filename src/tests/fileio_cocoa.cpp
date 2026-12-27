/*
 * This file is part of OpenTTD.
 * OpenTTD is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file fileio_cocoa.cpp Test Cocoa application-bundle binary path handling. */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"
#include "../fileio_func.h"
#include "../fileio_type.h"

#include <filesystem>

extern std::string _config_file;
extern EnumIndexArray<std::string, Searchpath, Searchpath::End> _searchpaths;

TEST_CASE("Cocoa bundle BinaryDir uses the absolute bundle parent")
{
	namespace fs = std::filesystem;
	const fs::path original_cwd = fs::current_path();
	const std::string original_config = _config_file;
	const fs::path root = fs::temp_directory_path() / "openttd-fileio-cocoa-test";
	const fs::path app = root / "Fixture.app";
	const fs::path executable = app / "Contents/MacOS/openttd";
	const fs::path config = root / "portable/openttd.cfg";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(executable.parent_path());
	fs::create_directories(config.parent_path());

	_config_file = config.string();
	DeterminePaths(executable.string(), true);
	CHECK(_searchpaths[Searchpath::BinaryDir] == root.string() + PATHSEP);

	_config_file = original_config;
	fs::current_path(original_cwd);
	fs::remove_all(root, ec);
}

TEST_CASE("Cocoa bundle parsing does not accept app in a parent name")
{
	namespace fs = std::filesystem;
	const fs::path original_cwd = fs::current_path();
	const std::string original_config = _config_file;
	const fs::path root = fs::temp_directory_path() / "openttd-fileio-cocoa-test.app-parent";
	const fs::path executable = root / "not-a-bundle/Contents/MacOS/openttd";
	const fs::path config = root / "portable/openttd.cfg";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(executable.parent_path());
	fs::create_directories(config.parent_path());

	_config_file = config.string();
	DeterminePaths(executable.string(), true);
	CHECK(_searchpaths[Searchpath::BinaryDir] == fs::canonical(executable.parent_path()).string() + PATHSEP);

	_config_file = original_config;
	fs::current_path(original_cwd);
	fs::remove_all(root, ec);
}

TEST_CASE("Cocoa relative bundle path uses the getcwd fallback")
{
	namespace fs = std::filesystem;
	const fs::path original_cwd = fs::current_path();
	const std::string original_config = _config_file;
	const fs::path root = fs::temp_directory_path() / "openttd-fileio-cocoa-relative-test";
	const fs::path app = root / "Fixture.app";
	const fs::path executable = app / "Contents/MacOS/openttd";
	const fs::path config = root / "portable/openttd.cfg";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(executable.parent_path());
	fs::create_directories(config.parent_path());

	fs::current_path(root);
	_config_file = config.string();
	DeterminePaths("Fixture.app/Contents/MacOS/openttd", true);
	CHECK(_searchpaths[Searchpath::BinaryDir] == fs::canonical(executable.parent_path()).string() + PATHSEP);

	_config_file = original_config;
	fs::current_path(original_cwd);
	fs::remove_all(root, ec);
}
