/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/backend/mesh_resources.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/backend/ogre_backend.h"
#include "../world3d/scene/compact_owned_mesh.h"
#include <bit>
#include <thread>
#include "../safeguards.h"

using namespace World3D::Backend;
using namespace World3D::Scene;
static_assert(!std::is_copy_constructible_v<MeshResources>);

namespace {
MeshDescriptor Triangle()
{
	MeshDescriptor mesh;
	mesh.positions = {{-0.5f, -0.5f, 0}, {0.5f, -0.5f, 0}, {0, 0.5f, 0}};
	mesh.normals.assign(3, {0, 0, 1});
	mesh.uv0.resize(3);
	mesh.colours.assign(3, {1, 1, 1, 1});
	mesh.company_mask.resize(3);
	mesh.indices = {0, 1, 2};
	mesh.bounds = {{-0.5f, -0.5f, 0}, {0.5f, 0.5f, 0}};
	return mesh;
}

struct Fixture {
	LifecycleGuard lifecycle;
	RenderThreadGuard thread;
	MeshResources resources{lifecycle, thread, nullptr, true};
	Fixture() { thread.Claim(); lifecycle.Completed(LifecycleCall::Initialize); }
};

void ErrorIs(const Status &status, ErrorCategory category)
{
	REQUIRE_FALSE(status);
	CHECK(status.GetError().Category() == category);
}
}

TEST_CASE("W44-010 compaction preserves first-encounter order and every vertex attribute bit")
{
	const auto bits=[](float a,float b){CHECK(std::bit_cast<uint32_t>(a)==std::bit_cast<uint32_t>(b));};
	const auto point=[&](const auto &a,const auto &b){bits(a.x,b.x);bits(a.y,b.y);bits(a.z,b.z);};
	for(unsigned mode=0;mode<9;++mode){CAPTURE(mode);auto input=Triangle();input.positions[0].x=0;input.tangents.assign(3,{1,0,0,1});
		const auto duplicate=[](auto &rows){const auto original=rows;rows.insert(rows.end(),original.begin(),original.end());};
		duplicate(input.positions);duplicate(input.normals);duplicate(input.tangents);duplicate(input.uv0);duplicate(input.colours);duplicate(input.company_mask);input.indices={5,3,4,2,0,1};
		if(mode==1)input.normals[0].x=.25f;
		if(mode==2)input.uv0[0][0]=.5f;
		if(mode==3)input.colours[0][0]=.5f;
		if(mode==4)input.company_mask[0]=.5f;
		if(mode==5)input.tangents[0][3]=-1;
		if(mode==6)input.positions[0].x=-0.f;
		if(mode==7)input.uv0[0][1]=-0.f;
		if(mode==8)input.tangents[0][1]=-0.f;
		const auto out=CompactOwnedMesh(input);CHECK(out.positions.size()==(mode?4:3));CHECK(out.indices==(mode?std::vector<uint32_t>{0,1,2,0,3,2}:std::vector<uint32_t>{0,1,2,0,1,2}));
		point(out.bounds.min,input.bounds.min);point(out.bounds.max,input.bounds.max);
		for(size_t i=0;i<input.indices.size();++i){const auto from=input.indices[i],to=out.indices[i];point(out.positions[to],input.positions[from]);point(out.normals[to],input.normals[from]);for(unsigned c=0;c<4;++c){bits(out.tangents[to][c],input.tangents[from][c]);bits(out.colours[to][c],input.colours[from][c]);}for(unsigned c=0;c<2;++c)bits(out.uv0[to][c],input.uv0[from][c]);bits(out.company_mask[to],input.company_mask[from]);}
	}
	auto degenerate=Triangle();degenerate.positions.assign(3,{0,0,0});degenerate.indices={2,1,0};const auto unchanged=CompactOwnedMesh(degenerate);CHECK(unchanged.positions.size()==3);CHECK(unchanged.indices==degenerate.indices);
}

TEST_CASE("W08-005 copied metadata generations and live counts")
{
	Fixture f;
	auto source = Triangle();
	CHECK(f.resources.LiveCount() == 0);
	const auto a = f.resources.Create(source, false);
	const auto b = f.resources.Create(source, true);
	REQUIRE(a); REQUIRE(b);
	CHECK(f.resources.LiveCount() == 2);
	source.bounds.min.x = -900;
	const auto info = f.resources.Info(a.Value());
	REQUIRE(info);
	CHECK(info.Value().bounds.min.x == -0.5f);
	CHECK(info.Value().vertices == 3);
	CHECK(info.Value().indices == 3);
	CHECK(info.Value().vertex_stride == 56);
	CHECK(info.Value().index_width == IndexWidth::Bits16);
	CHECK_FALSE(info.Value().dynamic);
	REQUIRE(f.resources.Destroy(a.Value()));
	CHECK(f.resources.LiveCount() == 1);
	const auto stale = f.resources.Info(a.Value());
	REQUIRE_FALSE(stale);
	CHECK(stale.GetError().Category() == ErrorCategory::InvalidData);
	ErrorIs(f.resources.Destroy(a.Value()), ErrorCategory::InvalidData);
	const auto reused = f.resources.Create(Triangle(), false);
	REQUIRE(reused);
	CHECK(reused.Value().Index() == a.Value().Index());
	CHECK(reused.Value().Generation() != a.Value().Generation());
	REQUIRE(f.resources.Destroy(reused.Value()));
	REQUIRE(f.resources.Destroy(b.Value()));
	CHECK(f.resources.LiveCount() == 0);
}

