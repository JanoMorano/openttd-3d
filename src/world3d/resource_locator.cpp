/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file resource_locator.cpp Renderer-neutral lookup of the packaged World3D backend media. */

#include "resource_locator.h"

#include <charconv>
#include <fstream>

namespace World3D {

namespace {

/** Checks one manifest-relative path: relative, no traversal, regular and not a symlink at any level. */
bool CheckEntry(const std::filesystem::path &root, const std::string &relative, std::string &error)
{
	const std::filesystem::path requested(relative);
	if (requested.empty() || requested.is_absolute()) {
		error = "manifest entry is not a relative path: " + relative;
		return false;
	}
	std::filesystem::path candidate = root;
	for (const std::filesystem::path &component : requested) {
		if (component == "." || component == "..") {
			error = "manifest entry escapes the media root: " + relative;
			return false;
		}
		candidate /= component;
		std::error_code ec;
		const std::filesystem::file_status status = std::filesystem::symlink_status(candidate, ec);
		if (status.type() == std::filesystem::file_type::not_found) break;
		if (std::filesystem::is_symlink(status) || ec) {
			error = "manifest entry is a symlink or unreadable: " + relative;
			return false;
		}
	}
	std::error_code ec;
	if (!std::filesystem::is_regular_file(candidate, ec) || ec || std::filesystem::file_size(candidate, ec) == 0 || ec) {
		error = "manifest entry is missing, empty or not a regular file: " + relative;
		return false;
	}
	return true;
}

/** Validates one absolute candidate and records it; returns false with a reason otherwise. */
bool TryRoot(const std::filesystem::path &media_root, ResourceSource source, ResourceLocation &result, std::string &reason)
{
	if (!media_root.is_absolute()) {
		reason = "relative path rejected (the current directory is never consulted): " + media_root.string();
		return false;
	}
	size_t files = 0;
	if (!ResourceLocator::Validate(media_root, files, reason)) return false;
	result = ResourceLocation{media_root, source, files};
	return true;
}

} // namespace

bool ResourceLocator::Validate(const std::filesystem::path &media_root, size_t &files, std::string &error)
{
	std::error_code ec;
	if (!std::filesystem::is_directory(media_root, ec) || ec) {
		error = "media root is not a directory: " + media_root.string();
		return false;
	}
	std::ifstream manifest(media_root / MEDIA_MANIFEST);
	std::string line;
	if (!manifest.is_open() || !std::getline(manifest, line) || line != "WORLD3D-BACKEND-MEDIA 1") {
		error = "media manifest missing or has a wrong header in " + media_root.string();
		return false;
	}
	long declared = -1;
	size_t present = 0;
	while (std::getline(manifest, line)) {
		if (line.empty() || line.starts_with("backend ") || line.starts_with("lock ") || line.starts_with("profile ")) continue;
		if (line.starts_with("count ")) {
			const char *first = line.data() + 6;
			const char *last = line.data() + line.size();
			const auto [end, status] = std::from_chars(first, last, declared);
			if (status != std::errc{} || end != last) declared = -1;
			continue;
		}
		const size_t separator = line.rfind(' ');
		if (separator == std::string::npos || separator == 0) {
			error = "malformed manifest entry in " + media_root.string();
			return false;
		}
		if (!CheckEntry(media_root, line.substr(0, separator), error)) return false;
		present++;
	}
	if (declared <= 0 || static_cast<size_t>(declared) != present) {
		error = "media manifest count does not match its entries in " + media_root.string();
		return false;
	}
	files = present;
	return true;
}

bool ResourceLocator::Locate(const ResourceLocatorInputs &inputs, ResourceLocation &result, std::string &error)
{
	if (inputs.override_media.has_value()) {
		std::string reason;
		if (TryRoot(*inputs.override_media, ResourceSource::Override, result, reason)) return true;
		error = "explicit World3D media override is invalid: " + reason;
		return false;
	}

	std::string tried;
	auto attempt = [&](const std::filesystem::path &base, ResourceSource source) {
		std::string reason;
		if (!base.is_absolute()) {
			reason = "relative path rejected (the current directory is never consulted): " + base.string();
		} else if (TryRoot(base / MEDIA_SUBDIRECTORY, source, result, reason)) {
			return true;
		}
		tried += "\n  " + reason;
		return false;
	};
	for (const std::filesystem::path &base : inputs.installed_data) {
		if (attempt(base, ResourceSource::Installed)) return true;
	}
	if (inputs.bundle_resources.has_value() && attempt(*inputs.bundle_resources, ResourceSource::Bundle)) return true;

	error = tried.empty() ? "no World3D media location was provided" : "no valid World3D media found; tried:" + tried;
	return false;
}

} // namespace World3D
