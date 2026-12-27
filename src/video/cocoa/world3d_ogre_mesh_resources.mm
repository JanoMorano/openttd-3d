/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "world3d_ogre_mesh_resources.h"
#include "OgreMesh2.h"
#include "OgreMeshManager2.h"
#include "OgreSubMesh2.h"
#include "OgreRoot.h"
#include "OgreItem.h"
#include "OgreSceneNode.h"
#include "OgreRenderSystem.h"
#include "Vao/OgreVaoManager.h"
#include "Vao/OgreVertexArrayObject.h"
#include "Vao/OgreVertexBufferPacked.h"
#include "Vao/OgreIndexBufferPacked.h"
#include <cmath>
#include <cstring>
#include <limits>

using namespace World3D::Backend;
using namespace World3D::Scene;

namespace {
struct AlignedFree { void operator()(void *p) const { OGRE_FREE_SIMD(p, Ogre::MEMCATEGORY_GEOMETRY); } };
using AlignedData = std::unique_ptr<void, AlignedFree>;
AlignedData Allocate(size_t bytes) { return AlignedData(OGRE_MALLOC_SIMD(bytes, Ogre::MEMCATEGORY_GEOMETRY)); }
constexpr std::array<float,12> Identity{1,0,0,0,0,1,0,0,0,0,1,0};

std::optional<World3D::Bounds3> TransformBounds(const World3D::Bounds3 &bounds,const std::array<float,12> &matrix)
{
	double low[3]{INFINITY,INFINITY,INFINITY},high[3]{-INFINITY,-INFINITY,-INFINITY};
	for (int corner=0;corner<8;++corner) {
		const double p[]{corner&1?bounds.max.x:bounds.min.x,corner&2?bounds.max.y:bounds.min.y,corner&4?bounds.max.z:bounds.min.z};
		for (int row=0;row<3;++row) {
			const auto *m=&matrix[row*4]; const double value=m[0]*p[0]+m[1]*p[1]+m[2]*p[2]+m[3];
			if (!std::isfinite(value) || std::abs(value)>std::numeric_limits<float>::max()) return {};
			low[row]=std::min(low[row],value); high[row]=std::max(high[row],value);
		}
	}
	return World3D::Bounds3{{float(low[0]),float(low[1]),float(low[2])},{float(high[0]),float(high[1]),float(high[2])}};
}

AlignedData PackVertices(const MeshDescriptor &mesh)
{
	const MeshInfo info = DescribeMesh(mesh, false);
	AlignedData data = Allocate(info.vertices * info.vertex_stride);
	float *out = static_cast<float *>(data.get());
	for (size_t i = 0; i < info.vertices; ++i) {
		const World3D::Vec3 &p = mesh.positions[i], &n = mesh.normals[i];
		for (float value : {p.x,p.y,p.z,n.x,n.y,n.z}) *out++ = value;
		for (float value : mesh.uv0[i]) *out++ = value;
		for (float value : mesh.colours[i]) *out++ = value;
		*out++ = mesh.company_mask[i];
		*out++ = 0; // Padding for the Metal-compatible second UV channel.
		if (!mesh.tangents.empty()) for (float value : mesh.tangents[i]) *out++ = value;
	}
	return data;
}

AlignedData PackIndices(const MeshDescriptor &mesh)
{
	const bool wide = GetIndexWidth(mesh) == IndexWidth::Bits32;
	AlignedData data = Allocate(mesh.indices.size() * (wide ? 4u : 2u));
	if (wide) std::memcpy(data.get(),mesh.indices.data(),mesh.indices.size()*4);
	else {
		auto *out = static_cast<uint16_t *>(data.get());
		for (uint32_t index : mesh.indices) *out++ = static_cast<uint16_t>(index);
	}
	return data;
}

Ogre::Aabb ToAabb(const World3D::Bounds3 &bounds)
{
	const Ogre::Vector3 centre(static_cast<float>((double(bounds.min.x)+bounds.max.x)*.5), static_cast<float>((double(bounds.min.y)+bounds.max.y)*.5), static_cast<float>((double(bounds.min.z)+bounds.max.z)*.5));
	const Ogre::Vector3 half(static_cast<float>((double(bounds.max.x)-bounds.min.x)*.5), static_cast<float>((double(bounds.max.y)-bounds.min.y)*.5), static_cast<float>((double(bounds.max.z)-bounds.min.z)*.5));
	return Ogre::Aabb(centre,half);
}
void SetBounds(const Ogre::MeshPtr &mesh, const World3D::Bounds3 &bounds)
{
	const auto box=ToAabb(bounds); const auto half=box.mHalfSize;
	mesh->_setBounds(box,false);
	const double radius = std::sqrt(double(half.x)*half.x + double(half.y)*half.y + double(half.z)*half.z);
	mesh->_setBoundingSphereRadius(static_cast<float>(std::min(radius,double(std::numeric_limits<float>::max()))));
}
}

