/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/landscape/gpu_chunk_record.h"
#include "../world3d/backend/null_backend.h"
#include "../world3d/backend/ogre_backend.h"
#include "../world3d/snapshot/tile_dirty_events.h"
#include <bit>
#include <set>
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Landscape;
using namespace World3D::Backend;
using namespace World3D::Scene;
TEST_CASE("W09-012 typed material-only rebind keeps mesh and fence-retires just material")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); ResourceRetirement retirement(*backend.Fence()); GpuChunkRecord record(backend,retirement,{RenderObjectCategory::Tile,0,1}); Snapshot::WorldSnapshot root; root.revision=1; MaterialDescriptor material;
	MeshDescriptor mesh; mesh.positions={{0,0,0},{0,0,1},{1,0,0}}; mesh.normals.assign(3,{0,1,0}); mesh.uv0.resize(3); mesh.colours.assign(3,{1,1,1,1}); mesh.company_mask.resize(3); mesh.indices={0,1,2}; mesh.bounds={{0,0,0},{1,0,1}};
	REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,1,std::make_shared<const MeshDescriptor>(mesh),material)); const auto first=record.Surface(ChunkSurface::Terrain); REQUIRE(first); root.revision=2; material.base_colour={.8f,.85f,.9f,1}; REQUIRE(record.SetSurfaceMaterial(ChunkSurface::Terrain,root,2,material)); const auto second=record.Surface(ChunkSurface::Terrain); REQUIRE(second); CHECK(second->mesh==first->mesh); CHECK(second->material!=first->material); CHECK(second->object!=first->object); CHECK(backend.Meshes()->LiveCount()==1); CHECK(backend.Objects()->LiveCount()==1); CHECK(backend.Materials()->LiveCount()==2); CHECK(retirement.Pending()==1); const auto collected=retirement.Collect(); REQUIRE(collected); CHECK(collected.Value()==1); CHECK(backend.Materials()->LiveCount()==1); CHECK(backend.Meshes()->LiveCount()==1);
	CHECK_FALSE(record.SetSurfaceMaterial(ChunkSurface::Terrain,root,1,material)); material.base_colour[0]=NAN; root.revision=3; CHECK_FALSE(record.SetSurfaceMaterial(ChunkSurface::Terrain,root,3,material)); CHECK(record.Surface(ChunkSurface::Terrain)->mesh==first->mesh); REQUIRE(record.Clear()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); REQUIRE(backend.Shutdown());
}
namespace {
struct DelayedFence final : IFrameFence {
	FrameProgress frames{1,0};
	Result<FrameProgress> Progress() override { return this->frames; }
	Status WaitIdle() override { this->frames.completed=this->frames.submitted; return Status::Ok(); }
};
std::shared_ptr<const MeshDescriptor> Geometry(float height=0)
{
	MeshDescriptor m; m.positions={{0,height,0},{0,height,1},{1,height,0}}; m.normals.assign(3,{0,1,0}); m.uv0.resize(3); m.colours.assign(3,{1,1,1,1}); m.company_mask.resize(3); m.indices={0,1,2}; m.bounds={{0,height,0},{1,height,1}}; return std::make_shared<const MeshDescriptor>(std::move(m));
}
class FailingChunkSession final : public IEngineSession,public IMeshStorage,public IMaterialStorage,public IObjectStorage,public IFrameFence {
public:
	bool fail_material=false,fail_object=false;
	std::map<uint64_t,MeshInfo> meshes;
	std::set<uint64_t> materials;
	std::map<uint64_t,std::array<uint64_t,2>> objects;
	uint64_t serial=100;
	IMeshStorage *MeshStorage() override { return this; }
	IMaterialStorage *MaterialStorage() override { return this; }
	IObjectStorage *ObjectStorage() override { return this; }
	IFrameFence *Fence() override { return this; }
	Status Create(EngineStage,const RendererConfig &,const SurfaceExtent &) override { return Status::Ok(); }
	void Destroy(EngineStage) noexcept override {}
	Status Resize(const SurfaceExtent &) override { return Status::Ok(); }
	Status RenderFrame() override { return Status::Ok(); }
	Status SetPresenting(bool) override { return Status::Ok(); }
	uint32_t LiveObjectCount() const override { return uint32_t(this->meshes.size()+this->materials.size()+this->objects.size()); }
	Result<FrameProgress> Progress() override { return FrameProgress{}; }
	Status WaitIdle() override { return Status::Ok(); }
	Result<uint64_t> CreateNativeMesh(const MeshDescriptor &mesh,bool dynamic) override { const auto token=++this->serial; this->meshes.emplace(token,DescribeMesh(mesh,dynamic)); return token; }
	Status UpdateNativeMesh(uint64_t,const MeshDescriptor &) override { return Status::Ok(); }
	Status DestroyNativeMesh(uint64_t token) override { for (const auto &[id,assets]:this->objects) if (assets[0]==token) return Failure(ErrorCategory::InvalidData,"mesh still bound"); return this->meshes.erase(token)?Status::Ok():Failure(ErrorCategory::InvalidData,"stale mesh"); }
	Result<MeshInfo> NativeMeshInfo(uint64_t token) override { const auto it=this->meshes.find(token); return it==this->meshes.end()?Result<MeshInfo>(Error(ErrorCategory::InvalidData,"stale mesh")):Result<MeshInfo>(it->second); }
	Result<uint64_t> CreateNativeMaterial(const MaterialDescriptor &) override { if (this->fail_material) return Error(ErrorCategory::Internal,"injected material allocation failure"); const auto token=++this->serial; this->materials.insert(token); return token; }
	Status DestroyNativeMaterial(uint64_t token) override { for (const auto &[id,assets]:this->objects) if (assets[1]==token) return Failure(ErrorCategory::InvalidData,"material still bound"); return this->materials.erase(token)?Status::Ok():Failure(ErrorCategory::InvalidData,"stale material"); }
	Result<uint64_t> CreateNativeObject(uint64_t mesh,uint64_t material,const ObjectDescriptor &) override { if (this->fail_object) return Error(ErrorCategory::Internal,"injected Item allocation failure"); const auto token=++this->serial; this->objects.emplace(token,std::array{mesh,material}); return token; }
	Status UpdateNativeObject(uint64_t,const ObjectDescriptor &) override { return Status::Ok(); }
	Status DestroyNativeObject(uint64_t token) override { return this->objects.erase(token)?Status::Ok():Failure(ErrorCategory::InvalidData,"stale object"); }
};
}
TEST_CASE("W09-005 one tile apron edit replaces exactly affected terrain and fences old assets")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); DelayedFence fence; ResourceRetirement retirement(fence);
	Snapshot::WorldSnapshot root; root.revision=1; root.world_epoch=1; root.width=root.height=512;
	const auto mesh=Geometry(); MaterialDescriptor material; material.mode=MaterialMode::Emissive;
	const auto prototype_mesh=backend.Meshes()->Create(*mesh,false); const auto prototype_material=backend.Materials()->Create(material); REQUIRE(prototype_mesh); REQUIRE(prototype_material);
	InstanceBatchKey key; key.mesh=prototype_mesh.Value(); key.material=prototype_material.Value();
	std::map<Snapshot::ChunkAddress,std::unique_ptr<GpuChunkRecord>> records;
	std::map<Snapshot::ChunkAddress,std::array<uint64_t,3>> original;
	for (uint32_t y=0;y<3;++y) for (uint32_t x=0;x<3;++x) {
		const Snapshot::ChunkAddress address{x,y}; const RenderObjectKey owner{RenderObjectCategory::Tile,y*16*512+x*16,1}; auto record=std::make_unique<GpuChunkRecord>(backend,retirement,owner);
		REQUIRE(record->SetSurface(ChunkSurface::Terrain,root,1,mesh,material)); REQUIRE(record->SetSurface(ChunkSurface::Infrastructure,root,1,mesh,material));
		InstanceDescriptor instance; instance.object_id=owner; REQUIRE(record->SetInstances(root,1,key,{&instance,1}));
		original[address]={record->Surface(ChunkSurface::Terrain)->mesh.Value(),record->Surface(ChunkSurface::Infrastructure)->mesh.Value(),record->InstanceFor(owner).Value()}; records.emplace(address,std::move(record));
	}
	CHECK(backend.Meshes()->LiveCount()==19); CHECK(backend.Objects()->LiveCount()==18); CHECK(backend.Instances()->LiveCount()==9);
	REQUIRE(backend.BeginFrame()); REQUIRE(backend.EndFrame()); root.revision=2;
	Snapshot::TileDirtyEvents dirty; dirty.Mark({15,15,1,1},512,512); std::set<Snapshot::ChunkAddress> affected;
	for (const auto &event:dirty.Drain()) if (event.category==Snapshot::DirtyCategory::Terrain) { const auto rectangle=std::get<Snapshot::TileDirtyRectangle>(event.target); affected.insert({rectangle.x/16,rectangle.y/16}); }
	CHECK(affected==std::set<Snapshot::ChunkAddress>{{0,0},{0,1},{1,0},{1,1}});
	for (const auto &address:affected) REQUIRE(records.at(address)->SetSurface(ChunkSurface::Terrain,root,2,Geometry(.25f),material));
	for (const auto &[address,record]:records) {
		const RenderObjectKey owner{RenderObjectCategory::Tile,address.y*16*512+address.x*16,1}; const auto &before=original.at(address);
		CHECK((record->Surface(ChunkSurface::Terrain)->mesh.Value()!=before[0])==affected.contains(address)); CHECK(record->Surface(ChunkSurface::Infrastructure)->mesh.Value()==before[1]); CHECK(record->InstanceFor(owner).Value()==before[2]);
		REQUIRE(record->SetSurface(ChunkSurface::Infrastructure,root,1,mesh,material));
	}
	CHECK(retirement.Pending()==4); CHECK(backend.Meshes()->LiveCount()==23); CHECK(backend.Objects()->LiveCount()==18); const auto early=retirement.Collect(); REQUIRE(early); CHECK(early.Value()==0);
	fence.frames.completed=1; const auto done=retirement.Collect(); REQUIRE(done); CHECK(done.Value()==4); CHECK(backend.Meshes()->LiveCount()==19);
	for (auto &[address,record]:records) REQUIRE(record->Clear()); records.clear(); CHECK(backend.Objects()->LiveCount()==0); CHECK(backend.Instances()->LiveCount()==0); CHECK(backend.Meshes()->LiveCount()==1); CHECK(backend.Materials()->LiveCount()==1);
	REQUIRE(backend.Meshes()->Destroy(prototype_mesh.Value())); REQUIRE(backend.Materials()->Destroy(prototype_material.Value())); REQUIRE(backend.Shutdown());
}
TEST_CASE("W09-005 retirement backpressure stale data and wrong thread never mutate healthy bindings")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); DelayedFence fence; ResourceRetirement retirement(fence); const RenderObjectKey owner{RenderObjectCategory::Tile,0,1};
	GpuChunkRecord record(backend,retirement,owner); Snapshot::WorldSnapshot root; root.revision=1; const auto mesh=Geometry(); MaterialDescriptor material;
	REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,1,mesh,material)); const auto before=record.Surface(ChunkSurface::Terrain); REQUIRE(before);
	for (int i=0;i<256;++i) REQUIRE(retirement.Retire(1,[] { return Status::Ok(); })); root.revision=2;
	CHECK_FALSE(record.SetSurface(ChunkSurface::Terrain,root,2,mesh,material)); CHECK(record.Surface(ChunkSurface::Terrain)->object==before->object); CHECK(backend.Meshes()->LiveCount()==1);
	Status wrong=Status::Ok(); std::thread worker([&] { wrong=record.SetSurface(ChunkSurface::Terrain,root,2,mesh,material); }); worker.join(); CHECK_FALSE(wrong); CHECK(wrong.GetError().Category()==ErrorCategory::Internal);
	fence.frames.completed=1; REQUIRE(retirement.Collect()); CHECK_FALSE(record.SetSurface(ChunkSurface::Terrain,root,0,mesh,material));
	CHECK_FALSE(record.SetSurface(static_cast<ChunkSurface>(255),root,2,mesh,material)); CHECK_FALSE(record.SetSurface(ChunkSurface::Terrain,root,2,std::make_shared<const MeshDescriptor>(),material));
	REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,2,mesh,material)); root.revision=3; REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,3,nullptr,material)); CHECK_FALSE(record.Surface(ChunkSurface::Terrain));
	REQUIRE(record.Clear()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); REQUIRE(backend.Shutdown());
}
TEST_CASE("W09-005 failed staged allocation retains every owner until checked idle cleanup")
{
	auto session=std::make_unique<FailingChunkSession>(); auto *native=session.get(); OgreRenderBackend backend(std::move(session),{}); REQUIRE(backend.Initialize({100,100,100,100}));
	ResourceRetirement retirement(*backend.Fence()); GpuChunkRecord record(backend,retirement,{RenderObjectCategory::Tile,0,1}); Snapshot::WorldSnapshot root; root.revision=1; const auto mesh=Geometry(); MaterialDescriptor material;
	REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,1,mesh,material)); native->fail_material=true; root.revision=2; material.base_colour={.2f,.4f,.6f,1};
	CHECK_FALSE(record.SetSurface(ChunkSurface::Terrain,root,2,mesh,material)); CHECK_FALSE(record.Surface(ChunkSurface::Terrain)); CHECK(backend.Meshes()->LiveCount()==2); CHECK(backend.Materials()->LiveCount()==1); CHECK(backend.Objects()->LiveCount()==1);
	CHECK_FALSE(record.SetSurface(ChunkSurface::Infrastructure,root,2,mesh,material)); REQUIRE(record.Clear()); CHECK(native->LiveObjectCount()==0);
	native->fail_material=false; root.revision=3; REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,3,mesh,material)); native->fail_object=true; root.revision=4;
	CHECK_FALSE(record.SetSurface(ChunkSurface::Terrain,root,4,Geometry(.5f),material)); CHECK_FALSE(record.Surface(ChunkSurface::Terrain)); CHECK(backend.Meshes()->LiveCount()==2); CHECK(backend.Objects()->LiveCount()==1);
	REQUIRE(record.Clear()); CHECK(native->LiveObjectCount()==0); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); REQUIRE(backend.Shutdown());
}
TEST_CASE("W09-012 delayed material retirement and full queue preserve the sole owned mesh")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); DelayedFence fence; ResourceRetirement retirement(fence); GpuChunkRecord record(backend,retirement,{RenderObjectCategory::Tile,0,1}); Snapshot::WorldSnapshot root; root.revision=1; MaterialDescriptor material; REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,1,Geometry(),material)); const auto mesh=record.Surface(ChunkSurface::Terrain)->mesh;
	REQUIRE(backend.BeginFrame()); REQUIRE(backend.EndFrame()); root.revision=2; material.base_colour={.2f,.4f,.6f,1}; REQUIRE(record.SetSurfaceMaterial(ChunkSurface::Terrain,root,2,material)); const auto early=retirement.Collect(); REQUIRE(early); CHECK(early.Value()==0); CHECK(backend.Materials()->LiveCount()==2); CHECK(backend.Meshes()->LiveCount()==1); CHECK(record.Surface(ChunkSurface::Terrain)->mesh==mesh);
	for (int i=0;i<255;++i) REQUIRE(retirement.Retire(1,[] { return Status::Ok(); })); root.revision=3; material.base_colour={.7f,.8f,.9f,1}; const auto before=record.Surface(ChunkSurface::Terrain)->object; CHECK_FALSE(record.SetSurfaceMaterial(ChunkSurface::Terrain,root,3,material)); CHECK(record.Surface(ChunkSurface::Terrain)->object==before); CHECK(backend.Materials()->LiveCount()==2); CHECK(backend.Meshes()->LiveCount()==1);
	fence.frames.completed=1; const auto done=retirement.Collect(); REQUIRE(done); CHECK(done.Value()==256); CHECK(backend.Materials()->LiveCount()==1); CHECK(backend.Meshes()->LiveCount()==1); REQUIRE(record.Clear()); CHECK(backend.Meshes()->LiveCount()==0); REQUIRE(backend.Shutdown());
}
TEST_CASE("W09-012 material-only staged failures retain mesh until checked registry-before-assets cleanup")
{
	for (bool fail_object:{false,true}) {
		auto session=std::make_unique<FailingChunkSession>(); auto *native=session.get(); OgreRenderBackend backend(std::move(session),{}); REQUIRE(backend.Initialize({100,100,100,100})); ResourceRetirement retirement(*backend.Fence()); GpuChunkRecord record(backend,retirement,{RenderObjectCategory::Tile,0,1}); Snapshot::WorldSnapshot root; root.revision=1; MaterialDescriptor material; REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,1,Geometry(),material)); native->fail_material=!fail_object; native->fail_object=fail_object; root.revision=2; material.base_colour={.2f,.4f,.6f,1}; CHECK_FALSE(record.SetSurfaceMaterial(ChunkSurface::Terrain,root,2,material)); CHECK_FALSE(record.Surface(ChunkSurface::Terrain)); CHECK(backend.Meshes()->LiveCount()==1); CHECK(backend.Objects()->LiveCount()==1); CHECK(backend.Materials()->LiveCount()==(fail_object?2:1)); REQUIRE(record.Clear()); CHECK(native->LiveObjectCount()==0); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); REQUIRE(backend.Shutdown());
	}
}
TEST_CASE("W09-031 same immutable world root admits prepared surface material and instance changes while paused")
{
	NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); ResourceRetirement retirement(*backend.Fence()); GpuChunkRecord record(backend,retirement,{RenderObjectCategory::Tile,0,1}); Snapshot::WorldSnapshot source; source.revision=1; source.world_epoch=1; const auto &root=source; MaterialDescriptor material;
	REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,1,Geometry(),material)); const auto proxy=record.Surface(ChunkSurface::Terrain)->mesh; REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,2,Geometry(.25f),material)); const auto actual=record.Surface(ChunkSurface::Terrain)->mesh; CHECK(actual!=proxy); material.base_colour={.8f,.85f,.9f,1}; REQUIRE(record.SetSurfaceMaterial(ChunkSurface::Terrain,root,3,material)); CHECK(record.Surface(ChunkSurface::Terrain)->mesh==actual); CHECK_FALSE(record.SetSurface(ChunkSurface::Terrain,root,2,Geometry(.5f),material));
	const auto prototype=backend.Meshes()->Create(*Geometry(),false); const auto prototype_material=backend.Materials()->Create(material); REQUIRE(prototype); REQUIRE(prototype_material); InstanceBatchKey key; key.mesh=prototype.Value(); key.material=prototype_material.Value(); InstanceDescriptor instance; instance.object_id={RenderObjectCategory::Tile,0,1}; REQUIRE(record.SetInstances(root,1,key,{&instance,1})); const auto batch=record.InstanceFor(instance.object_id); instance.transform[3]=2; REQUIRE(record.SetInstances(root,2,key,{&instance,1})); CHECK(record.InstanceFor(instance.object_id)==batch); CHECK(backend.Instances()->Info(batch).Value().instances[0].transform[3]==2); CHECK(root.revision==1); CHECK(root.world_epoch==1);
	// A distinct next source publication fixture; the paused root stays unchanged.
	auto newer=source; newer.revision=2; REQUIRE(record.SetSurfaceMaterial(ChunkSurface::Terrain,newer,4,material)); CHECK_FALSE(record.SetSurfaceMaterial(ChunkSurface::Terrain,root,4,material)); CHECK_FALSE(record.SetSurface(ChunkSurface::Terrain,root,4,Geometry(.5f),material)); REQUIRE(record.SetInstances(newer,3,key,{&instance,1})); CHECK_FALSE(record.SetInstances(root,3,key,{&instance,1})); CHECK(root.revision==1);
	REQUIRE(retirement.Collect()); CHECK(backend.Meshes()->LiveCount()==2); REQUIRE(record.Clear()); CHECK(backend.Objects()->LiveCount()==0); CHECK(backend.Instances()->LiveCount()==0); CHECK(backend.Meshes()->LiveCount()==1); REQUIRE(backend.Meshes()->Destroy(prototype.Value())); REQUIRE(backend.Materials()->Destroy(prototype_material.Value())); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-005 immutable surface upload compacts only exact GPU vertices and preserves CPU layout")
{
	const auto bits=[](float value){return std::bit_cast<uint32_t>(value);};
	const auto same_point=[&](Vec3 a,Vec3 b){CHECK(bits(a.x)==bits(b.x));CHECK(bits(a.y)==bits(b.y));CHECK(bits(a.z)==bits(b.z));};
	const auto same_vertex=[&](const MeshDescriptor &a,size_t ia,const MeshDescriptor &b,size_t ib){
		same_point(a.positions[ia],b.positions[ib]);same_point(a.normals[ia],b.normals[ib]);
		for(unsigned c=0;c<2;++c)CHECK(bits(a.uv0[ia][c])==bits(b.uv0[ib][c]));
		for(unsigned c=0;c<4;++c)CHECK(bits(a.colours[ia][c])==bits(b.colours[ib][c]));
		CHECK(bits(a.company_mask[ia])==bits(b.company_mask[ib]));
		if(!a.tangents.empty())for(unsigned c=0;c<4;++c)CHECK(bits(a.tangents[ia][c])==bits(b.tangents[ib][c]));
	};
	// Literal3/4 expected counts are independent of the production compactor.
	for(bool tangents:{false,true})for(unsigned change=0;change<(tangents?9u:8u);++change){
		const bool degenerate=!tangents && change==7;CAPTURE(tangents,change,degenerate);
		MeshDescriptor source;source.positions={{0,0,0},{0,0,1},{1,0,0},{0,0,0},{0,0,1},{1,0,0}};
		source.normals.assign(6,{0,1,0});source.uv0.resize(6);source.colours.assign(6,{.5f,.25f,.75f,1});source.company_mask.resize(6);source.indices={0,1,2,3,4,5};
		// Deliberately non-tight bounds, including signed zero, must be copied exactly.
		source.bounds={{-1,-0.f,-1},{2,2,2}};if(tangents)source.tangents.assign(6,{1,0,0,1});
		// Public validation permits this triangle; private compaction must keep it valid.
		if(degenerate)source.positions.assign(6,{0,0,0});else switch(change){
			case 0:break;
			case 1:source.positions[3].x=.25f;break;
			case 2:source.normals[3].z=.25f;break;
			case 3:source.uv0[3][0]=.25f;break;
			case 4:source.colours[3][0]=.25f;break;
			case 5:source.company_mask[3]=.25f;break;
			case 6:source.uv0[3][0]=-0.f;break;
			case 7:source.tangents[3][3]=-1;break;
			case 8:source.tangents[3][1]=-0.f;break;
		}
		REQUIRE(ValidateMeshDescriptor(source));const auto input=std::make_shared<const MeshDescriptor>(std::move(source));const auto *address=input.get();const auto before=*input;
		NullRenderBackend backend;REQUIRE(backend.Initialize({100,100,100,100}));ResourceRetirement retirement(*backend.Fence());GpuChunkRecord record(backend,retirement,{RenderObjectCategory::Tile,0,1});Snapshot::WorldSnapshot root;root.revision=1;MaterialDescriptor material;
		REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,1,input,material));const auto surface=record.Surface(ChunkSurface::Terrain);REQUIRE(surface);
		const auto recorded=backend.Meshes()->RecordedDescriptor(surface->mesh);REQUIRE(recorded);const auto &gpu=*recorded.Value();const auto info=backend.Meshes()->Info(surface->mesh);REQUIRE(info);
		if(degenerate){CHECK(info.Value().vertices>=3);CHECK(gpu.positions.size()>=3);}else{const size_t expected=change?4:3;CHECK(info.Value().vertices==expected);CHECK(gpu.positions.size()==expected);}CHECK_FALSE(info.Value().dynamic);
		REQUIRE(ValidateMeshDescriptor(gpu));REQUIRE(gpu.indices.size()==before.indices.size());CHECK(info.Value().indices==before.indices.size());REQUIRE(gpu.tangents.empty()==before.tangents.empty());
		for(size_t corner=0;corner<before.indices.size();++corner)same_vertex(before,before.indices[corner],gpu,gpu.indices[corner]);
		same_point(before.bounds.min,gpu.bounds.min);same_point(before.bounds.max,gpu.bounds.max);same_point(before.bounds.min,info.Value().bounds.min);same_point(before.bounds.max,info.Value().bounds.max);
		CHECK(input.get()==address);CHECK(input->indices==before.indices);REQUIRE(input->positions.size()==before.positions.size());REQUIRE(input->normals.size()==before.normals.size());REQUIRE(input->uv0.size()==before.uv0.size());REQUIRE(input->colours.size()==before.colours.size());REQUIRE(input->company_mask.size()==before.company_mask.size());REQUIRE(input->tangents.size()==before.tangents.size());
		for(size_t vertex=0;vertex<before.positions.size();++vertex)same_vertex(before,vertex,*input,vertex);
		same_point(before.bounds.min,input->bounds.min);same_point(before.bounds.max,input->bounds.max);
		REQUIRE(record.Clear());CHECK(backend.Meshes()->LiveCount()==0);CHECK(backend.Materials()->LiveCount()==0);CHECK(backend.Objects()->LiveCount()==0);REQUIRE(backend.Shutdown());
	}
}

