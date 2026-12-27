/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_dirty_event.cpp Owned dirty-event categories and target contract. */

#include "../world3d/snapshot/dirty_event.h"
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"

using namespace World3D;
using namespace World3D::Snapshot;

static_assert(std::variant_size_v<decltype(WorldDirtyEvent::target)> == 2);
static_assert(std::is_same_v<std::variant_alternative_t<0, decltype(WorldDirtyEvent::target)>, TileDirtyRectangle>);
static_assert(std::is_same_v<std::variant_alternative_t<1, decltype(WorldDirtyEvent::target)>, RenderObjectKey>);
static_assert([] {
	TileDirtyRectangle rectangle;
	const auto &[x, y, width, height] = rectangle;
	return std::is_same_v<decltype(x), const uint32_t> && std::is_same_v<decltype(y), const uint32_t> &&
		std::is_same_v<decltype(width), const uint32_t> && std::is_same_v<decltype(height), const uint32_t>;
}());

TEST_CASE("W07-006 defines eight distinct categories with owned rectangle targets")
{
	const std::array categories{DirtyCategory::Terrain, DirtyCategory::Surface, DirtyCategory::Infrastructure,
		DirtyCategory::Structure, DirtyCategory::Vegetation, DirtyCategory::Device, DirtyCategory::Vehicle, DirtyCategory::Presentation};
	for (size_t index = 0; index < categories.size(); ++index) {
		const WorldDirtyEvent event{categories[index], TileDirtyRectangle{7, 9, 3, 2}};
		CHECK(event.category == categories[index]);
		CHECK(std::holds_alternative<TileDirtyRectangle>(event.target));
		for (size_t other = index + 1; other < categories.size(); ++other) CHECK(categories[index] != categories[other]);
	}
}

TEST_CASE("W07-006 rectangle counts and source key values are copied without borrowing")
{
	TileDirtyRectangle rectangle{7, 9, 3, 2};
	WorldDirtyEvent event{DirtyCategory::Infrastructure, rectangle};
	const auto copy = event;
	rectangle.x = 0;
	std::get<TileDirtyRectangle>(event.target).width = 0;
	const auto &owned = std::get<TileDirtyRectangle>(copy.target);
	CHECK(owned.x == 7); CHECK(owned.y == 9); CHECK(owned.width == 3); CHECK(owned.height == 2);
	RenderObjectKey key{RenderObjectCategory::Vehicle, 0, 23};
	WorldDirtyEvent entity{DirtyCategory::Vehicle, key};
	const auto entity_copy = entity;
	key.generation = 0;
	std::get<RenderObjectKey>(entity.target).authoritative_id = 999;
	CHECK(std::get<RenderObjectKey>(entity_copy.target) == RenderObjectKey{RenderObjectCategory::Vehicle, 0, 23});
	CHECK(std::get<RenderObjectKey>(entity_copy.target).IsValid());
}

TEST_CASE("W07-006 effects use moving category while preserving their distinct identity")
{
	const WorldDirtyEvent event{DirtyCategory::Vehicle, RenderObjectKey{RenderObjectCategory::Effect, 42, 9}};
	CHECK(event.category == DirtyCategory::Vehicle);
	CHECK(std::holds_alternative<RenderObjectKey>(event.target));
	CHECK(std::get<RenderObjectKey>(event.target).category == RenderObjectCategory::Effect);
	CHECK(std::get<RenderObjectKey>(event.target).authoritative_id == 42);
	CHECK(std::get<RenderObjectKey>(event.target).generation == 9);
}