TEST_CASE("W08-005 descriptor and dynamic layout validation")
{
	Fixture f;
	auto mesh = Triangle();
	const auto fixed = f.resources.Create(mesh, false);
	const auto dynamic = f.resources.Create(mesh, true);
	REQUIRE(fixed); REQUIRE(dynamic);
	mesh.positions[0].x = -0.25f;
	ErrorIs(f.resources.Update(fixed.Value(), mesh), ErrorCategory::Unsupported);
	REQUIRE(f.resources.Update(dynamic.Value(), mesh));
	mesh.tangents.assign(3, {1, 0, 0, 1});
	ErrorIs(f.resources.Update(dynamic.Value(), mesh), ErrorCategory::Unsupported);
	const auto tangent = f.resources.Create(mesh, true);
	REQUIRE(tangent);
	REQUIRE(f.resources.Info(tangent.Value()));
	CHECK(f.resources.Info(tangent.Value()).Value().vertex_stride == 72);
	mesh.indices = {0, 1, 2, 0, 1, 2};
	ErrorIs(f.resources.Update(tangent.Value(), mesh), ErrorCategory::Unsupported);
	mesh.indices = {0, 1, 999};
	const auto bad = f.resources.Create(mesh, true);
	REQUIRE_FALSE(bad);
	CHECK(bad.GetError().Category() == ErrorCategory::InvalidData);
	ErrorIs(f.resources.Update(dynamic.Value(), mesh), ErrorCategory::InvalidData);
	ErrorIs(f.resources.Update({}, Triangle()), ErrorCategory::InvalidData);
	CHECK(f.resources.LiveCount() == 3);
	f.resources.ReleaseAll();
	CHECK(f.resources.LiveCount() == 0);
	const auto fresh = f.resources.Create(Triangle(), true);
	REQUIRE(fresh);
	CHECK(fresh.Value() != dynamic.Value());
}

TEST_CASE("W08-005 owner and ready admission precede resource mutation")
{
	Fixture f;
	const auto h = f.resources.Create(Triangle(), true);
	REQUIRE(h);
	std::optional<ErrorCategory> result;
	std::thread worker([&] {
		const auto rejected = f.resources.Create(Triangle(), true);
		if (!rejected) result = rejected.GetError().Category();
	});
	worker.join();
	REQUIRE(result);
	CHECK(*result == ErrorCategory::Internal);
	CHECK(f.resources.LiveCount() == 1);
	f.lifecycle.Completed(LifecycleCall::BeginFrame);
	ErrorIs(f.resources.Update(h.Value(), Triangle()), ErrorCategory::Internal);
	ErrorIs(f.resources.Destroy(h.Value()), ErrorCategory::Internal);
	CHECK(f.resources.LiveCount() == 1);
	f.lifecycle.Completed(LifecycleCall::EndFrame);
	f.resources.ReleaseAll();
	f.lifecycle.Completed(LifecycleCall::Shutdown);
	const auto rejected = f.resources.Create(Triangle(), true);
	REQUIRE_FALSE(rejected);
	CHECK(rejected.GetError().Category() == ErrorCategory::Internal);
}

TEST_CASE("W08-005 index width follows vertex count not maximum used index")
{
	Fixture f;
	for (size_t count : {65536u, 65537u}) {
		auto mesh = Triangle();
		mesh.positions.resize(count);
		mesh.normals.resize(count);
		mesh.uv0.resize(count);
		mesh.colours.resize(count);
		mesh.company_mask.resize(count);
		const auto h = f.resources.Create(mesh, false);
		REQUIRE(h);
		const auto info = f.resources.Info(h.Value());
		REQUIRE(info);
		CHECK(info.Value().vertices == count);
		CHECK(info.Value().index_width == (count == 65536 ? IndexWidth::Bits16 : IndexWidth::Bits32));
		REQUIRE(f.resources.Destroy(h.Value()));
	}
}

