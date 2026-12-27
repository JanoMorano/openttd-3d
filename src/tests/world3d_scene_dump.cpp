/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/scene/scene_dump.h"
#include "../world3d/backend/null_backend.h"
#include <iostream>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Scene;
using namespace World3D::Backend;
using nlohmann::json;
namespace {
std::string FixtureDump(bool perturb)
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); SceneRegistry registry(backend);
	if (perturb) { const auto m=backend.CreateMesh("unused"); const auto d=backend.CreateMaterial("unused"); REQUIRE(m); REQUIRE(d); REQUIRE(backend.DestroyMesh(m.Value())); REQUIRE(backend.DestroyMaterial(d.Value())); }
	MeshDescriptor triangle; triangle.positions={{0,0,0},{1,0,0},{0,1,0}}; triangle.normals.assign(3,{0,0,1}); triangle.uv0.resize(3); triangle.colours.assign(3,{1,1,1,1}); triangle.company_mask.resize(3); triangle.indices={0,1,2}; triangle.bounds={{0,0,0},{1,1,0}};
	const auto mesh=backend.Meshes()->Create(triangle,true); MaterialDescriptor description; description.mode=MaterialMode::Emissive;
	const auto material=backend.Materials()->Create(description); REQUIRE(mesh); REQUIRE(material); triangle.positions.clear();
	ObjectDescriptor a{mesh.Value(),material.Value(),{RenderObjectCategory::Object,5,13},{}}; a.transform.translation={1,2,3};
	ObjectDescriptor b=a; b.key={RenderObjectCategory::Vehicle,2,UINT64_MAX-1}; b.transform.translation={4,5,6};
	std::vector<ObjectDescriptor> objects{a,b}; std::vector<RegistryInstance> instances(2);
	for (uint32_t i=0;i<2;++i) { instances[i].batch.mesh=mesh.Value(); instances[i].batch.material=material.Value(); instances[i].instance.object_id={RenderObjectCategory::Object,20+i,i?24ULL:0x123456789abcdef0ULL}; instances[i].instance.transform[3]=i?2:-2; }
	if (perturb) { std::reverse(objects.begin(),objects.end()); std::reverse(instances.begin(),instances.end()); }
	Snapshot::WorldSnapshot root; root.revision=42; REQUIRE(registry.Apply(root,objects,instances));
	const auto dump=DumpScene(registry); REQUIRE(dump);
	CHECK(dump.Value().find(fmt::format("{}",mesh.Value().Value()))==std::string::npos); CHECK(dump.Value().find("handle")==std::string::npos);
	CHECK(dump.Value().find("/Volumes/")==std::string::npos); CHECK(dump.Value().find("Ogre")==std::string::npos); CHECK(dump.Value().find("Metal")==std::string::npos);
	const auto held=backend.Meshes()->RecordedDescriptor(mesh.Value()); REQUIRE(held); CHECK(held.Value()->positions[0].x==0);
	auto changed=*held.Value(); changed.positions[0].x=.25f; REQUIRE(backend.Meshes()->Update(mesh.Value(),changed));
	const auto updated=DumpScene(registry); REQUIRE(updated); CHECK(json::parse(updated.Value())["meshes"][0]["positions"][0][0]==.25f); CHECK(held.Value()->positions[0].x==0);
	REQUIRE(registry.Clear()); REQUIRE(backend.Shutdown()); return dump.Value();
}
std::string MultipleAssets(bool reverse)
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); SceneRegistry registry(backend);
	MeshDescriptor triangle; triangle.positions={{0,0,0},{1,0,0},{0,1,0}}; triangle.normals.assign(3,{0,0,1}); triangle.uv0.resize(3); triangle.colours.assign(3,{1,1,1,1}); triangle.company_mask.resize(3); triangle.indices={0,1,2}; triangle.bounds={{0,0,0},{1,1,0}};
	std::array<MeshHandle,2> meshes; std::array<MaterialHandle,2> materials;
	for (unsigned step=0;step<2;++step) {
		const unsigned i=reverse?1-step:step; auto geometry=triangle; geometry.positions[1].x=float(i+1); geometry.bounds.max.x=float(i+1);
		const auto mesh=backend.Meshes()->Create(geometry,false); REQUIRE(mesh); meshes[i]=mesh.Value();
		MaterialDescriptor material; material.mode=MaterialMode::Emissive; material.base_colour=i?std::array<float,4>{0,0,1,1}:std::array<float,4>{1,0,0,1};
		const auto created=backend.Materials()->Create(material); REQUIRE(created); materials[i]=created.Value();
	}
	std::vector<ObjectDescriptor> objects; std::vector<RegistryInstance> instances;
	for (uint32_t i=0;i<2;++i) {
		objects.push_back({meshes[i],materials[i],{RenderObjectCategory::Object,i+1,1},{}});
		RegistryInstance instance; instance.batch.mesh=meshes[i]; instance.batch.material=materials[i]; instance.instance.object_id={RenderObjectCategory::Object,20+i,1}; instances.push_back(instance);
	}
	if (reverse) { std::reverse(objects.begin(),objects.end()); std::reverse(instances.begin(),instances.end()); }
	Snapshot::WorldSnapshot root; root.revision=5; REQUIRE(registry.Apply(root,objects,instances)); const auto dump=DumpScene(registry); REQUIRE(dump);
	REQUIRE(registry.Clear()); REQUIRE(backend.Shutdown()); return dump.Value();
}
}
TEST_CASE("W08-016 canonical scene schema is independent of runtime handles and insertion")
{
	const auto first=FixtureDump(false),second=FixtureDump(true); CHECK(first==second);
	const auto expected=json::parse(R"JSON({
"schema":1,"revision":42,
"meshes":[{"positions":[[0,0,0],[1,0,0],[0,1,0]],"normals":[[0,0,1],[0,0,1],[0,0,1]],"uv0":[[0,0],[0,0],[0,0]],"colours":[[1,1,1,1],[1,1,1,1],[1,1,1,1]],"company_mask":[0,0,0],"tangents":[],"indices":[0,1,2],"bounds":[[0,0,0],[1,1,0]],"dynamic":true,"index_bits":16,"vertex_stride":56}],
"materials":[{"mode":3,"base_colour":[1,1,1,1],"texture":null,"roughness":0.5,"metalness":0,"alpha_cutoff":0.5,"double_sided":false,"cast_shadows":true,"receive_shadows":true}],
"objects":[{"id":[6,5,13],"mesh":0,"material":0,"layer":2,"transform":{"translation":[1,2,3],"rotation":[0,0,0,1],"scale":[1,1,1]}},{"id":[7,2,18446744073709551614],"mesh":0,"material":0,"layer":2,"transform":{"translation":[4,5,6],"rotation":[0,0,0,1],"scale":[1,1,1]}}],
"batches":[{"mesh":0,"material":0,"layer":2,"cast_shadows":true,"receive_shadows":true,"lod":0,"instances":[{"id":[6,20,1311768467463790320],"transform":[1,0,0,-2,0,1,0,0,0,0,1,0],"colour":[1,1,1,1],"company_colour":[1,1,1,1]},{"id":[6,21,24],"transform":[1,0,0,2,0,1,0,0,0,0,1,0],"colour":[1,1,1,1],"company_colour":[1,1,1,1]}]}]
})JSON");
	CHECK(json::parse(first)==expected); std::cout<<"W08-016 "<<first<<"\n";
}
TEST_CASE("W08-016 multiple asset ordinals and batch ordering ignore creation order")
{
	const auto a=MultipleAssets(false),b=MultipleAssets(true); CHECK(a==b); const auto data=json::parse(a);
	CHECK(data["meshes"].size()==2); CHECK(data["materials"].size()==2); CHECK(data["batches"].size()==2);
	CHECK(data["objects"][0]["mesh"]==0); CHECK(data["objects"][0]["material"]==1);
	CHECK(data["objects"][1]["mesh"]==1); CHECK(data["objects"][1]["material"]==0);
	CHECK(data["batches"][0]["instances"][0]["id"]==json::array({6,20,1}));
	std::cout<<"W08-016-multi "<<a<<"\n";
}