TEST_CASE("W44-008 GPU grass slot owns independent terrain mesh material and retirement")
{
	const auto grass=ChunkSurface::TerrainGrass;
	NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); DelayedFence fence; ResourceRetirement retirement(fence);
	GpuChunkRecord record(backend,retirement,{RenderObjectCategory::Tile,0,1}); Snapshot::WorldSnapshot root; root.revision=1;
	MaterialDescriptor plain,painted; painted.base_colour={.2f,.6f,.3f,1};
	REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,1,Geometry(),plain)); const auto terrain=record.Surface(ChunkSurface::Terrain); REQUIRE(terrain);
	REQUIRE(record.SetSurface(grass,root,1,Geometry(.25f),painted)); const auto first=record.Surface(grass); REQUIRE(first);
	CHECK(first->mesh!=terrain->mesh); CHECK(first->material!=terrain->material); CHECK(first->object!=terrain->object);
	CHECK(backend.Objects()->Info(first->object).Value().layer==RenderLayer::Terrain);
	CHECK(backend.Materials()->Info(terrain->material).Value().descriptor.base_colour==plain.base_colour);
	CHECK(backend.Materials()->Info(first->material).Value().descriptor.base_colour==painted.base_colour);
	CHECK(backend.Meshes()->LiveCount()==2); CHECK(backend.Materials()->LiveCount()==2); CHECK(backend.Objects()->LiveCount()==2);
	REQUIRE(backend.BeginFrame()); REQUIRE(backend.EndFrame());
	REQUIRE(record.SetSurface(grass,root,2,Geometry(.5f),painted)); const auto replacement=record.Surface(grass); REQUIRE(replacement);
	CHECK(replacement->mesh!=first->mesh); CHECK(record.Surface(ChunkSurface::Terrain)->mesh==terrain->mesh); CHECK(record.Surface(ChunkSurface::Terrain)->object==terrain->object);
	CHECK(retirement.Pending()==1); CHECK(backend.Meshes()->LiveCount()==3); REQUIRE(retirement.Collect()); CHECK(backend.Meshes()->LiveCount()==3);
	fence.frames.completed=1; REQUIRE(retirement.Collect()); CHECK_FALSE(backend.Meshes()->Info(first->mesh)); CHECK(backend.Meshes()->LiveCount()==2);
	REQUIRE(record.SetSurface(grass,root,3,nullptr,painted)); CHECK_FALSE(record.Surface(grass)); CHECK(record.Surface(ChunkSurface::Terrain)->mesh==terrain->mesh); CHECK(record.Surface(ChunkSurface::Terrain)->material==terrain->material);
	REQUIRE(record.Clear()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); CHECK(retirement.Pending()==0);
	REQUIRE(record.SetSurface(grass,root,1,Geometry(),painted)); REQUIRE(record.Clear()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); REQUIRE(backend.Shutdown());
}

