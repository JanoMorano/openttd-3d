/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it under the GNU General
 * Public License, version 2. See https://www.gnu.org/licenses/old-licenses/gpl-2.0.
 */

/** @file world3d_snapshot_keys.cpp Stable snapshot identities without simulation globals. */

#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/snapshot/object_key.h"

#include <algorithm>
#include <array>
#include <set>

using namespace World3D;

TEST_CASE("W07-001 invalid keys cannot alias valid authoritative ID zero")
{
	CHECK_FALSE(RenderObjectKey{}.IsValid());
	for (const RenderObjectKey key : {RenderObjectKey{RenderObjectCategory::Unknown, 42, 1},
		{RenderObjectCategory::Vehicle, 42, 0}, {static_cast<RenderObjectCategory>(255), 42, 1}}) {
		CHECK_FALSE(key.IsValid());
	}
	for (const auto category : {RenderObjectCategory::Tile, RenderObjectCategory::House, RenderObjectCategory::Town,
		RenderObjectCategory::Station, RenderObjectCategory::Industry, RenderObjectCategory::Object,
		RenderObjectCategory::Vehicle, RenderObjectCategory::Effect}) {
		const RenderObjectKey key{category, 0, 1};
		CHECK(key.IsValid());
		CHECK(key != RenderObjectKey{});
	}
}

TEST_CASE("W07-001 generation separates reused vehicles and roots deduplicate multi-tile records")
{
	std::set<RenderObjectKey> keys;
	for (const uint32_t root : {100u, 100u, 200u, 200u}) keys.insert({RenderObjectCategory::House, root, 1});
	CHECK(keys.size() == 2);
	CHECK(keys.contains({RenderObjectCategory::House, 100, 1}));
	CHECK(keys.contains({RenderObjectCategory::House, 200, 1}));
	keys.insert({RenderObjectCategory::Vehicle, 100, 1});
	keys.insert({RenderObjectCategory::Vehicle, 100, 2});
	keys.insert({RenderObjectCategory::Vehicle, 101, 2});
	CHECK(keys.size() == 5);
	CHECK(keys.contains({RenderObjectCategory::Vehicle, 100, 1}));
	CHECK(keys.contains({RenderObjectCategory::Vehicle, 100, 2}));
}

TEST_CASE("W07-001 keys order by category then authoritative ID then full generation")
{
	std::array<RenderObjectKey, 5> keys{{{RenderObjectCategory::Vehicle, 42, 0x100000001ULL},
		{RenderObjectCategory::Effect, 0, 1}, {RenderObjectCategory::Vehicle, 43, 1},
		{RenderObjectCategory::Tile, 42, 1}, {RenderObjectCategory::Vehicle, 42, 1}}};
	const std::array<RenderObjectKey, 5> expected{{{RenderObjectCategory::Tile, 42, 1},
		{RenderObjectCategory::Vehicle, 42, 1}, {RenderObjectCategory::Vehicle, 42, 0x100000001ULL},
		{RenderObjectCategory::Vehicle, 43, 1}, {RenderObjectCategory::Effect, 0, 1}}};
	std::sort(keys.begin(), keys.end());
	CHECK(keys == expected);
}

TEST_CASE("W07-001 hash is deterministic across addresses and covers every identity field")
{
	struct Fixture { RenderObjectKey key; uint64_t hash; };
	const std::array<Fixture, 5> fixtures{{{{}, 9354609568656401157ULL},
		{{RenderObjectCategory::Vehicle, 42, 1}, 2812450528888960873ULL},
		{{RenderObjectCategory::Tile, 0, 1}, 8801544007026049733ULL},
		{{RenderObjectCategory::Vehicle, 42, 2}, 5044765935856550282ULL},
		{{RenderObjectCategory::Vehicle, 42, 0x100000001ULL}, 9731479254584228568ULL}}};
	for (const auto &fixture : fixtures) {
		const auto copy = fixture.key;
		CHECK(HashRenderObjectKey(fixture.key) == fixture.hash);
		CHECK(HashRenderObjectKey(copy) == fixture.hash);
	}
	const RenderObjectKey key{RenderObjectCategory::Vehicle, 42, 1};
	CHECK(HashRenderObjectKey({RenderObjectCategory::Effect, 42, 1}) != HashRenderObjectKey(key));
	CHECK(HashRenderObjectKey({RenderObjectCategory::Vehicle, 43, 1}) != HashRenderObjectKey(key));
	CHECK(HashRenderObjectKey({RenderObjectCategory::Vehicle, 42, 2}) != HashRenderObjectKey(key));
}
