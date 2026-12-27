/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/scene/instance_batch.h"
#include "../world3d/backend/instance_resources.h"
#include "../world3d/backend/null_backend.h"
#include <thread>
#include <limits>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Scene;
namespace {
InstanceBatchKey BatchKey()
{
	InstanceBatchKey key;
	key.mesh = Backend::MeshHandle::FromValue(0x100000001ULL);
	key.material = Backend::MaterialHandle::FromValue(0x100000001ULL);
	return key;
}
InstanceDescriptor Instance(uint32_t id)
{
	InstanceDescriptor instance;
	instance.object_id = {RenderObjectCategory::Object, id, 0x123456789abcdef0ULL};
	return instance;
}
}

TEST_CASE("W08-007 owned instance stream preserves transforms colours and complete IDs")
{
	std::vector<InstanceDescriptor> source{Instance(0)};
	source[0].transform = {0,-1,0,2, 1,0,0,3, 0,0,1,4};
	source[0].colour = {.1f,.2f,.3f,.4f};
	source[0].company_colour = {.5f,.6f,.7f,.8f};
	auto batch = BuildInstanceBatch(BatchKey(), source); REQUIRE(batch);
	source.clear();
	REQUIRE(batch->instances.size() == 1);
	CHECK(batch->instances[0].transform == std::array<float,12>{0,-1,0,2, 1,0,0,3, 0,0,1,4});
	CHECK(batch->instances[0].colour == std::array<float,4>{.1f,.2f,.3f,.4f});
	CHECK(batch->instances[0].company_colour == std::array<float,4>{.5f,.6f,.7f,.8f});
	CHECK(batch->instances[0].object_id == std::array<uint32_t,4>{6,0,0x9abcdef0,0x12345678});
	for (uint32_t i = 0; i < 10000; ++i) { source.push_back(Instance(i)); source.back().transform[3] = float(i); }
	batch = BuildInstanceBatch(BatchKey(), source); REQUIRE(batch);
	source.assign(1, Instance(99));
	REQUIRE(batch->instances.size() == 10000);
	CHECK(batch->instances[9999].transform[3] == 9999);
	CHECK(batch->instances[9999].object_id[1] == 9999);
}

TEST_CASE("W08-007 malformed instance batches reject before upload")
{
	const auto key = BatchKey();
	std::vector<InstanceDescriptor> data{Instance(0)};
	REQUIRE(BuildInstanceBatch(key, data));
	CHECK_FALSE(BuildInstanceBatch(key, {}));
	CHECK_FALSE(BuildInstanceBatch({}, data));
	for (float value : {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
		for (size_t i = 0; i < 12; ++i) { data = {Instance(0)}; data[0].transform[i] = value; CHECK_FALSE(BuildInstanceBatch(key, data)); }
	}
	for (float value : {-0.1f, 1.1f, std::numeric_limits<float>::quiet_NaN()}) {
		for (size_t i = 0; i < 4; ++i) {
			data = {Instance(0)}; data[0].colour[i] = value; CHECK_FALSE(BuildInstanceBatch(key, data));
			data = {Instance(0)}; data[0].company_colour[i] = value; CHECK_FALSE(BuildInstanceBatch(key, data));
		}
	}
	data = {Instance(0), Instance(0)}; CHECK_FALSE(BuildInstanceBatch(key, data));
	data[1].object_id.generation = 1; CHECK(BuildInstanceBatch(key, data));
	data[1].object_id.generation = 0; CHECK_FALSE(BuildInstanceBatch(key, data));
	data = {Instance(0)}; data[0].object_id.category = RenderObjectCategory::Unknown; CHECK_FALSE(BuildInstanceBatch(key, data));
	data = {Instance(0)}; auto invalid = key; invalid.layer = static_cast<RenderLayer>(255); CHECK_FALSE(BuildInstanceBatch(invalid, data));
}

TEST_CASE("W08-007 facade owns batches and preserves legacy handle identity")
{
	Backend::NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100}));
	Backend::IRenderBackend &facade = backend;
	auto *instances = facade.Instances(); REQUIRE(instances);
	MeshDescriptor mesh; mesh.positions={{0,0,0},{1,0,0},{0,1,0}}; mesh.normals.resize(3); mesh.uv0.resize(3); mesh.colours.resize(3); mesh.company_mask.resize(3); mesh.indices={0,1,2};
	auto mh = facade.Meshes()->Create(mesh,false); auto mat = facade.Materials()->Create({}); REQUIRE(mh); REQUIRE(mat);
	auto key = BatchKey(); key.mesh = mh.Value(); key.material = mat.Value();
	std::vector<InstanceDescriptor> data{Instance(3)};
	auto a = instances->Create(key,data); auto b = backend.CreateInstance("legacy"); REQUIRE(a); REQUIRE(b);
	CHECK(a.Value() != b.Value());
	CHECK_FALSE(instances->Info(b.Value()));
	data[0].transform[3] = 20;
	CHECK(instances->Info(a.Value()).Value().instances[0].transform[3] == 0);
	REQUIRE(instances->Update(a.Value(),data));
	CHECK(instances->Info(a.Value()).Value().instances[0].transform[3] == 20);
	Backend::Status wrong = Backend::Status::Ok(); std::thread worker([&] { wrong = instances->Destroy(a.Value()); }); worker.join();
	REQUIRE_FALSE(wrong); CHECK(wrong.GetError().Category() == Backend::ErrorCategory::Internal);
	REQUIRE(backend.BeginFrame()); CHECK_FALSE(instances->Update(a.Value(),data)); REQUIRE(backend.EndFrame());
	REQUIRE(backend.Resize({200,200,200,200}));
	CHECK_FALSE(instances->Info(a.Value()));
	REQUIRE(backend.DestroyInstance(b.Value()));
	CHECK_FALSE(instances->Create(key,data)); // Mesh/material generations were invalidated too.
	REQUIRE(backend.Shutdown()); CHECK(instances->LiveCount() == 0);
}