TEST_CASE("W08-005 Null facade preserves named diagnostics without handle aliasing")
{
	NullRenderBackend backend;
	IRenderBackend &facade = backend;
	REQUIRE(backend.Initialize({256,256,256,256}));
	REQUIRE(facade.Meshes() != nullptr);
	const auto named = backend.CreateMesh("legacy diagnostic");
	const auto mesh = facade.Meshes()->Create(Triangle(),true);
	REQUIRE(named); REQUIRE(mesh);
	CHECK(named.Value() != mesh.Value());
	CHECK(backend.LiveMeshes() == 2);
	REQUIRE(backend.Resize({128,128,256,256}));
	CHECK(backend.LiveMeshes() == 1);
	const auto stale = facade.Meshes()->Info(mesh.Value());
	REQUIRE_FALSE(stale);
	CHECK(stale.GetError().Category() == ErrorCategory::InvalidData);
	REQUIRE(backend.DestroyMesh(named.Value()));
	const auto fresh = facade.Meshes()->Create(Triangle(),false);
	REQUIRE(fresh);
	CHECK(fresh.Value() != mesh.Value());
	REQUIRE(backend.Shutdown());
	CHECK(backend.LiveMeshes() == 0);
}

namespace {
/** Callback contract only, not a substitute for the separate physical Metal test. */
class StorageSession final : public IEngineSession, public IMeshStorage {
public:
	IMeshStorage *MeshStorage() override { return this; }
	Status Create(EngineStage, const RendererConfig &, const SurfaceExtent &) override { return Status::Ok(); }
	void Destroy(EngineStage) noexcept override {}
	Status Resize(const SurfaceExtent &) override { return Status::Ok(); }
	Status RenderFrame() override { return Status::Ok(); }
	Status SetPresenting(bool) override { return Status::Ok(); }
	uint32_t LiveObjectCount() const override { return 0; }
	Result<uint64_t> CreateNativeMesh(const MeshDescriptor &mesh, bool dynamic) override
	{
		++creates;
		if (fail_create) return Error(ErrorCategory::MissingResource,"scripted allocation failure");
		last_source = mesh; info = DescribeMesh(mesh,dynamic); ++live;
		return ++token;
	}
	Status UpdateNativeMesh(uint64_t received, const MeshDescriptor &mesh) override
	{
		last_token = received; ++updates;
		if (fail_update) return Failure(ErrorCategory::Internal,"scripted upload failure");
		last_source = mesh; info = DescribeMesh(mesh,true); return Status::Ok();
	}
	Status DestroyNativeMesh(uint64_t received) override
	{
		last_token = received; ++destroys;
		if (fail_destroy) return Failure(ErrorCategory::Internal,"scripted destroy failure");
		--live; return Status::Ok();
	}
	Result<MeshInfo> NativeMeshInfo(uint64_t received) override { last_token = received; return info; }
	bool fail_create = false, fail_update = false, fail_destroy = false;
	size_t creates=0,updates=0,destroys=0,live=0;
	uint64_t token=100,last_token=0;
	MeshDescriptor last_source;
	MeshInfo info;
};
}

TEST_CASE("W08-005 Ogre facade hides tokens propagates failures and drains before resize")
{
	auto session = std::make_unique<StorageSession>(); auto *storage = session.get();
	OgreRenderBackend backend(std::move(session),{});
	REQUIRE(backend.Initialize({256,256,256,256}));
	auto &meshes = *backend.Meshes();
	storage->fail_create = true;
	const auto failed = meshes.Create(Triangle(),true);
	REQUIRE_FALSE(failed); CHECK(failed.GetError().Category() == ErrorCategory::MissingResource);
	CHECK(meshes.LiveCount() == 0);
	storage->fail_create = false;
	auto source = Triangle(); const auto h = meshes.Create(source,true);
	REQUIRE(h); CHECK(h.Value().Value() != storage->token);
	source.positions[0].x = -.1f;
	CHECK(storage->last_source.positions[0].x == -.5f);
	storage->fail_update = true;
	ErrorIs(meshes.Update(h.Value(),source),ErrorCategory::Internal);
	CHECK(storage->last_token == 101);
	CHECK(storage->last_source.positions[0].x == -.5f);
	storage->fail_update = false; REQUIRE(meshes.Update(h.Value(),source));
	CHECK(storage->last_source.positions[0].x == -.1f);
	storage->fail_destroy = true;
	ErrorIs(meshes.Destroy(h.Value()),ErrorCategory::Internal);
	CHECK(meshes.LiveCount() == 1); CHECK(storage->live == 1);
	storage->fail_destroy = false;
	REQUIRE(backend.Resize({128,128,256,256}));
	CHECK(meshes.LiveCount() == 0); CHECK(storage->live == 0);
	const auto fresh = meshes.Create(Triangle(),false); REQUIRE(fresh);
	CHECK(fresh.Value() != h.Value());
	const auto stale = meshes.Info(h.Value()); REQUIRE_FALSE(stale);
	CHECK(stale.GetError().Category() == ErrorCategory::InvalidData);
	REQUIRE(backend.Shutdown()); CHECK(storage->live == 0); CHECK(meshes.LiveCount() == 0);
}
