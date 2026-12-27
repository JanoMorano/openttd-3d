/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_mesh_descriptor.cpp Owned indexed-mesh validation contracts. */

#include "../world3d/scene/mesh_descriptor.h"
#include "../3rdparty/catch2/catch.hpp"
#include <limits>
#include <utility>

using namespace World3D::Scene;

static MeshDescriptor Triangle()
{
	MeshDescriptor mesh;
	mesh.positions = {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}};
	mesh.normals.assign(3, {0, 1, 0});
	mesh.uv0 = {{0, 0}, {1, 0}, {0, 1}};
	mesh.colours.assign(3, {0.2f, 0.4f, 0.6f, 1});
	mesh.company_mask = {0, 0.5f, 1};
	mesh.indices = {0, 2, 1};
	mesh.bounds = {{0, 0, 0}, {1, 0, 1}};
	return mesh;
}

TEST_CASE("W08-001 literal triangle and cube accept optional tangents")
{
	auto mesh = Triangle();
	CHECK(ValidateMeshDescriptor(mesh));
	CHECK(GetIndexWidth(mesh) == IndexWidth::Bits16);
	mesh.tangents.assign(3, {1, 0, 0, 1});
	CHECK(ValidateMeshDescriptor(mesh));
	mesh.positions = {{0, 0, 0}, {1, 0, 0}, {1, 0, 1}, {0, 0, 1},
		{0, 1, 0}, {1, 1, 0}, {1, 1, 1}, {0, 1, 1}};
	mesh.normals.assign(8, {0, 1, 0}); mesh.uv0.assign(8, {0, 0});
	mesh.colours.assign(8, {0.2f, 0.4f, 0.6f, 1}); mesh.company_mask.assign(8, 0);
	mesh.tangents.clear();
	mesh.indices = {0, 1, 2, 0, 2, 3, 4, 6, 5, 4, 7, 6,
		0, 4, 5, 0, 5, 1, 3, 2, 6, 3, 6, 7,
		0, 3, 7, 0, 7, 4, 1, 5, 6, 1, 6, 2};
	mesh.bounds.max = {1, 1, 1};
	CHECK(ValidateMeshDescriptor(mesh));
	CHECK(GetIndexWidth(mesh) == IndexWidth::Bits16);
}

TEST_CASE("W08-001 mandatory streams reject missing and extra vertices")
{
	for (int stream = 0; stream < 5; ++stream) {
		for (size_t count : {size_t{0}, size_t{2}, size_t{4}}) {
			auto mesh = Triangle();
			switch (stream) {
				case 0: mesh.positions.resize(count); break;
				case 1: mesh.normals.resize(count); break;
				case 2: mesh.uv0.resize(count); break;
				case 3: mesh.colours.resize(count); break;
				case 4: mesh.company_mask.resize(count); break;
			}
			INFO("stream=" << stream << " count=" << count);
			CHECK_FALSE(ValidateMeshDescriptor(mesh));
		}
	}
}

TEST_CASE("W08-001 tangent stream is empty or exactly vertex sized")
{
	for (size_t count : {size_t{1}, size_t{2}, size_t{4}}) {
		auto mesh = Triangle(); mesh.tangents.assign(count, {1, 0, 0, 1});
		CHECK_FALSE(ValidateMeshDescriptor(mesh));
	}
}

TEST_CASE("W08-001 indices require complete nonempty in-range triangles")
{
	CHECK_FALSE(ValidateMeshDescriptor({}));
	for (const std::vector<uint32_t> &indices : {std::vector<uint32_t>{}, {0}, {0, 1}, {0, 1, 2, 0}, {0, 1, 3}, {0, 1, UINT32_MAX}}) {
		auto mesh = Triangle(); mesh.indices = indices;
		CHECK_FALSE(ValidateMeshDescriptor(mesh));
	}
	auto mesh = Triangle(); mesh.indices = {0, 2, 1, 0, 2, 1};
	CHECK(ValidateMeshDescriptor(mesh));
}