TEST_CASE("W44-008 GPU indexed surface material keeps mesh and pins both texture pairs until retirement")
{
	for (const auto part:{ChunkSurface::Terrain,ChunkSurface::TerrainGrass}) {
		CAPTURE(static_cast<unsigned>(part));
		NullRenderBackend backend; REQUIRE(backend.Initialize({100,100,100,100})); DelayedFence fence; ResourceRetirement retirement(fence);
		GpuChunkRecord record(backend,retirement,{RenderObjectCategory::Tile,0,1}); Snapshot::WorldSnapshot root; root.revision=1;
		const auto index=backend.Textures()->Create({2,1,TextureFormat::R8_UNorm,{37,80}},false),next_index=backend.Textures()->Create({2,1,TextureFormat::R8_UNorm,{80,37}},false);
		const auto palette=backend.Textures()->Create({256,1,TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(1024,255)},false),next_palette=backend.Textures()->Create({256,1,TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(1024,127)},false);
		REQUIRE(index); REQUIRE(next_index); REQUIRE(palette); REQUIRE(next_palette); MaterialDescriptor material; material.texture=index.Value(); material.palette_texture=palette.Value();
		REQUIRE(record.SetSurface(part,root,1,Geometry(),material)); const auto before=record.Surface(part); REQUIRE(before);
		CHECK(backend.Objects()->Info(before->object).Value().layer==RenderLayer::Terrain);
		CHECK(backend.Materials()->Info(before->material).Value().descriptor.texture==index.Value()); CHECK(backend.Materials()->Info(before->material).Value().descriptor.palette_texture==palette.Value());
		for (const auto handle:{index.Value(),palette.Value()}) { CHECK(backend.Textures()->Info(handle).Value().native_pins==1); CHECK_FALSE(backend.Textures()->Destroy(handle)); }
		REQUIRE(backend.BeginFrame()); REQUIRE(backend.EndFrame()); material.texture=next_index.Value(); material.palette_texture=next_palette.Value();
		REQUIRE(record.SetSurfaceMaterial(part,root,2,material)); const auto after=record.Surface(part); REQUIRE(after);
		CHECK(after->mesh==before->mesh); CHECK(after->material!=before->material); CHECK(after->object!=before->object); CHECK(backend.Meshes()->LiveCount()==1); CHECK(backend.Materials()->LiveCount()==2);
		CHECK(backend.Objects()->Info(after->object).Value().layer==RenderLayer::Terrain);
		CHECK(backend.Materials()->Info(after->material).Value().descriptor.texture==next_index.Value()); CHECK(backend.Materials()->Info(after->material).Value().descriptor.palette_texture==next_palette.Value());
		REQUIRE(retirement.Collect()); CHECK(retirement.Pending()==1);
		for (const auto handle:{index.Value(),palette.Value(),next_index.Value(),next_palette.Value()}) { CHECK(backend.Textures()->Info(handle).Value().native_pins==1); CHECK_FALSE(backend.Textures()->Destroy(handle)); }
		fence.frames.completed=1; REQUIRE(retirement.Collect()); CHECK(backend.Materials()->LiveCount()==1); CHECK(backend.Meshes()->LiveCount()==1);
		for (const auto handle:{index.Value(),palette.Value()}) { CHECK(backend.Textures()->Info(handle).Value().native_pins==0); REQUIRE(backend.Textures()->Destroy(handle)); }
		for (const auto handle:{next_index.Value(),next_palette.Value()}) { CHECK(backend.Textures()->Info(handle).Value().native_pins==1); CHECK_FALSE(backend.Textures()->Destroy(handle)); }
		REQUIRE(record.Clear()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0);
		for (const auto handle:{next_index.Value(),next_palette.Value()}) { CHECK(backend.Textures()->Info(handle).Value().native_pins==0); REQUIRE(backend.Textures()->Destroy(handle)); }
		CHECK(backend.Textures()->LiveCount()==0); REQUIRE(backend.Shutdown());
	}
}

