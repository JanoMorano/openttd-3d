/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file camera_bookmarks.h Versioned, locale-independent client camera bookmarks. */

#ifndef WORLD3D_MATH_CAMERA_BOOKMARKS_H
#define WORLD3D_MATH_CAMERA_BOOKMARKS_H

#include "camera_state.h"
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <string_view>

namespace World3D {

struct CameraBookmark {
	Vec3 target;
	float yaw, pitch, distance;
};

inline bool IsValidCameraBookmark(const CameraBookmark &bookmark)
{
	return IsFinite(bookmark.target) && std::isfinite(bookmark.yaw) && bookmark.yaw >= 0 && bookmark.yaw < 360 &&
		std::isfinite(bookmark.pitch) && bookmark.pitch >= 20 && bookmark.pitch <= 85 &&
		std::isfinite(bookmark.distance) && bookmark.distance >= 1;
}

inline std::optional<std::string> EncodeCameraBookmark(const CameraBookmark &bookmark)
{
	if (!IsValidCameraBookmark(bookmark)) return std::nullopt;
	std::ostringstream stream;
	stream.imbue(std::locale::classic());
	stream << std::setprecision(std::numeric_limits<float>::max_digits10) << "1 " << bookmark.target.x << ' ' << bookmark.target.y << ' ' << bookmark.target.z << ' ' << bookmark.yaw << ' ' << bookmark.pitch << ' ' << bookmark.distance;
	return stream.str();
}

inline std::optional<CameraBookmark> DecodeCameraBookmark(std::string_view encoded)
{
	std::istringstream stream{std::string(encoded)};
	stream.imbue(std::locale::classic());
	int version;
	CameraBookmark bookmark;
	if (!(stream >> version >> bookmark.target.x >> bookmark.target.y >> bookmark.target.z >> bookmark.yaw >> bookmark.pitch >> bookmark.distance) || version != 1 || !IsValidCameraBookmark(bookmark)) return std::nullopt;
	stream >> std::ws;
	if (!stream.eof()) return std::nullopt;
	return bookmark;
}

/** Retain the current lens; validate against the current map before atomic replacement. */
inline bool RestoreCameraBookmark(CameraState &state, const CameraDomain &domain, const CameraBookmark &bookmark)
{
	if (state.mode != CameraMode::Strategy || !IsValidCameraBookmark(bookmark)) return false;
	auto candidate = state;
	candidate.target = bookmark.target;
	candidate.yaw = bookmark.yaw;
	candidate.pitch = bookmark.pitch;
	candidate.distance = bookmark.distance;
	if (!ValidateCameraState(candidate, domain)) return false;
	state = candidate;
	return true;
}

} // namespace World3D

#endif /* WORLD3D_MATH_CAMERA_BOOKMARKS_H */
