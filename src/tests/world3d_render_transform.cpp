/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_render_transform.cpp Literal TRS and transformed bounds contracts. */

#include "../world3d/scene/render_transform.h"
#include "../3rdparty/catch2/catch.hpp"
#include <limits>

using namespace World3D;
using namespace World3D::Scene;

static void CheckPoint(Vec3 actual, Vec3 expected)
{
	CHECK(actual.x == Approx(expected.x).epsilon(0).margin(1e-5));
	CHECK(actual.y == Approx(expected.y).epsilon(0).margin(1e-5));
	CHECK(actual.z == Approx(expected.z).epsilon(0).margin(1e-5));
}

TEST_CASE("W08-003 identity preserves a local point and optional pick absence")
{
	const auto matrix = BuildObjectMatrix({}); REQUIRE(matrix);
	CHECK(matrix->values == std::array<float, 16>{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
	const auto point = TransformPoint(*matrix, {-2, 3, -4}); REQUIRE(point);
	CheckPoint(*point, {-2, 3, -4});
	const auto bounds = BuildRenderBounds({{-1, -2, -3}, {4, 5, 6}}, {}); REQUIRE(bounds);
	CheckPoint(bounds->world.min, {-1, -2, -3}); CheckPoint(bounds->world.max, {4, 5, 6});
	CHECK_FALSE(bounds->pick_shape);
}

TEST_CASE("W08-003 literal axis rotations use right-handed quaternion convention")
{
	const std::array<Quaternion, 3> rotations{{{1, 0, 0, 1}, {0, 1, 0, 1}, {0, 0, 1, 1}}};
	const std::array<Vec3, 3> expected{{{1, -3, 2}, {3, 2, -1}, {-2, 1, 3}}};
	for (size_t i = 0; i < rotations.size(); ++i) {
		RenderTransform transform; transform.rotation = rotations[i];
		const auto matrix = BuildObjectMatrix(transform); REQUIRE(matrix);
		const auto point = TransformPoint(*matrix, {1, 2, 3}); REQUIRE(point);
		CheckPoint(*point, expected[i]);
	}
}

TEST_CASE("W08-003 TRS preserves nonuniform scale before rotation and translation")
{
	for (Quaternion rotation : {Quaternion{0, 1, 0, 1}, {0, 2, 0, 2}, {0, -1, 0, -1}}) {
		const auto matrix = BuildObjectMatrix({{10, -3, 7}, rotation, {2, 3, 4}}); REQUIRE(matrix);
		const auto point = TransformPoint(*matrix, {1, 2, 3}); REQUIRE(point);
		CheckPoint(*point, {22, 3, 5});
	}
}

TEST_CASE("W08-003 bounds contain independently transformed dense fixture vertices")
{
	const auto bounds = BuildRenderBounds({{-1, -2, -3}, {4, 5, 6}}, {{10, -3, 7}, {0, 1, 0, 1}, {2, 3, 4}});
	REQUIRE(bounds);
	CheckPoint(bounds->world.min, {-2, -9, -1}); CheckPoint(bounds->world.max, {34, 12, 9});
	CheckPoint(bounds->local.min, {-1, -2, -3}); CheckPoint(bounds->local.max, {4, 5, 6});
	for (int x = -1; x <= 4; ++x) for (int y = -2; y <= 5; ++y) for (int z = -3; z <= 6; ++z) {
		const Vec3 expected{static_cast<float>(10 + 4 * z), static_cast<float>(-3 + 3 * y), static_cast<float>(7 - 2 * x)};
		CHECK(expected.x >= bounds->world.min.x - 1e-5f); CHECK(expected.x <= bounds->world.max.x + 1e-5f);
		CHECK(expected.y >= bounds->world.min.y - 1e-5f); CHECK(expected.y <= bounds->world.max.y + 1e-5f);
		CHECK(expected.z >= bounds->world.min.z - 1e-5f); CHECK(expected.z <= bounds->world.max.z + 1e-5f);
	}
}

TEST_CASE("W08-003 zero scale collapses bounds to translation and pick box is owned")
{
	const auto collapsed = BuildRenderBounds({{-1, -2, -3}, {4, 5, 6}}, {{1, 2, 3}, {}, {0, 0, 0}});
	REQUIRE(collapsed); CheckPoint(collapsed->world.min, {1, 2, 3}); CheckPoint(collapsed->world.max, {1, 2, 3});
	Bounds3 pick{{-1, 0, -1}, {1, 2, 1}};
	const auto bounds = BuildRenderBounds({{-1, -2, -3}, {4, 5, 6}}, {{10, -3, 7}, {0, 1, 0, 1}, {2, 3, 4}}, pick);
	REQUIRE(bounds); REQUIRE(bounds->pick_shape); pick = {};
	CheckPoint(bounds->pick_shape->min, {6, -3, 5}); CheckPoint(bounds->pick_shape->max, {14, 3, 9});
}

TEST_CASE("W08-003 transform rejects nonfinite fields negative scale and zero quaternion")
{
	for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
		for (int component = 0; component < 10; ++component) {
			RenderTransform transform;
			if (component < 3) {
				if (component == 0) transform.translation.x = bad; else if (component == 1) transform.translation.y = bad; else transform.translation.z = bad;
			} else if (component < 7) {
				if (component == 3) transform.rotation.x = bad; else if (component == 4) transform.rotation.y = bad;
				else if (component == 5) transform.rotation.z = bad; else transform.rotation.w = bad;
			} else {
				if (component == 7) transform.scale.x = bad; else if (component == 8) transform.scale.y = bad; else transform.scale.z = bad;
			}
			CHECK_FALSE(BuildObjectMatrix(transform));
		}
	}
	for (Vec3 scale : {Vec3{-1, 1, 1}, {1, -1, 1}, {1, 1, -1}}) CHECK_FALSE(BuildObjectMatrix({{}, {}, scale}));
	CHECK_FALSE(BuildObjectMatrix({{}, {0, 0, 0, 0}, {1, 1, 1}}));
}

TEST_CASE("W08-003 bounds and pick input reject each nonfinite or reversed component")
{
	const Bounds3 valid{{-1, -2, -3}, {4, 5, 6}};
	for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
		for (int corner = 0; corner < 2; ++corner) for (int component = 0; component < 3; ++component) {
			auto input = valid; auto &v = corner == 0 ? input.min : input.max;
			if (component == 0) v.x = bad; else if (component == 1) v.y = bad; else v.z = bad;
			CHECK_FALSE(BuildRenderBounds(input, {})); CHECK_FALSE(BuildRenderBounds(valid, {}, input));
		}
	}
	for (int component = 0; component < 3; ++component) {
		auto input = valid;
		if (component == 0) input.min.x = 7; else if (component == 1) input.min.y = 7; else input.min.z = 7;
		CHECK_FALSE(BuildRenderBounds(input, {})); CHECK_FALSE(BuildRenderBounds(valid, {}, input));
	}
}