TEST_CASE("W44-008 GPU surface malformed stale and foreign indexed pairs reject with complete cleanup")
{
	for (bool material_only:{false,true}) for (unsigned invalid=0;invalid<7;++invalid) {
		CAPTURE(material_only,invalid);
		NullRenderBackend backend,foreign; REQUIRE(backend.Initialize({100,100,100,100})); REQUIRE(foreign.Initialize({100,100,100,100})); ResourceRetirement retirement(*backend.Fence());
		GpuChunkRecord record(backend,retirement,{RenderObjectCategory::Tile,0,1}); Snapshot::WorldSnapshot root; root.revision=1; MaterialDescriptor material;
		REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,1,Geometry(),material));
		const auto index=backend.Textures()->Create({2,1,TextureFormat::R8_UNorm,{37,80}},false),palette=backend.Textures()->Create({256,1,TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(1024,255)},false);
		const auto stale_index=backend.Textures()->Create({2,1,TextureFormat::R8_UNorm,{37,80}},false),stale_palette=backend.Textures()->Create({256,1,TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(1024,255)},false);
		const auto foreign_index=foreign.Textures()->Create({2,1,TextureFormat::R8_UNorm,{37,80}},false),foreign_palette=foreign.Textures()->Create({256,1,TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(1024,255)},false);
		REQUIRE(index); REQUIRE(palette); REQUIRE(stale_index); REQUIRE(stale_palette); REQUIRE(foreign_index); REQUIRE(foreign_palette); REQUIRE(backend.Textures()->Destroy(stale_index.Value())); REQUIRE(backend.Textures()->Destroy(stale_palette.Value()));
		material.texture=index.Value(); material.palette_texture=palette.Value();
		switch (invalid) {
			case 0:material.texture={};break;
			case 1:material.texture=palette.Value();break;
			case 2:material.palette_texture=index.Value();break;
			case 3:material.texture=stale_index.Value();break;
			case 4:material.palette_texture=stale_palette.Value();break;
			case 5:material.texture=foreign_index.Value();break;
			case 6:material.palette_texture=foreign_palette.Value();break;
		}
		const auto rejected=material_only?record.SetSurfaceMaterial(ChunkSurface::Terrain,root,2,material):record.SetSurface(ChunkSurface::Terrain,root,2,Geometry(.5f),material);
		REQUIRE_FALSE(rejected); CHECK(rejected.GetError().Category()==ErrorCategory::InvalidData); REQUIRE(record.Clear());
		CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); CHECK(retirement.Pending()==0);
		for (const auto handle:{index.Value(),palette.Value()}) { CHECK(backend.Textures()->Info(handle).Value().native_pins==0); REQUIRE(backend.Textures()->Destroy(handle)); }
		REQUIRE(foreign.Textures()->Destroy(foreign_index.Value())); REQUIRE(foreign.Textures()->Destroy(foreign_palette.Value())); CHECK(backend.Textures()->LiveCount()==0); REQUIRE(backend.Shutdown()); REQUIRE(foreign.Shutdown());
	}
}

