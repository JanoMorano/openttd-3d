/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */

/** @file world3d_snapshot_exchange.cpp Bounded immutable actual-builder publication. */

#include "../world3d/snapshot/snapshot_exchange.h"
#ifdef WORLD3D_EXCHANGE_STANDALONE
#define CATCH_CONFIG_MAIN
#else
#include "../stdafx.h"
#endif
#include "../3rdparty/catch2/catch.hpp"
#include <atomic>
#include <type_traits>

using namespace World3D::Snapshot;

static_assert(std::is_const_v<typename decltype(SnapshotBuilder{}.BuildAfterTick(std::declval<const WorldSource &>(), {}, {}, {}, 1))::element_type>);

namespace {
class ExchangeSource final : public WorldSource {
public:
	uint32_t Width() const override { return 16; }
	uint32_t Height() const override { return 16; }
	uint64_t Revision() const override { return this->step * 3; }
	ChunkSnapshot ReadChunk(ChunkAddress) const override {
		ChunkSnapshot chunk;
		chunk.terrain.push_back({{World3D::RenderObjectCategory::Tile, 0, 1}, 0, 0});
		return chunk;
	}
	EntitySnapshot ReadEntities() const override {
		EntitySnapshot result;
		VehicleRecord vehicle;
		vehicle.key = {World3D::RenderObjectCategory::Vehicle, 0, 1}; vehicle.kind = VehicleClass::Train;
		vehicle.position.x = static_cast<int32_t>(this->step * 16);
		result.vehicles.push_back(vehicle);
		EffectRecord effect;
		effect.key = {World3D::RenderObjectCategory::Effect, 1, 1}; effect.kind = EffectClass::Bubble;
		effect.animation_state = static_cast<uint16_t>(this->step);
		result.effects.push_back(effect);
		return result;
	}
	uint64_t step = 1;
};
} // namespace

TEST_CASE("W07-011 one-slot publication owns immutable roots and counts unseen replacement")
{
	SnapshotExchange exchange;
	SnapshotBuilder builder;
	ExchangeSource source;
	CHECK(exchange.Depth() == 0); CHECK_FALSE(exchange.ReadLatest());
	CHECK_FALSE(exchange.Publish({}));
	const auto first = builder.BuildAfterTick(source, {}, {}, {}, 1);
	REQUIRE(exchange.Publish(first)); CHECK(exchange.Depth() == 1);
	const auto borrowed = exchange.ReadLatest();
	REQUIRE(borrowed); CHECK(borrowed == first);
	source.step = 2;
	const auto second = builder.BuildAfterTick(source, {}, {}, {}, 1);
	REQUIRE(exchange.Publish(second)); CHECK(exchange.SupersededCount() == 0);
	source.step = 3;
	const auto third = builder.BuildAfterTick(source, {}, {}, {}, 1);
	REQUIRE(exchange.Publish(third)); CHECK(exchange.SupersededCount() == 1);
	CHECK(exchange.PublishedCount() == 3); CHECK(exchange.Depth() == 1);
	CHECK_FALSE(exchange.Publish(first)); CHECK_FALSE(exchange.Publish(third));
	CHECK(exchange.ReadLatest() == third); CHECK(borrowed->vehicles->at(0).position.x == 16);
	CHECK(third->vehicles->at(0).position.x == 48); CHECK(first->chunks == third->chunks);
	CHECK(exchange.ReadLatest() == third); CHECK(exchange.SupersededCount() == 1);
}

TEST_CASE("W07-011 close releases the mailbox but held roots survive and reopen is fresh")
{
	SnapshotExchange exchange;
	SnapshotBuilder builder;
	ExchangeSource source;
	const auto root = builder.BuildAfterTick(source, {}, {}, {}, 1);
	REQUIRE(exchange.Publish(root));
	const auto held = exchange.ReadLatest();
	exchange.Close(); CHECK(exchange.Depth() == 0); CHECK_FALSE(exchange.ReadLatest());
	CHECK_FALSE(exchange.Publish(root)); CHECK(held->vehicles->at(0).position.x == 16);
	exchange.Close(); exchange.Open();
	CHECK(exchange.PublishedCount() == 0); CHECK(exchange.SupersededCount() == 0);
	REQUIRE(exchange.Publish(root)); CHECK(exchange.ReadLatest() == root);
}

TEST_CASE("W07-011 ten thousand builder publications stay coherent with a delayed consumer")
{
	SnapshotExchange exchange;
	std::atomic<bool> done{false};
	bool coherent = true, published = true;
	uint64_t observed = 0, last = 0;
	std::thread producer([&] {
		SnapshotBuilder builder;
		ExchangeSource source;
		for (source.step = 1; source.step <= 10000; ++source.step) {
			const auto root = builder.BuildAfterTick(source, {}, {}, {}, 1);
			published &= exchange.Publish(root);
			if ((source.step & 31) == 0) std::this_thread::yield();
		}
		done.store(true);
	});
	std::thread consumer([&] {
		uint32_t random = 0x5a1739;
		const auto read = [&] {
			const auto root = exchange.ReadLatest();
			if (!root) return;
			coherent &= root->revision >= last && root->source_revision == root->revision * 3 &&
				root->vehicles->size() == 1 && root->effects->size() == 1 &&
				root->vehicles->at(0).position.x == static_cast<int32_t>(root->revision * 16) &&
				root->effects->at(0).animation_state == root->revision && root->chunks->size() == 1 && exchange.Depth() <= 1;
			last = root->revision; ++observed;
		};
		while (!done.load()) {
			read(); random = random * 1664525 + 1013904223;
			for (uint32_t i = 0; i < (random & 7); ++i) std::this_thread::yield();
		}
		read();
	});
	producer.join(); consumer.join();
	CHECK(published); CHECK(coherent); CHECK(observed > 0); CHECK(last == 10000);
	CHECK(exchange.PublishedCount() == 10000); CHECK(exchange.SupersededCount() <= 9999);
	CHECK(exchange.Depth() == 1); exchange.Close(); CHECK(exchange.Depth() == 0);
}
