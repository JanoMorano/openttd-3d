/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/backend/null_backend.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include "../safeguards.h"

using namespace World3D;
using namespace World3D::Backend;

namespace {
Scene::MeshDescriptor ObjectTriangle()
{
	Scene::MeshDescriptor triangle;
	triangle.positions = {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}};
	triangle.normals.assign(3, {0, 0, 1}); triangle.uv0.resize(3);
	triangle.colours.assign(3, {1, 1, 1, 1}); triangle.company_mask.resize(3);
	triangle.indices = {0, 1, 2}; triangle.bounds = {{0, 0, 0}, {1, 1, 0}};
	return triangle;
}

class TeardownStorage final : public IObjectStorage {
public:
	std::optional<uint32_t> fail_key;
	std::map<uint64_t, ObjectDescriptor> live;
	uint64_t next = 0;
	Result<uint64_t> CreateNativeObject(uint64_t, uint64_t, const ObjectDescriptor &descriptor) override
	{
		const auto token = ++this->next; this->live.emplace(token, descriptor); return token;
	}
	Status UpdateNativeObject(uint64_t token, const ObjectDescriptor &descriptor) override
	{
		const auto found = this->live.find(token);
		if (found == this->live.end()) return Failure(ErrorCategory::InvalidData, "stale native object");
		found->second = descriptor; return Status::Ok();
	}
	Status DestroyNativeObject(uint64_t token) override
	{
		const auto found = this->live.find(token);
		if (found == this->live.end()) return Failure(ErrorCategory::InvalidData, "stale native object");
		if (this->fail_key == found->second.key.authoritative_id) return Failure(ErrorCategory::Internal, "injected object destroy failure");
		this->live.erase(found); return Status::Ok();
	}
};

double MeasureObjectTeardown(uint32_t count, unsigned sample)
{
	using Clock = std::chrono::steady_clock;
	NullRenderBackend backend;
	REQUIRE(backend.Initialize({100, 100, 100, 100}));
	const auto mesh = backend.Meshes()->Create(ObjectTriangle(), false);
	const auto texture = backend.Textures()->Create({1, 1, Scene::TextureFormat::RGBA8_sRGB, {255, 255, 255, 255}}, false);
	REQUIRE(mesh); REQUIRE(texture);
	Scene::MaterialDescriptor descriptor; descriptor.texture = texture.Value();
	const auto material = backend.Materials()->Create(descriptor); REQUIRE(material);
	auto *objects = backend.Objects(); REQUIRE(objects);
	std::vector<ObjectHandle> handles; handles.reserve(count);
	ObjectDescriptor object{mesh.Value(), material.Value(), {RenderObjectCategory::Object, 0, 1}};
	const auto create_start = Clock::now();
	for (uint32_t id = 0; id < count; ++id) {
		object.key.authoritative_id = id;
		const auto created = objects->Create(object);
		if (!created) FAIL("object fixture creation failed: " << created.GetError().DebugMessage());
		handles.push_back(created.Value());
	}
	const double create_ms = std::chrono::duration<double, std::milli>(Clock::now() - create_start).count();
	REQUIRE(objects->LiveCount() == count);
	REQUIRE(backend.Textures()->Info(texture.Value()).Value().native_pins == 1);

	// Real public destruction, in creation order; exclude assertions and stale-handle probes from timing.
	const auto destroy_start = Clock::now();
	for (const auto handle : handles) {
		const auto destroyed = objects->Destroy(handle);
		if (!destroyed) FAIL("object teardown failed: " << destroyed.GetError().DebugMessage());
	}
	const double destroy_ms = std::chrono::duration<double, std::milli>(Clock::now() - destroy_start).count();
	fmt::print("W44-010 object teardown sample={} count={} create_ms={:.6f} destroy_ms={:.6f}\n", sample, count, create_ms, destroy_ms);
	std::fflush(stdout);
	CHECK(objects->LiveCount() == 0);
	bool all_stale = true;
	for (const auto handle : handles) all_stale &= !objects->Info(handle);
	CHECK(all_stale);
	CHECK(backend.Meshes()->LiveCount() == 1); CHECK(backend.Materials()->LiveCount() == 1);
	CHECK(backend.Textures()->Info(texture.Value()).Value().native_pins == 1);

	// Reuse a freed slot without reviving an old handle, then release shared assets normally.
	const auto replacement = objects->Create(object); REQUIRE(replacement);
	CHECK(replacement.Value() != handles.back()); CHECK_FALSE(objects->Info(handles.back()));
	REQUIRE(objects->Destroy(replacement.Value())); CHECK(objects->LiveCount() == 0);
	REQUIRE(backend.Materials()->Destroy(material.Value()));
	CHECK(backend.Textures()->Info(texture.Value()).Value().native_pins == 0);
	REQUIRE(backend.Textures()->Destroy(texture.Value())); REQUIRE(backend.Meshes()->Destroy(mesh.Value()));
	CHECK(backend.Textures()->LiveCount() == 0); CHECK(backend.Materials()->LiveCount() == 0); CHECK(backend.Meshes()->LiveCount() == 0);
	REQUIRE(backend.Shutdown());
	return destroy_ms;
}
}