TEST_CASE("W08-001 vertex count chooses the full uint16 index range")
{
	for (const auto [count, width] : {std::pair<size_t, IndexWidth>{65535, IndexWidth::Bits16},
		{65536, IndexWidth::Bits16}, {65537, IndexWidth::Bits32}}) {
		auto mesh = Triangle();
		mesh.positions.resize(count); mesh.positions.back() = {0, 0, 1};
		mesh.normals.resize(count, {0, 1, 0}); mesh.uv0.resize(count, {0, 0});
		mesh.colours.resize(count, {1, 1, 1, 1}); mesh.company_mask.resize(count, 0);
		mesh.indices = {0, 1, static_cast<uint32_t>(count - 1)};
		CHECK(ValidateMeshDescriptor(mesh));
		CHECK(GetIndexWidth(mesh) == width);
		mesh.indices.back() = static_cast<uint32_t>(count);
		CHECK_FALSE(ValidateMeshDescriptor(mesh));
	}
}

TEST_CASE("W08-001 every floating stream rejects nonfinite components")
{
	for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
		for (int stream = 0; stream < 6; ++stream) {
			const int components = stream < 2 ? 3 : stream == 2 ? 2 : stream == 5 ? 1 : 4;
			for (int c = 0; c < components; ++c) {
				auto mesh = Triangle(); mesh.tangents.assign(3, {1, 0, 0, 1});
				if (stream < 2) {
					auto &v = stream == 0 ? mesh.positions[0] : mesh.normals[0];
					if (c == 0) v.x = bad; else if (c == 1) v.y = bad; else v.z = bad;
				} else if (stream == 2) mesh.uv0[0][c] = bad;
				else if (stream == 3) mesh.colours[0][c] = bad;
				else if (stream == 4) mesh.tangents[0][c] = bad;
				else mesh.company_mask[0] = bad;
				INFO("stream=" << stream << " component=" << c);
				CHECK_FALSE(ValidateMeshDescriptor(mesh));
			}
		}
	}
}

TEST_CASE("W08-001 company mask preserves normalized endpoints and rejects outside")
{
	for (float value : {-0.001f, 1.001f}) {
		auto mesh = Triangle(); mesh.company_mask[1] = value;
		CHECK_FALSE(ValidateMeshDescriptor(mesh));
	}
	CHECK(ValidateMeshDescriptor(Triangle()));
}

TEST_CASE("W08-001 bounds reject each nonfinite component and reversed axis")
{
	for (float bad : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity()}) {
		for (int corner = 0; corner < 2; ++corner) for (int c = 0; c < 3; ++c) {
			auto mesh = Triangle(); auto &v = corner == 0 ? mesh.bounds.min : mesh.bounds.max;
			if (c == 0) v.x = bad; else if (c == 1) v.y = bad; else v.z = bad;
			CHECK_FALSE(ValidateMeshDescriptor(mesh));
		}
	}
	for (int c = 0; c < 3; ++c) {
		auto mesh = Triangle();
		if (c == 0) mesh.bounds.min.x = 2; else if (c == 1) mesh.bounds.min.y = 2; else mesh.bounds.min.z = 2;
		CHECK_FALSE(ValidateMeshDescriptor(mesh));
	}
}

TEST_CASE("W08-001 owned streams survive source mutation and destruction")
{
	MeshDescriptor held;
	{
		auto source = Triangle(); source.tangents.assign(3, {1, 0, 0, 1});
		held = source; source = {};
	}
	REQUIRE(ValidateMeshDescriptor(held));
	CHECK(held.positions[1].x == 1);
	CHECK(held.normals[0].y == 1);
	CHECK(held.uv0[2][1] == 1);
	CHECK(held.colours[0][2] == 0.6f);
	CHECK(held.company_mask[2] == 1);
	CHECK(held.tangents[0][3] == 1);
	CHECK(held.indices == std::vector<uint32_t>{0, 2, 1});
	CHECK(held.bounds.max.z == 1);
}
