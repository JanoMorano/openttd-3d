/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_resource_locator.cpp Tests for the World3D backend media resource locator (W03-008). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../core/format.hpp"
#include "../world3d/resource_locator.h"

#include <fstream>
#include <random>

#include "../safeguards.h"

namespace fs = std::filesystem;
using World3D::ResourceLocation;
using World3D::ResourceLocator;
using World3D::ResourceLocatorInputs;
using World3D::ResourceSource;

namespace {

/** A unique scratch directory below the system temporary directory, removed on destruction. */
struct Scratch {
	fs::path root;

	Scratch()
	{
		std::random_device random;
		this->root = fs::temp_directory_path() / fmt::format("w03-008-locator-{}-{}", random(), random());
		fs::create_directories(this->root);
	}

	~Scratch()
	{
		std::error_code ec;
		fs::remove_all(this->root, ec);
	}
};

void WriteFile(const fs::path &path, std::string_view content)
{
	fs::create_directories(path.parent_path());
	std::ofstream(path, std::ios::binary) << content;
}

/** Writes a well-formed two-file media tree at <base>/World3D/Media and returns the media root. */
fs::path MakeMedia(const fs::path &base, std::string_view marker = "media")
{
	const fs::path media = base / World3D::MEDIA_SUBDIRECTORY;
	WriteFile(media / "Hlms/Common/Metal/Common_piece.metal", marker);
	WriteFile(media / "Hlms/Pbs/Any/Main/Pbs_piece.any", marker);
	WriteFile(media / World3D::MEDIA_MANIFEST,
		"WORLD3D-BACKEND-MEDIA 1\n"
		"backend ogre-next 3.0.0 75643c3997f5b6d2aa1d7bd8400b9be6736d9908\n"
		"lock 0000000000000000000000000000000000000000000000000000000000000000\n"
		"profile 0000000000000000000000000000000000000000000000000000000000000000\n"
		"count 2\n"
		"Hlms/Common/Metal/Common_piece.metal 1111111111111111111111111111111111111111111111111111111111111111\n"
		"Hlms/Pbs/Any/Main/Pbs_piece.any 2222222222222222222222222222222222222222222222222222222222222222\n");
	return media;
}

} // namespace

TEST_CASE("World3D resource locator accepts a valid bundle package")
{
	Scratch scratch;
	const fs::path resources = scratch.root / "OpenTTD.app/Contents/Resources";
	const fs::path media = MakeMedia(resources);

	ResourceLocation location{};
	std::string error;
	REQUIRE(ResourceLocator::Locate({std::nullopt, {}, resources}, location, error));
	CHECK(location.media_root == media);
	CHECK(location.source == ResourceSource::Bundle);
	CHECK(location.files == 2);
}

TEST_CASE("World3D resource locator prefers the explicit override, then installed data, then the bundle")
{
	Scratch scratch;
	const fs::path override_media = MakeMedia(scratch.root / "override");
	const fs::path installed = scratch.root / "installed";
	const fs::path installed_media = MakeMedia(installed);
	const fs::path resources = scratch.root / "bundle";
	MakeMedia(resources);

	ResourceLocation location{};
	std::string error;
	REQUIRE(ResourceLocator::Locate({override_media, {installed}, resources}, location, error));
	CHECK(location.source == ResourceSource::Override);
	CHECK(location.media_root == override_media);

	REQUIRE(ResourceLocator::Locate({std::nullopt, {installed}, resources}, location, error));
	CHECK(location.source == ResourceSource::Installed);
	CHECK(location.media_root == installed_media);

	/* An invalid installed path is skipped in favour of the next candidate. */
	REQUIRE(ResourceLocator::Locate({std::nullopt, {scratch.root / "absent", installed}, resources}, location, error));
	CHECK(location.source == ResourceSource::Installed);
}

TEST_CASE("World3D resource locator never falls back from an invalid explicit override")
{
	Scratch scratch;
	const fs::path resources = scratch.root / "bundle";
	MakeMedia(resources);

	ResourceLocation location{};
	std::string error;
	CHECK_FALSE(ResourceLocator::Locate({scratch.root / "missing-override", {}, resources}, location, error));
	CHECK(error.find("explicit World3D media override is invalid") != std::string::npos);
}