TEST_CASE("W44-010 object removal preserves survivors slot reuse and failed teardown retry")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({100, 100, 100, 100}));
	const auto mesh = backend.Meshes()->Create(ObjectTriangle(), false);
	const auto material = backend.Materials()->Create({}); REQUIRE(mesh); REQUIRE(material);
	LifecycleGuard lifecycle; lifecycle.Completed(LifecycleCall::Initialize);
	RenderThreadGuard thread; thread.Claim(); TeardownStorage storage;
	ObjectResources objects(lifecycle, thread, *backend.Meshes(), *backend.Materials(), &storage);
	std::vector<ObjectHandle> handles;
	for (uint32_t id = 0; id < 7; ++id) {
		const auto created = objects.Create({mesh.Value(), material.Value(), {RenderObjectCategory::Object, id, 1}});
		REQUIRE(created); handles.push_back(created.Value());
	}
	std::array<bool, 7> alive; alive.fill(true);
	for (const unsigned removed : {3u, 0u, 6u}) {
		REQUIRE(objects.Destroy(handles[removed])); alive[removed] = false;
		CHECK(objects.LiveCount() == size_t(std::count(alive.begin(), alive.end(), true)));
		for (unsigned id = 0; id < handles.size(); ++id) {
			const auto info = objects.Info(handles[id]); REQUIRE(bool(info) == alive[id]);
			if (info) CHECK(info.Value().key == RenderObjectKey{RenderObjectCategory::Object, id, 1});
		}
	}
	std::vector<ObjectHandle> replacements;
	for (uint32_t id = 10; id < 13; ++id) {
		const auto created = objects.Create({mesh.Value(), material.Value(), {RenderObjectCategory::Object, id, 1}});
		REQUIRE(created); replacements.push_back(created.Value());
		CHECK(std::find(handles.begin(), handles.end(), created.Value()) == handles.end());
	}
	for (const unsigned removed : {3u, 0u, 6u}) CHECK_FALSE(objects.Destroy(handles[removed]));
	storage.fail_key = 2;
	CHECK_FALSE(objects.Destroy(handles[2])); CHECK(objects.LiveCount() == 7);
	for (const unsigned id : {1u, 2u, 4u, 5u}) {
		const auto info = objects.Info(handles[id]); REQUIRE(info); CHECK(info.Value().key.authoritative_id == id);
	}
	for (size_t i = 0; i < replacements.size(); ++i) {
		const auto info = objects.Info(replacements[i]); REQUIRE(info); CHECK(info.Value().key.authoritative_id == 10 + i);
	}
	storage.fail_key.reset(); REQUIRE(objects.Destroy(handles[2])); CHECK_FALSE(objects.Info(handles[2]));
	storage.fail_key = 4; objects.ReleaseAll();
	CHECK(objects.LiveCount() == 1); REQUIRE(objects.Info(handles[4])); CHECK(storage.live.size() == 1);
	for (unsigned id = 0; id < handles.size(); ++id) if (id != 4) CHECK_FALSE(objects.Info(handles[id]));
	for (const auto handle : replacements) CHECK_FALSE(objects.Info(handle));
	storage.fail_key.reset(); objects.ReleaseAll(); objects.ReleaseAll();
	CHECK(objects.LiveCount() == 0); CHECK(storage.live.empty()); CHECK_FALSE(objects.Info(handles[4]));
	CHECK(backend.Meshes()->LiveCount() == 1); CHECK(backend.Materials()->LiveCount() == 1);
	REQUIRE(backend.Materials()->Destroy(material.Value())); REQUIRE(backend.Meshes()->Destroy(mesh.Value()));
	REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-010 object teardown avoids quadratic growth when object count quadruples", "[.world3d-object-teardown-timing]")
{
	// Hidden CPU-only scaling probe: a fourfold input should cost approximately 4x,
	// not the approximately 16x cost of scanning/shifting the live list per Destroy.
	// The 8x ceiling leaves scheduling/cache headroom without imposing a frame budget.
	std::array<double, 3> small{}, large{};
	for (unsigned sample = 0; sample < small.size(); ++sample) {
		small[sample] = MeasureObjectTeardown(25000, sample);
		large[sample] = MeasureObjectTeardown(100000, sample);
	}
	std::sort(small.begin(), small.end()); std::sort(large.begin(), large.end());
	REQUIRE(small[1] > 0);
	const double ratio = large[1] / small[1];
	fmt::print("W44-010 object teardown median_small_ms={:.6f} median_large_ms={:.6f} ratio={:.6f} limit=8\n", small[1], large[1], ratio);
	std::fflush(stdout);
	CAPTURE(small, large, ratio);
	CHECK(ratio < 8.0);
}
