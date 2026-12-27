/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/scene/scene_registry.h"
#include "../world3d/backend/null_backend.h"
#include <random>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Backend;
using namespace World3D::Scene;
TEST_CASE("W09-031 prepared submission revision permits paused source diffs without weakening source or legacy replay checks")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); SceneRegistry registry(backend); MeshDescriptor triangle; triangle.positions={{0,0,0},{1,0,0},{0,1,0}}; triangle.normals.assign(3,{0,0,1}); triangle.uv0.resize(3); triangle.colours.assign(3,{1,1,1,1}); triangle.company_mask.resize(3); triangle.indices={0,1,2}; triangle.bounds={{0,0,0},{1,1,0}}; const auto mesh=backend.Meshes()->Create(triangle,false); const auto material=backend.Materials()->Create({}); REQUIRE(mesh); REQUIRE(material); ObjectDescriptor object{mesh.Value(),material.Value(),{RenderObjectCategory::Tile,0,1},{}};
	Snapshot::WorldSnapshot root; root.revision=41; REQUIRE(registry.Apply(root,{&object,1},{},1)); const auto original=registry.Find(object.key); REQUIRE(original); object.transform.translation.x=2; REQUIRE(registry.Apply(root,{&object,1},{},2)); CHECK(root.revision==41); CHECK(registry.Revision()==41); CHECK(registry.Find(object.key)->object==original->object); CHECK(backend.Objects()->Info(original->object).Value().transform.translation.x==2);
	object.transform.translation.x=3; CHECK_FALSE(registry.Apply(root,{&object,1},{})); CHECK_FALSE(registry.Apply(root,{&object,1},{},1)); CHECK_FALSE(registry.Apply(root,{&object,1},{},2)); CHECK(backend.Objects()->Info(original->object).Value().transform.translation.x==2);
	Snapshot::WorldSnapshot old; old.revision=40; CHECK_FALSE(registry.Apply(old,{&object,1},{},100)); old.revision=0; CHECK_FALSE(registry.Apply(old,{&object,1},{},100)); root.revision=42; REQUIRE(registry.Apply(root,{&object,1},{},1)); CHECK(backend.Objects()->Info(original->object).Value().transform.translation.x==3); root.revision=43; REQUIRE(registry.Apply(root,{&object,1},{})); REQUIRE(registry.Apply(root,{&object,1},{},1)); REQUIRE(registry.Clear()); root.revision=1; REQUIRE(registry.Apply(root,{&object,1},{},1)); REQUIRE(registry.Clear()); REQUIRE(backend.Meshes()->Destroy(mesh.Value())); REQUIRE(backend.Materials()->Destroy(material.Value())); CHECK(backend.Objects()->LiveCount()==0); REQUIRE(backend.Shutdown());
}
TEST_CASE("W08-009 seeded published scene diffs retain exact keys transforms and generations")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100}));
	SceneRegistry registry(backend);
	MeshDescriptor triangle; triangle.positions={{0,0,0},{1,0,0},{0,1,0}}; triangle.normals.resize(3); triangle.uv0.resize(3); triangle.colours.resize(3); triangle.company_mask.resize(3); triangle.indices={0,1,2};
	const auto mesh=backend.Meshes()->Create(triangle,false); const auto material=backend.Materials()->Create({}); REQUIRE(mesh); REQUIRE(material);
	Snapshot::SnapshotExchange exchange;
	std::map<uint32_t,float> expected; std::minstd_rand random(0x1234);
	for (uint64_t revision=1;revision<=1000;++revision) {
		const uint32_t id=random()%64; if (random()%3==0) expected.erase(id); else expected[id]=float(int(random()%100)-50);
		std::vector<ObjectDescriptor> records;
		for (auto [key,x]:expected) { ObjectDescriptor object{mesh.Value(),material.Value(),{RenderObjectCategory::Object,key,1},{}}; object.transform.translation.x=x; records.push_back(object); }
		auto root=std::make_shared<Snapshot::WorldSnapshot>(); root->revision=revision; REQUIRE(exchange.Publish(root));
		REQUIRE(registry.Apply(*exchange.ReadLatest(),records,{}));
		CHECK(registry.Revision()==revision); CHECK(registry.Size()==expected.size()); CHECK(backend.Objects()->LiveCount()==expected.size());
		for (uint32_t key=0;key<64;++key) {
			const auto binding=registry.Find({RenderObjectCategory::Object,key,1}); CHECK(bool(binding)==expected.contains(key));
			if (binding) { REQUIRE(backend.Objects()->Info(binding->object)); CHECK(backend.Objects()->Info(binding->object).Value().transform.translation.x==expected[key]); }
		}
	}
	Snapshot::WorldSnapshot empty; empty.revision=1001; REQUIRE(registry.Apply(empty,{},{})); CHECK(registry.Size()==0); CHECK(backend.Objects()->LiveCount()==0); CHECK(backend.Instances()->LiveCount()==0);
	REQUIRE(registry.Clear()); REQUIRE(backend.Shutdown());
}
TEST_CASE("W08-009 groups instances preserves unrelated handles and rejects invalid publications")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); SceneRegistry registry(backend);
	MeshDescriptor triangle; triangle.positions={{0,0,0},{1,0,0},{0,1,0}}; triangle.normals.resize(3); triangle.uv0.resize(3); triangle.colours.resize(3); triangle.company_mask.resize(3); triangle.indices={0,1,2};
	const auto mesh=backend.Meshes()->Create(triangle,false); const auto material=backend.Materials()->Create({}); REQUIRE(mesh); REQUIRE(material);
	ObjectDescriptor object{mesh.Value(),material.Value(),{RenderObjectCategory::Vehicle,1,2},{}};
	std::vector<RegistryInstance> instances(100);
	for (uint32_t i=0;i<100;++i) { instances[i].batch.mesh=mesh.Value(); instances[i].batch.material=material.Value(); instances[i].instance.object_id={RenderObjectCategory::Object,i,5}; }
	Snapshot::WorldSnapshot root; root.revision=1; REQUIRE(registry.Apply(root,{&object,1},instances));
	CHECK(registry.Size()==101); CHECK(backend.Instances()->LiveCount()==1);
	const auto original=registry.Find(object.key); REQUIRE(original);
	const auto old_batch=registry.Find(instances[0].instance.object_id); REQUIRE(old_batch);
	root.revision=2; instances[0].instance.transform[3]=3; REQUIRE(registry.Apply(root,{&object,1},instances));
	CHECK(registry.Find(object.key)->object==original->object);
	CHECK(backend.Instances()->Info(registry.Find(instances[0].instance.object_id)->batch).Value().instances[0].transform[3]==3);
	CHECK_FALSE(registry.Apply(root,{&object,1},{})); CHECK(registry.Size()==101);
	root.revision=3; object.key.category=RenderObjectCategory::Unknown; CHECK_FALSE(registry.Apply(root,{&object,1},{})); CHECK(registry.Revision()==2);
	object.key.category=RenderObjectCategory::Vehicle; instances[0].instance.object_id=object.key; CHECK_FALSE(registry.Apply(root,{&object,1},instances)); CHECK(registry.Size()==101);
	REQUIRE(registry.Apply(root,{&object,1},{})); CHECK(backend.Instances()->LiveCount()==0); CHECK_FALSE(backend.Instances()->Info(old_batch->batch));
	REQUIRE(registry.Clear()); CHECK_FALSE(backend.Objects()->Info(original->object)); CHECK(registry.Size()==0); CHECK(registry.Revision()==0); REQUIRE(backend.Shutdown());
}
