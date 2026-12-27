/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_handles.cpp Tests for the opaque, generation-checked resource handles (W04-005). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/handles.h"

#include <string>
#include <type_traits>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::InstanceHandle;
using World3D::Backend::MaterialHandle;
using World3D::Backend::MeshHandle;
using World3D::Backend::ResourceKind;
using World3D::Backend::ResourceKindName;
using World3D::Backend::ResourceTable;
using World3D::Backend::TextureHandle;

/* The negative compilation test of the acceptance, expressed where it cannot
 * rot: each of these would be a compile error if written as code, and the
 * assertions fail to build if the types ever become interchangeable. */
static_assert(!std::is_same_v<MeshHandle, TextureHandle>, "handle families must be distinct types");
static_assert(!std::is_assignable_v<TextureHandle &, MeshHandle>, "a mesh handle must not be assignable to a texture handle");
static_assert(!std::is_assignable_v<MeshHandle &, InstanceHandle>, "an instance handle must not be assignable to a mesh handle");
static_assert(!std::is_constructible_v<MaterialHandle, MeshHandle>, "a mesh handle must not convert to a material handle");
static_assert(!std::is_constructible_v<MeshHandle, uint64_t>, "a raw integer must not silently become a handle");
static_assert(std::is_trivially_copyable_v<MeshHandle>, "a handle must be cheap to pass by value");

TEST_CASE("W04-005 a default handle is zero and names nothing")
{
	const MeshHandle mesh;
	CHECK(mesh.Value() == 0);
	CHECK_FALSE(mesh.IsValid());
	CHECK_FALSE(static_cast<bool>(mesh));
	CHECK(mesh == MeshHandle{});

	/* Zero-initialised memory must not look like a live resource. */
	const std::vector<TextureHandle> zeroed(4);
	for (const TextureHandle &handle : zeroed) CHECK_FALSE(handle.IsValid());

	ResourceTable<ResourceKind::Mesh, std::string> table;
	CHECK_FALSE(table.IsLive(mesh));
	CHECK(table.Get(mesh) == nullptr);
	CHECK_FALSE(table.Destroy(mesh));
	CHECK(table.LiveCount() == 0);
}

TEST_CASE("W04-005 a table hands out live handles and finds their values")
{
	ResourceTable<ResourceKind::Mesh, std::string> table;
	const MeshHandle first = table.Create("terrain-chunk");
	const MeshHandle second = table.Create("rail-segment");

	REQUIRE(first.IsValid());
	REQUIRE(second.IsValid());
	CHECK(first != second);
	CHECK(table.LiveCount() == 2);
	REQUIRE(table.Get(first) != nullptr);
	CHECK(*table.Get(first) == "terrain-chunk");
	CHECK(*table.Get(second) == "rail-segment");
	CHECK(table.IsLive(first));

	/* A handle survives a round trip through its integer value. */
	CHECK(MeshHandle::FromValue(first.Value()) == first);
	CHECK(table.IsLive(MeshHandle::FromValue(first.Value())));

	/* Values are mutable through a live handle. */
	*table.Get(first) = "terrain-chunk-2";
	CHECK(*table.Get(first) == "terrain-chunk-2");
}

TEST_CASE("W04-005 a destroyed handle is rejected after the slot is reused")
{
	ResourceTable<ResourceKind::Texture, std::string> table;
	const TextureHandle original = table.Create("grass");
	REQUIRE(table.IsLive(original));
	CHECK(table.SlotCount() == 1);

	REQUIRE(table.Destroy(original));
	CHECK(table.LiveCount() == 0);
	CHECK_FALSE(table.IsLive(original));
	CHECK(table.Get(original) == nullptr);
	/* A second destroy is reported, not silently accepted. */
	CHECK_FALSE(table.Destroy(original));

	/* The slot comes back, with a new generation. */
	const TextureHandle recreated = table.Create("water");
	CHECK(table.SlotCount() == 1);
	CHECK(recreated.Index() == original.Index());
	CHECK(recreated.Generation() == original.Generation() + 1);
	CHECK(recreated != original);

	/* The old handle still names the same slot, and is still rejected. */
	CHECK(table.IsLive(recreated));
	CHECK_FALSE(table.IsLive(original));
	CHECK(table.Get(original) == nullptr);
	REQUIRE(table.Get(recreated) != nullptr);
	CHECK(*table.Get(recreated) == "water");
	/* Destroying through the stale handle must not release the new resource. */
	CHECK_FALSE(table.Destroy(original));
	CHECK(table.IsLive(recreated));
}

TEST_CASE("W04-005 generations keep rising as a slot is reused")
{
	ResourceTable<ResourceKind::Instance, int> table;
	std::vector<InstanceHandle> stale;
	uint32_t previous = 0;
	for (int round = 0; round < 32; ++round) {
		const InstanceHandle handle = table.Create(round);
		CHECK(handle.Index() == 0);
		CHECK(handle.Generation() > previous);
		previous = handle.Generation();
		stale.push_back(handle);
		REQUIRE(table.Destroy(handle));
	}
	/* One slot was reused throughout, and every handle ever issued is stale. */
	CHECK(table.SlotCount() == 1);
	CHECK(table.LiveCount() == 0);
	for (const InstanceHandle &handle : stale) CHECK_FALSE(table.IsLive(handle));
}

TEST_CASE("W04-005 a handle of one table never matches another table's slot")
{
	ResourceTable<ResourceKind::Mesh, std::string> left;
	ResourceTable<ResourceKind::Mesh, std::string> right;
	const MeshHandle from_left = left.Create("a");
	const MeshHandle from_right = right.Create("b");

	/* Two tables issue the same value for their first slot; each table only
	 * answers for its own, which is why a handle is meaningful with its table
	 * and never on its own. */
	CHECK(from_left.Value() == from_right.Value());
	CHECK(*left.Get(from_left) == "a");
	CHECK(*right.Get(from_right) == "b");

	REQUIRE(left.Destroy(from_left));
	CHECK_FALSE(left.IsLive(from_left));
	CHECK(right.IsLive(from_right));
}

TEST_CASE("W04-005 every resource kind has a distinct, non-empty name")
{
	std::vector<std::string_view> names;
	for (ResourceKind kind : {ResourceKind::Mesh, ResourceKind::Material, ResourceKind::Texture, ResourceKind::Instance}) {
		names.push_back(ResourceKindName(kind));
		CHECK_FALSE(names.back().empty());
	}
	std::sort(names.begin(), names.end());
	CHECK(std::adjacent_find(names.begin(), names.end()) == names.end());
	CHECK(MeshHandle::kind == ResourceKind::Mesh);
	CHECK(TextureHandle::kind == ResourceKind::Texture);
}
