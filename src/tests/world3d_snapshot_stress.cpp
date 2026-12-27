/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software under the GNU General Public License, version2.
 */
/** @file world3d_snapshot_stress.cpp Seeded real-builder publication and shutdown under sanitizers. */
#include "../world3d/snapshot/content_hash.h"
#include "../world3d/snapshot/snapshot_metrics.h"
#include "../world3d/snapshot/tile_dirty_events.h"
#ifdef WORLD3D_STRESS_STANDALONE
#define CATCH_CONFIG_MAIN
#else
#include "../stdafx.h"
#endif
#include "../3rdparty/catch2/catch.hpp"
#include <atomic>
#include <condition_variable>
#include <iostream>

using namespace World3D::Snapshot;
using World3D::RenderObjectCategory;

namespace {
uint32_t Advance(uint32_t &random) { return random = random * 1664525U + 1013904223U; }

struct CaptureGate {
	std::mutex mutex;
	std::condition_variable condition;
	bool arrived = false, released = false;
	void Pause() {
		std::unique_lock lock(this->mutex); this->arrived = true; this->condition.notify_all();
		this->condition.wait_for(lock, std::chrono::seconds(5), [&] { return this->released; });
	}
	bool Await() {
		std::unique_lock lock(this->mutex);
		return this->condition.wait_for(lock, std::chrono::seconds(5), [&] { return this->arrived; });
	}
	void Release() { std::lock_guard lock(this->mutex); this->released = true; this->condition.notify_all(); }
};

class StressSource final : public WorldSource {
public:
	uint64_t step = 0;
	uint32_t random = 0x5a1739;
	std::array<uint32_t, 2> values{};
	CaptureGate *capture_gate = nullptr;
	uint32_t Width() const override { return 32; }
	uint32_t Height() const override { return 16; }
	uint64_t Revision() const override { return this->step * 3; }
	uint32_t Update() { ++this->step; const auto v = Advance(this->random); const auto chunk = (v >> 8) & 1; this->values[chunk] = v; return chunk; }
	ChunkSnapshot ReadChunk(ChunkAddress address) const override {
		ChunkSnapshot result;
		const uint32_t value = this->values[address.x], x = address.x * 16;
		const World3D::RenderObjectKey key{RenderObjectCategory::Tile, x, 1};
		result.terrain.push_back({key, x, 0, static_cast<uint8_t>(value & 127), 0, TileClass::Clear, GroundClass::Grass, 3});
		result.infrastructure.push_back({key, x, 0}); result.infrastructure.back().road_bits = value & 15;
		result.structures.push_back({{RenderObjectCategory::Object, address.x, 1}, x, 0, StructureClass::Object, value, 0});
		result.vegetation.push_back({key, x, 0, static_cast<uint8_t>(1 + (value & 3)), 0, 3});
		result.devices.push_back({key, x, 0, static_cast<uint8_t>(value & 15), static_cast<uint8_t>((value >> 4) & 15)});
		return result;
	}
	EntitySnapshot ReadEntities() const override {
		if (this->capture_gate) this->capture_gate->Pause();
		EntitySnapshot result;
		result.vehicles.push_back({{RenderObjectCategory::Vehicle, 0, 1}, VehicleClass::Train, 9,
			{static_cast<int32_t>(this->step * 16), -2, 32}, Facing::NW, 23, 4, 0});
		result.effects.push_back({{RenderObjectCategory::Effect, 1, 1}, EffectClass::Bubble,
			{-128, 256, -1}, Facing::SE, static_cast<uint16_t>(this->step), 7, 0});
		return result;
	}
};

bool Coherent(const WorldSnapshot &root, const std::array<uint32_t, 2> &values)
{
	const auto step = root.source_revision / 3;
	if (root.schema_version != 1 || root.revision != step || root.source_revision != step * 3 || root.world_epoch != 1 ||
		root.width != 32 || root.height != 16 || root.timing.tick != step || !root.chunks || root.chunks->size() != 2 ||
		!root.vehicles || root.vehicles->size() != 1 || !root.effects || root.effects->size() != 1 || !root.presentation || root.dirty_events.size() != 6) return false;
	const VehicleRecord vehicle{{RenderObjectCategory::Vehicle, 0, 1}, VehicleClass::Train, 9,
		{static_cast<int32_t>(step * 16), -2, 32}, Facing::NW, 23, 4, 0};
	const EffectRecord effect{{RenderObjectCategory::Effect, 1, 1}, EffectClass::Bubble, {-128, 256, -1}, Facing::SE, static_cast<uint16_t>(step & 65535), 7, 0};
	if (ContentFields(root.vehicles->front()) != ContentFields(vehicle) || ContentFields(root.effects->front()) != ContentFields(effect)) return false;
	for (uint32_t i = 0; i < 2; ++i) {
		const auto found = root.chunks->find({i, 0}); if (found == root.chunks->end()) return false;
		const auto &c = found->second;
		if (!c.terrain || c.terrain->size() != 1 || !c.infrastructure || c.infrastructure->size() != 1 || !c.structures || c.structures->size() != 1 ||
			!c.vegetation || c.vegetation->size() != 1 || !c.devices || c.devices->size() != 1) return false;
		const auto value = values[i];
		if (c.terrain->front().base_height != (value & 127) || c.infrastructure->front().road_bits != (value & 15) ||
			c.structures->front().type_id != value || c.vegetation->front().tree_count != 1 + (value & 3) ||
			c.devices->front().signal_bits != (value & 15) || c.devices->front().signal_states != ((value >> 4) & 15)) return false;
	}
	return true;
}
} // namespace