struct World3DOgreMeshResources::Impl {
	struct Binding { Ogre::Item *item; std::array<float,12> transform; };
	struct Entry { Ogre::MeshPtr mesh; MeshInfo info; std::vector<Binding> bindings; };
	Ogre::VaoManager *vao;
	RenderThreadGuard thread;
	ResourceTable<ResourceKind::Mesh, Entry> table;
	std::vector<MeshHandle> live;
	uint64_t serial = 0;
	explicit Impl(Ogre::Root &root) : vao(root.getRenderSystem()->getVaoManager()) { thread.Claim(); }
};

World3DOgreMeshResources::World3DOgreMeshResources(Ogre::Root &root) : impl(std::make_unique<Impl>(root)) {}
World3DOgreMeshResources::~World3DOgreMeshResources() { this->Clear(); }

Result<uint64_t> World3DOgreMeshResources::CreateNativeMesh(const MeshDescriptor &descriptor, bool dynamic)
{
	const Status admitted = this->impl->thread.Admit("create native mesh");
	if (!admitted) return admitted.GetError();
	if (!ValidateMeshDescriptor(descriptor)) return Error(ErrorCategory::InvalidData,"invalid native mesh descriptor");
	Ogre::MeshPtr mesh;
	Ogre::VertexBufferPacked *vertices = nullptr;
	Ogre::IndexBufferPacked *indices = nullptr;
	Ogre::VertexArrayObject *vao = nullptr;
	bool installed = false;
	try {
		const MeshInfo info = DescribeMesh(descriptor,dynamic);
		AlignedData vertexData = PackVertices(descriptor), indexData = PackIndices(descriptor);
		Ogre::VertexElement2Vec elements;
		elements.emplace_back(Ogre::VET_FLOAT3,Ogre::VES_POSITION);
		elements.emplace_back(Ogre::VET_FLOAT3,Ogre::VES_NORMAL);
		elements.emplace_back(Ogre::VET_FLOAT2,Ogre::VES_TEXTURE_COORDINATES);
		elements.emplace_back(Ogre::VET_FLOAT4,Ogre::VES_DIFFUSE);
		elements.emplace_back(Ogre::VET_FLOAT2,Ogre::VES_TEXTURE_COORDINATES);
		if (!descriptor.tangents.empty()) elements.emplace_back(Ogre::VET_FLOAT4,Ogre::VES_TANGENT);
		const auto type = dynamic ? Ogre::BT_DYNAMIC_DEFAULT : Ogre::BT_IMMUTABLE;
		vertices = this->impl->vao->createVertexBuffer(elements,info.vertices,type,vertexData.get(),false);
		indices = this->impl->vao->createIndexBuffer(info.index_width == IndexWidth::Bits16 ? Ogre::IT_16BIT : Ogre::IT_32BIT,info.indices,type,indexData.get(),false);
		Ogre::VertexBufferPackedVec buffers; buffers.push_back(vertices);
		vao = this->impl->vao->createVertexArrayObject(buffers,indices,Ogre::OT_TRIANGLE_LIST);
		mesh = Ogre::MeshManager::getSingleton().createManual("World3DMesh"+std::to_string(++this->impl->serial),Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);
		auto *sub = mesh->createSubMesh();
		sub->mVao[Ogre::VpNormal].push_back(vao);
		installed = true; // Mesh now owns VAO and both buffers, including exception teardown.
		sub->mVao[Ogre::VpShadow] = sub->mVao[Ogre::VpNormal];
		SetBounds(mesh,descriptor.bounds);
		const auto handle = this->impl->table.Create(Impl::Entry{mesh,info,{}});
		this->impl->live.push_back(handle);
		return handle.Value();
	} catch (const std::exception &e) {
		if (mesh) Ogre::MeshManager::getSingleton().remove(mesh->getHandle());
		if (!installed) {
			if (vao != nullptr) this->impl->vao->destroyVertexArrayObject(vao);
			if (indices != nullptr) this->impl->vao->destroyIndexBuffer(indices);
			if (vertices != nullptr) this->impl->vao->destroyVertexBuffer(vertices);
		}
		return Error(ErrorCategory::Internal,e.what());
	}
}