TEST_CASE("W08-003 finite quaternion normalization handles extreme magnitudes")
{
	for (float value : {std::numeric_limits<float>::denorm_min(), std::numeric_limits<float>::max()}) {
		const auto matrix = BuildObjectMatrix({{}, {0, 0, 0, value}, {1, 1, 1}}); REQUIRE(matrix);
		const auto point = TransformPoint(*matrix, {1, 2, 3}); REQUIRE(point); CheckPoint(*point, {1, 2, 3});
	}
	const float max = std::numeric_limits<float>::max();
	const auto matrix = BuildObjectMatrix({{}, {max, max, max, max}, {1, 1, 1}}); REQUIRE(matrix);
	const auto point = TransformPoint(*matrix, {1, 2, 3}); REQUIRE(point); CheckPoint(*point, {3, 1, 2});
}

TEST_CASE("W08-003 affine point conversion rejects malformed matrices and overflow")
{
	const auto identity = BuildObjectMatrix({}); REQUIRE(identity);
	for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
		for (size_t component = 0; component < 16; ++component) {
			auto matrix = *identity; matrix.values[component] = bad;
			CHECK_FALSE(TransformPoint(matrix, {1, 2, 3}));
		}
		for (Vec3 point : {Vec3{bad, 0, 0}, {0, bad, 0}, {0, 0, bad}}) CHECK_FALSE(TransformPoint(*identity, point));
	}
	for (size_t component : {size_t{3}, size_t{7}, size_t{11}, size_t{15}}) {
		auto matrix = *identity; matrix.values[component] = component == 15 ? 0 : 1;
		CHECK_FALSE(TransformPoint(matrix, {1, 2, 3}));
	}
	const float max = std::numeric_limits<float>::max();
	const RenderTransform huge{{}, {}, {max, max, max}};
	const auto matrix = BuildObjectMatrix(huge); REQUIRE(matrix);
	CHECK_FALSE(TransformPoint(*matrix, {2, 2, 2}));
	CHECK_FALSE(BuildRenderBounds({{}, {2, 2, 2}}, huge));
}