TEST_CASE("W07-019 one hundred thousand seeded roots stay coherent with random consumer delays")
{
	// Catches torn/partial/stale publication, mutable held records and unbounded mailbox growth.
	SnapshotExchange exchange;
	std::atomic<bool> done{false};
	bool published = true, coherent = true, immutable = true;
	uint64_t last = 0, observations = 0;
	std::thread producer([&] {
		SnapshotBuilder builder; StressSource source; TileDirtyEvents dirty;
		for (unsigned i = 0; i < 100000; ++i) {
			const auto chunk = source.Update(); dirty.Mark({chunk * 16 + 8, 8, 1, 1}, 32, 16);
			published &= exchange.Publish(builder.BuildAfterTick(source, dirty.Drain(), {}, {}, 1, {source.step, false, 100}));
			if ((i & 31) == 0) std::this_thread::yield();
		}
		done.store(true);
	});
	std::thread consumer([&] {
		uint32_t delay = 0x9137, replay = 0x5a1739; uint64_t replay_step = 0;
		std::array<uint32_t, 2> values{};
		std::shared_ptr<const WorldSnapshot> held; uint64_t held_hash = 0;
		const auto read = [&] {
			const auto root = exchange.ReadLatest(); if (!root) return;
			if (held) immutable &= HashContent(*held) == held_hash;
			coherent &= root->revision >= last;
			while (replay_step < root->revision) { ++replay_step; const auto v = Advance(replay); values[(v >> 8) & 1] = v; }
			coherent &= Coherent(*root, values);
			const auto stats = exchange.Statistics(); coherent &= stats.depth <= 1 && stats.published >= root->revision && stats.superseded < stats.published;
			held = root; held_hash = HashContent(*held); last = root->revision; ++observations;
		};
		while (!done.load()) { read(); for (uint32_t i = 0, count = Advance(delay) & 7; i < count; ++i) std::this_thread::yield(); }
		read();
	});
	producer.join(); consumer.join();
	CHECK(published); CHECK(coherent); CHECK(immutable); CHECK(observations > 0); CHECK(last == 100000);
	CHECK(exchange.PublishedCount() == 100000); CHECK(exchange.Depth() == 1);
	std::cout << "W07-019 publications=" << exchange.PublishedCount() << " observed=" << observations
		<< " superseded=" << exchange.SupersededCount() << " last=" << last << " depth=" << exchange.Depth() << '\n';
	const auto held = exchange.ReadLatest(); const auto hash = HashContent(*held);
	exchange.Close(); CHECK(exchange.Depth() == 0); CHECK_FALSE(exchange.ReadLatest()); CHECK(HashContent(*held) == hash);
}

TEST_CASE("W07-019 close is safe empty during capture before publish unread held closed and reopened")
{
	SnapshotExchange exchange; exchange.Close(); CHECK_FALSE(exchange.ReadLatest()); // Empty.
	for (bool during_capture : {true, false}) {
		exchange.Open(); CaptureGate gate; bool accepted = true;
		std::thread producer([&] {
			SnapshotBuilder builder; StressSource source; source.Update();
			if (during_capture) source.capture_gate = &gate;
			const auto root = builder.BuildAfterTick(source, {}, {}, {}, 1);
			if (!during_capture) gate.Pause();
			accepted = exchange.Publish(root);
		});
		const bool reached = gate.Await(); exchange.Close(); gate.Release(); producer.join();
		CHECK(reached); CHECK_FALSE(accepted); CHECK(exchange.Depth() == 0); CHECK_FALSE(exchange.ReadLatest());
	}
	SnapshotBuilder builder; StressSource source; source.Update();
	const auto root = builder.BuildAfterTick(source, {}, {}, {}, 1);
	exchange.Open(); REQUIRE(exchange.Publish(root)); exchange.Close(); CHECK_FALSE(exchange.ReadLatest()); // Unread.
	exchange.Open(); REQUIRE(exchange.Publish(root)); const auto held = exchange.ReadLatest();
	exchange.Close(); CHECK(held == root); CHECK(held->vehicles->front().position.x == 16); // Held.
	exchange.Close(); CHECK_FALSE(exchange.Publish(root)); CHECK(exchange.Depth() == 0); // Already closed.
	exchange.Open(); CHECK(exchange.PublishedCount() == 0); CHECK(exchange.SupersededCount() == 0);
	REQUIRE(exchange.Publish(root)); CHECK(exchange.ReadLatest() == root); // Reopened after producer joined.
}

TEST_CASE("W07-019 active producer and consumer join safely after close")
{
	SnapshotExchange exchange; CaptureGate gate; std::atomic<bool> done{false};
	bool rejection = false, reader_valid = true; uint64_t last = 0;
	std::thread producer([&] {
		SnapshotBuilder builder; StressSource source;
		for (unsigned i = 0; i < 1000; ++i) {
			source.Update(); const auto root = builder.BuildAfterTick(source, {}, {}, {}, 1);
			if (i == 100) gate.Pause();
			const auto accepted = exchange.Publish(root); rejection |= !accepted;
		}
		done.store(true);
	});
	std::thread consumer([&] {
		while (!done.load()) {
			if (const auto root = exchange.ReadLatest()) { reader_valid &= root->revision >= last && root->vehicles->front().position.x == static_cast<int32_t>(root->revision * 16); last = root->revision; }
			std::this_thread::yield();
		}
	});
	const bool reached = gate.Await(); exchange.Close(); gate.Release(); producer.join(); consumer.join();
	CHECK(reached); CHECK(rejection); CHECK(reader_valid); CHECK(exchange.PublishedCount() == 100); CHECK(exchange.Depth() == 0);
}