Status World3DOgreMeshResources::UpdateNativeMesh(uint64_t token, const MeshDescriptor &descriptor)
{
	const Status admitted = this->impl->thread.Admit("update native mesh");
	if (!admitted) return admitted;
	auto *entry = this->impl->table.Get(MeshHandle::FromValue(token));
	if (entry == nullptr || !ValidateMeshDescriptor(descriptor)) return Failure(ErrorCategory::InvalidData,"stale native mesh or invalid descriptor");
	const auto next = DescribeMesh(descriptor,true);
	if (!entry->info.dynamic || next.vertices != entry->info.vertices || next.indices != entry->info.indices || next.vertex_stride != entry->info.vertex_stride || next.index_width != entry->info.index_width) return Failure(ErrorCategory::Unsupported,"immutable native mesh or changed dynamic layout");
	try {
		std::vector<Ogre::Aabb> boxes;
		for (const auto &binding:entry->bindings) {
			const auto local=TransformBounds(descriptor.bounds,binding.transform);
			if (!local) return Failure(ErrorCategory::InvalidData,"updated instance bounds overflow");
			if (auto *node=binding.item->getParentSceneNode()) {
				const auto &parent=node->_getFullTransformUpdated(); std::array<float,12> matrix{};
				for (size_t row=0;row<3;++row) for (size_t column=0;column<4;++column) matrix[row*4+column]=parent[row][column];
				if (!TransformBounds(*local,matrix)) return Failure(ErrorCategory::InvalidData,"updated object world bounds overflow");
			}
			boxes.push_back(ToAabb(*local));
		}
		this->impl->vao->waitForTailFrameToFinish();
		auto vertices = PackVertices(descriptor), indices = PackIndices(descriptor);
		auto *vao = entry->mesh->getSubMesh(0)->mVao[Ogre::VpNormal][0];
		vao->getVertexBuffers()[0]->upload(vertices.get(),0,next.vertices);
		vao->getIndexBuffer()->upload(indices.get(),0,next.indices);
		SetBounds(entry->mesh,descriptor.bounds); entry->info = next;
		for (size_t i=0;i<boxes.size();++i) entry->bindings[i].item->setLocalAabb(boxes[i]);
		return Status::Ok();
	} catch (const std::exception &e) { return Failure(ErrorCategory::Internal,e.what()); }
}

Status World3DOgreMeshResources::DestroyNativeMesh(uint64_t token)
{
	const Status admitted = this->impl->thread.Admit("destroy native mesh");
	if (!admitted) return admitted;
	const auto handle = MeshHandle::FromValue(token);
	const auto *entry = this->impl->table.Get(handle);
	if (entry == nullptr) return Failure(ErrorCategory::InvalidData,"stale native mesh handle");
	try {
		this->impl->vao->waitForTailFrameToFinish();
		Ogre::MeshManager::getSingleton().remove(entry->mesh->getHandle());
		this->impl->table.Destroy(handle); std::erase(this->impl->live,handle);
		return Status::Ok();
	} catch (const std::exception &e) { return Failure(ErrorCategory::Internal,e.what()); }
}

Result<MeshInfo> World3DOgreMeshResources::NativeMeshInfo(uint64_t token)
{
	const Status admitted = this->impl->thread.Admit("query native mesh");
	if (!admitted) return admitted.GetError();
	const auto *entry = this->impl->table.Get(MeshHandle::FromValue(token));
	if (entry == nullptr) return Error(ErrorCategory::InvalidData,"stale native mesh handle");
	const auto *vao = entry->mesh->getSubMesh(0)->mVao[Ogre::VpNormal][0];
	const auto *vertices = vao->getVertexBuffers()[0]; const auto *indices = vao->getIndexBuffer();
	MeshInfo info = entry->info;
	info.vertices = vertices->getNumElements(); info.indices = indices->getNumElements(); info.vertex_stride = vertices->getBytesPerElement();
	info.index_width = indices->getIndexType() == Ogre::IT_16BIT ? IndexWidth::Bits16 : IndexWidth::Bits32;
	return info;
}

Ogre::MeshPtr World3DOgreMeshResources::FindNativeMesh(uint64_t token) const
{
	if (!this->impl->thread.Admit("bind native mesh")) return {};
	const auto *entry = this->impl->table.Get(MeshHandle::FromValue(token));
	return entry == nullptr ? Ogre::MeshPtr{} : entry->mesh;
}
Status World3DOgreMeshResources::BindItem(uint64_t token,Ogre::Item *item,std::optional<std::array<float,12>> transform)
{
	const auto admitted=this->impl->thread.Admit("bind mesh Item"); if (!admitted) return admitted;
	auto *entry=this->impl->table.Get(MeshHandle::FromValue(token));
	if (!entry || !item || item->getMesh()!=entry->mesh) return Failure(ErrorCategory::InvalidData,"invalid mesh Item binding");
	const auto matrix=transform.value_or(Identity); const auto bounds=TransformBounds(entry->info.bounds,matrix);
	if (!bounds) return Failure(ErrorCategory::InvalidData,"mesh Item bounds overflow");
	item->setLocalAabb(ToAabb(*bounds));
	if (entry->info.dynamic) entry->bindings.push_back({item,matrix});
	return Status::Ok();
}
void World3DOgreMeshResources::UnbindItem(uint64_t token,Ogre::Item *item)
{
	if (!this->impl->thread.Admit("unbind mesh Item")) return;
	auto *entry=this->impl->table.Get(MeshHandle::FromValue(token)); if (!entry) return;
	std::erase_if(entry->bindings,[item](const auto &binding) { return binding.item==item; });
}
size_t World3DOgreMeshResources::LiveCount() const { return this->impl->table.LiveCount(); }
void World3DOgreMeshResources::Clear()
{
	const auto live = this->impl->live;
	for (auto handle : live) this->DestroyNativeMesh(handle.Value());
}
