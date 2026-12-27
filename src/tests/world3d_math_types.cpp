/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 */

/** @file world3d_math_types.cpp Neutral math layout and finite-value tests. */

/* First include deliberately has no stdafx/backend prerequisite. */
#include "../world3d/math/types.h"

#ifdef WORLD3D_MATH_STANDALONE
#define CATCH_CONFIG_MAIN
#else
#include "../stdafx.h"
#endif
#include "../3rdparty/catch2/catch.hpp"
#include <cstddef>
#include <limits>
#include <type_traits>

TEST_CASE("W06-001 neutral math preserves packed float layout")
{
	STATIC_REQUIRE(std::is_standard_layout_v<World3D::Vec3>);
	STATIC_REQUIRE(std::is_trivially_copyable_v<World3D::Vec3>);
	STATIC_REQUIRE(sizeof(World3D::Vec3) == 12);
	STATIC_REQUIRE(offsetof(World3D::Vec3, z) == 8);
	STATIC_REQUIRE(sizeof(World3D::Mat4) == 64);
	STATIC_REQUIRE(sizeof(World3D::Quaternion) == 16);
	STATIC_REQUIRE(sizeof(World3D::Bounds3) == 24);
}

TEST_CASE("W06-001 finite checks reject every nonfinite component")
{
	using namespace World3D;
	REQUIRE(IsFinite(Vec3{-4, 0, 4096}));
	REQUIRE(IsFinite(Mat4{}));
	REQUIRE(IsFinite(Quaternion{}));
	REQUIRE(IsFinite(Bounds3{{-1, -2, -3}, {1, 2, 3}}));
	for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
		REQUIRE_FALSE(IsFinite(Vec3{bad, 0, 0}));
		REQUIRE_FALSE(IsFinite(Vec3{0, bad, 0}));
		REQUIRE_FALSE(IsFinite(Vec3{0, 0, bad}));
		for (size_t index = 0; index < 16; ++index) {
			Mat4 matrix{};
			matrix.values[index] = bad;
			REQUIRE_FALSE(IsFinite(matrix));
		}
		REQUIRE_FALSE(IsFinite(Quaternion{bad, 0, 0, 1}));
		REQUIRE_FALSE(IsFinite(Quaternion{0, bad, 0, 1}));
		REQUIRE_FALSE(IsFinite(Quaternion{0, 0, bad, 1}));
		REQUIRE_FALSE(IsFinite(Quaternion{0, 0, 0, bad}));
		REQUIRE_FALSE(IsFinite(Bounds3{{bad, 0, 0}, {1, 1, 1}}));
		REQUIRE_FALSE(IsFinite(Bounds3{{0, 0, 0}, {1, bad, 1}}));
	}
}
