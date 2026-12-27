/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/backend/object_resources.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/backend/ogre_backend.h"
#include <thread>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Backend;
TEST_CASE("W08-008 objects update independently and reject stale or invalid mutations")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100}));
	IRenderBackend &facade=backend; auto *objects=facade.Objects(); REQUIRE(objects);
	Scene::MeshDescriptor triangle; triangle.positions={{0,0,0},{1,0,0},{0,1,0}}; triangle.normals.resize(3); triangle.uv0.resize(3); triangle.colours.resize(3); triangle.company_mask.resize(3); triangle.indices={0,1,2};
	const auto mesh=facade.Meshes()->Create(triangle,false); const auto material=facade.Materials()->Create({}); REQUIRE(mesh); REQUIRE(material);
	ObjectDescriptor a{mesh.Value(),material.Value(),{RenderObjectCategory::Object,1,1}};
	ObjectDescriptor b=a; b.key.authoritative_id=2; b.transform.translation.x=4;
	const auto first=objects->Create(a),second=objects->Create(b); REQUIRE(first); REQUIRE(second);
	a.transform.translation.x=-3; REQUIRE(objects->Update(first.Value(),a));
	CHECK(objects->Info(first.Value()).Value().transform.translation.x==-3);
	CHECK(objects->Info(second.Value()).Value().transform.translation.x==4);
	CHECK(objects->Info(second.Value()).Value().key.authoritative_id==2);
	CHECK(facade.Meshes()->LiveCount()==1); CHECK(facade.Materials()->LiveCount()==1);
	a.transform.rotation={0,0,0,0}; CHECK_FALSE(objects->Update(first.Value(),a)); a.transform.rotation={0,0,0,1};
	a.key.generation=0; CHECK_FALSE(objects->Create(a)); a.key.generation=1;
	a.layer=static_cast<Scene::RenderLayer>(255); CHECK_FALSE(objects->Create(a)); a.layer=Scene::RenderLayer::OpaqueObjects;
	a.key.authoritative_id=3; CHECK_FALSE(objects->Update(first.Value(),a)); a.key.authoritative_id=1;
	Status wrong=Status::Ok(); std::thread worker([&] { wrong=objects->Destroy(first.Value()); }); worker.join(); CHECK_FALSE(wrong);
	REQUIRE(backend.BeginFrame()); CHECK_FALSE(objects->Destroy(first.Value())); REQUIRE(backend.EndFrame());
	REQUIRE(objects->Destroy(first.Value())); CHECK_FALSE(objects->Info(first.Value()));
	CHECK(objects->Info(second.Value()).Value().transform.translation.x==4); CHECK(objects->LiveCount()==1);
	REQUIRE(backend.Resize({200,200,200,200})); CHECK(objects->LiveCount()==0); CHECK_FALSE(objects->Info(second.Value()));
	CHECK_FALSE(objects->Create(b)); REQUIRE(backend.Shutdown());
}

namespace {
class ResizeObjectSession final : public IEngineSession,public IMeshStorage,public IMaterialStorage,public IObjectStorage {
public:
	std::vector<int> order;
	bool native_object=false;
	MeshInfo mesh_info;
	IMeshStorage *MeshStorage() override { return this; }
	IMaterialStorage *MaterialStorage() override { return this; }
	IObjectStorage *ObjectStorage() override { return this; }
	Status Create(EngineStage,const RendererConfig &,const SurfaceExtent &) override { return Status::Ok(); }
	void Destroy(EngineStage) noexcept override {}
	Status Resize(const SurfaceExtent &) override { this->order.push_back(4); this->native_object=false; return Status::Ok(); }
	Status RenderFrame() override { return Status::Ok(); }
	Status SetPresenting(bool) override { return Status::Ok(); }
	uint32_t LiveObjectCount() const override { return this->native_object?1:0; }
	Result<uint64_t> CreateNativeMesh(const Scene::MeshDescriptor &mesh,bool dynamic) override { this->mesh_info=DescribeMesh(mesh,dynamic); return uint64_t{100}; }
	Status UpdateNativeMesh(uint64_t,const Scene::MeshDescriptor &) override { return Status::Ok(); }
	Status DestroyNativeMesh(uint64_t) override { this->order.push_back(2); return Status::Ok(); }
	Result<MeshInfo> NativeMeshInfo(uint64_t) override { return this->mesh_info; }
	Result<uint64_t> CreateNativeMaterial(const Scene::MaterialDescriptor &) override { return uint64_t{200}; }
	Status DestroyNativeMaterial(uint64_t) override { this->order.push_back(3); return Status::Ok(); }
	Result<uint64_t> CreateNativeObject(uint64_t,uint64_t,const ObjectDescriptor &) override { this->native_object=true; return uint64_t{1}; }
	Status UpdateNativeObject(uint64_t,const ObjectDescriptor &) override { return Status::Ok(); }
	Status DestroyNativeObject(uint64_t) override { this->order.push_back(1); this->native_object=false; return Status::Ok(); }
};
}
TEST_CASE("W08-020 Ogre resize invalidates ordinary objects before reused native tokens and assets")
{
	auto session=std::make_unique<ResizeObjectSession>(); auto *native=session.get(); OgreRenderBackend backend(std::move(session),{});
	REQUIRE(backend.Initialize({100,100,100,100}));
	Scene::MeshDescriptor triangle; triangle.positions={{0,0,0},{1,0,0},{0,1,0}}; triangle.normals.resize(3); triangle.uv0.resize(3); triangle.colours.resize(3); triangle.company_mask.resize(3); triangle.indices={0,1,2};
	const auto create=[&] {
		const auto mesh=backend.Meshes()->Create(triangle,false); const auto material=backend.Materials()->Create({}); REQUIRE(mesh); REQUIRE(material);
		return ObjectDescriptor{mesh.Value(),material.Value(),{RenderObjectCategory::Object,1,1},{}};
	};
	const auto first=create(); const auto old=backend.Objects()->Create(first); REQUIRE(old);
	REQUIRE(backend.Resize({200,200,200,200})); CHECK(native->order==std::vector<int>{1,2,3,4}); CHECK(backend.Objects()->LiveCount()==0);
	CHECK_FALSE(backend.Objects()->Info(old.Value())); CHECK_FALSE(backend.Objects()->Update(old.Value(),first));
	const auto next=create(); const auto current=backend.Objects()->Create(next); REQUIRE(current); CHECK(current.Value()!=old.Value());
	const auto calls=native->order.size(); CHECK_FALSE(backend.Objects()->Destroy(old.Value())); CHECK(native->order.size()==calls); CHECK(native->native_object);
	CHECK(backend.Objects()->Info(current.Value())); REQUIRE(backend.Objects()->Destroy(current.Value())); CHECK_FALSE(native->native_object);
	REQUIRE(backend.Shutdown());
}