TEST_CASE("W44-008 GPU grass staged allocation failures keep owners until checked clear")
{
	const auto grass=ChunkSurface::TerrainGrass;
	for (bool material_only:{false,true}) for (bool fail_object:{false,true}) {
		CAPTURE(material_only,fail_object);
		auto session=std::make_unique<FailingChunkSession>(); auto *native=session.get(); OgreRenderBackend backend(std::move(session),{}); REQUIRE(backend.Initialize({100,100,100,100})); ResourceRetirement retirement(*backend.Fence());
		GpuChunkRecord record(backend,retirement,{RenderObjectCategory::Tile,0,1}); Snapshot::WorldSnapshot root; root.revision=1; MaterialDescriptor material;
		REQUIRE(record.SetSurface(ChunkSurface::Terrain,root,1,Geometry(),material)); REQUIRE(record.SetSurface(grass,root,1,Geometry(.25f),material));
		native->fail_material=!fail_object; native->fail_object=fail_object; material.base_colour={.2f,.4f,.6f,1};
		const auto rejected=material_only?record.SetSurfaceMaterial(grass,root,2,material):record.SetSurface(grass,root,2,Geometry(.5f),material);
		REQUIRE_FALSE(rejected); CHECK_FALSE(record.Surface(grass)); CHECK_FALSE(record.SetSurface(grass,root,3,Geometry(),material));
		CHECK(backend.Meshes()->LiveCount()==(material_only?2:3)); CHECK(backend.Materials()->LiveCount()==(fail_object?3:2)); CHECK(backend.Objects()->LiveCount()==2);
		REQUIRE(record.Clear()); CHECK(backend.Meshes()->LiveCount()==0); CHECK(backend.Materials()->LiveCount()==0); CHECK(backend.Objects()->LiveCount()==0); CHECK(native->LiveObjectCount()==0); REQUIRE(backend.Shutdown());
	}
}