TEST_CASE("World3D resource locator reports every missing path")
{
	Scratch scratch;
	ResourceLocation location{};
	std::string error;
	CHECK_FALSE(ResourceLocator::Locate({std::nullopt, {scratch.root / "one", scratch.root / "two"}, scratch.root / "bundle"}, location, error));
	CHECK(error.find("no valid World3D media found") != std::string::npos);
	CHECK(error.find((scratch.root / "one").string()) != std::string::npos);
	CHECK(error.find((scratch.root / "two").string()) != std::string::npos);
	CHECK(error.find((scratch.root / "bundle").string()) != std::string::npos);

	CHECK_FALSE(ResourceLocator::Locate({}, location, error));
	CHECK(error == "no World3D media location was provided");
}

TEST_CASE("World3D resource locator handles paths with spaces and non-ASCII characters")
{
	Scratch scratch;
	const fs::path resources = scratch.root / "Hra s mezerami" / "Železnice 3D – Ünïcödé 鉄道.app" / "Contents" / "Resources";
	const fs::path media = MakeMedia(resources);

	ResourceLocation location{};
	std::string error;
	REQUIRE(ResourceLocator::Locate({std::nullopt, {}, resources}, location, error));
	CHECK(location.media_root == media);

	REQUIRE(ResourceLocator::Locate({media, {}, std::nullopt}, location, error));
	CHECK(location.source == ResourceSource::Override);
}

TEST_CASE("World3D resource locator never resolves relative paths against the current directory")
{
	Scratch scratch;
	MakeMedia(scratch.root / "relative");
	const fs::path previous = fs::current_path();
	fs::current_path(scratch.root);

	ResourceLocation location{};
	std::string error;
	const bool installed = ResourceLocator::Locate({std::nullopt, {fs::path("relative")}, std::nullopt}, location, error);
	const std::string installed_error = error;
	const bool overridden = ResourceLocator::Locate({fs::path("relative") / World3D::MEDIA_SUBDIRECTORY, {}, std::nullopt}, location, error);
	fs::current_path(previous);

	CHECK_FALSE(installed);
	CHECK(installed_error.find("relative path rejected") != std::string::npos);
	CHECK_FALSE(overridden);
	CHECK(error.find("relative path rejected") != std::string::npos);
}

TEST_CASE("World3D resource locator rejects damaged media trees")
{
	Scratch scratch;
	size_t files = 0;
	std::string error;

	const fs::path missing_file = MakeMedia(scratch.root / "missing-file");
	fs::remove(missing_file / "Hlms/Pbs/Any/Main/Pbs_piece.any");
	CHECK_FALSE(ResourceLocator::Validate(missing_file, files, error));
	CHECK(error.find("missing, empty or not a regular file") != std::string::npos);

	const fs::path wrong_count = MakeMedia(scratch.root / "wrong-count");
	WriteFile(wrong_count / World3D::MEDIA_MANIFEST, "WORLD3D-BACKEND-MEDIA 1\ncount 3\nHlms/Common/Metal/Common_piece.metal 1\n");
	CHECK_FALSE(ResourceLocator::Validate(wrong_count, files, error));
	CHECK(error.find("count does not match") != std::string::npos);

	const fs::path traversal = MakeMedia(scratch.root / "traversal");
	WriteFile(traversal / World3D::MEDIA_MANIFEST, "WORLD3D-BACKEND-MEDIA 1\ncount 1\n../outside.any 1\n");
	CHECK_FALSE(ResourceLocator::Validate(traversal, files, error));
	CHECK(error.find("escapes the media root") != std::string::npos);

	const fs::path symlinked = MakeMedia(scratch.root / "symlinked");
	fs::remove(symlinked / "Hlms/Common/Metal/Common_piece.metal");
	fs::create_symlink(symlinked / "Hlms/Pbs/Any/Main/Pbs_piece.any", symlinked / "Hlms/Common/Metal/Common_piece.metal");
	CHECK_FALSE(ResourceLocator::Validate(symlinked, files, error));
	CHECK(error.find("symlink") != std::string::npos);

	const fs::path header = MakeMedia(scratch.root / "header");
	WriteFile(header / World3D::MEDIA_MANIFEST, "W02-HLMS-MANIFEST 1\ncount 0\n");
	CHECK_FALSE(ResourceLocator::Validate(header, files, error));
	CHECK(error.find("wrong header") != std::string::npos);
}
