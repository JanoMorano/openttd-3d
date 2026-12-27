/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_instance_batch_key.cpp Complete render-state batching identity. */

#include "../world3d/scene/instance_batch_key.h"
#include "../3rdparty/catch2/catch.hpp"
#include <algorithm>
#include <array>
#include <map>

using namespace World3D::Scene;
using namespace World3D::Backend;

static std::array<InstanceBatchKey, 9> Keys()
{
	InstanceBatchKey base{MeshHandle::FromValue(0x100000001ULL), MaterialHandle::FromValue(0x200000001ULL)};
	std::array<InstanceBatchKey, 9> keys; keys.fill(base);
	keys[1].mesh = MeshHandle::FromValue(0x100000002ULL);
	keys[2].material = MaterialHandle::FromValue(0x200000002ULL);
	keys[3].layer = RenderLayer::Terrain;
	keys[4].cast_shadows = false;
	keys[5].receive_shadows = false;
	keys[6].lod = 1;
	keys[7].mesh = MeshHandle::FromValue(0x200000001ULL);
	keys[8].material = MaterialHandle::FromValue(0x300000001ULL);
	return keys;
}

TEST_CASE("W08-004 every state field and generation separates batching identity")
{
	const auto keys = Keys();
	for (size_t i = 0; i < keys.size(); ++i) for (size_t j = 0; j < keys.size(); ++j) {
		INFO("i=" << i << " j=" << j);
		CHECK((keys[i] == keys[j]) == (i == j));
		CHECK(((keys[i] <=> keys[j]) == 0) == (i == j));
	}
}

TEST_CASE("W08-004 ordered grouping merges equal copies and preserves distinct states")
{
	const auto keys = Keys();
	std::map<InstanceBatchKey, size_t> groups;
	for (const auto &key : keys) ++groups[key];
	const auto same = keys[0]; ++groups[same];
	REQUIRE(groups.size() == 9);
	CHECK(groups.at(keys[0]) == 2);
	for (size_t i = 1; i < keys.size(); ++i) CHECK(groups.at(keys[i]) == 1);
}

TEST_CASE("W08-004 insertion permutations yield hand-derived full-field order")
{
	const auto keys = Keys();
	const std::array<size_t, 9> expected_order{3, 4, 5, 0, 6, 2, 8, 1, 7};
	for (size_t permutation = 0; permutation < 16; ++permutation) {
		auto sorted = keys;
		std::rotate(sorted.begin(), sorted.begin() + permutation % sorted.size(), sorted.end());
		if (permutation % 2 != 0) std::reverse(sorted.begin(), sorted.end());
		std::ranges::sort(sorted);
		for (size_t i = 0; i < sorted.size(); ++i) {
			const auto &expected = keys[expected_order[i]];
			CHECK(sorted[i].mesh.Value() == expected.mesh.Value());
			CHECK(sorted[i].material.Value() == expected.material.Value());
			CHECK(sorted[i].layer == expected.layer);
			CHECK(sorted[i].cast_shadows == expected.cast_shadows);
			CHECK(sorted[i].receive_shadows == expected.receive_shadows);
			CHECK(sorted[i].lod == expected.lod);
		}
	}
}

TEST_CASE("W08-004 strict state ordering is transitive and copied keys remain owned")
{
	const auto keys = Keys();
	for (const auto &a : keys) for (const auto &b : keys) for (const auto &c : keys) {
		if (a < b && b < c) CHECK(a < c);
	}
	auto source = keys[0]; const auto held = source; source = {};
	CHECK(held.mesh.Value() == 0x100000001ULL);
	CHECK(held.material.Value() == 0x200000001ULL);
	CHECK(held.layer == RenderLayer::OpaqueObjects);
	CHECK(held.cast_shadows); CHECK(held.receive_shadows); CHECK(held.lod == 0);
	CHECK(held == keys[0]);
}
