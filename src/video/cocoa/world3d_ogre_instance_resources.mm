/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "world3d_ogre_instance_resources.h"
#include "world3d_light_groups.h"
#include "world3d_ogre_instanced_hlms.h"
#include "world3d_ogre_mesh_resources.h"
#include "world3d_ogre_material_resources.h"
#include "OgreRoot.h"
#include "OgreSceneManager.h"
#include "OgreSceneNode.h"
#include "OgreItem.h"
#include "OgreSubItem.h"
#include "OgreRenderSystem.h"
#include "Vao/OgreVaoManager.h"
#include <limits>
using namespace World3D::Backend;
struct World3DOgreInstanceResources::Impl {
	struct Entry {
		uint64_t mesh, material;
		World3D::Scene::InstanceBatchKey key;
		World3DOgreInstancedHlms::Batch *stream = nullptr;
		Ogre::SceneNode *node = nullptr;
		std::vector<Ogre::Item *> items;
	};
	Ogre::Root &root;
	Ogre::SceneManager &scene;
	World3DOgreInstancedHlms &hlms;
	World3DOgreMeshResources &meshes;
	World3DOgreMaterialResources &materials;
	RenderThreadGuard thread;
	ResourceTable<ResourceKind::Instance, std::unique_ptr<Entry>> table;
	std::vector<InstanceHandle> live;
	Impl(Ogre::Root &r,Ogre::SceneManager &s,World3DOgreInstancedHlms &h,World3DOgreMeshResources &m,World3DOgreMaterialResources &d) : root(r),scene(s),hlms(h),meshes(m),materials(d) { thread.Claim(); }
	void Remove(Entry &entry)
	{
		this->root.getRenderSystem()->getVaoManager()->waitForTailFrameToFinish();
		for (auto *item : entry.items) {
			this->meshes.UnbindItem(entry.mesh,item);
			for (size_t i=0;i<item->getNumSubItems();++i) this->hlms.Unbind(item->getSubItem(i));
			this->scene.destroyItem(item);
		}
		if (entry.node) this->scene.destroySceneNode(entry.node);
		if (entry.stream) this->hlms.DestroyBatch(entry.stream);
	}
	Result<std::unique_ptr<Entry>> Make(uint64_t mesh_token,uint64_t material_token,const World3D::Scene::InstanceBatch &batch)
	{
		using namespace World3D::Scene;
		if (batch.instances.empty() || batch.key.layer>RenderLayer::Selection) return Error(ErrorCategory::InvalidData,"invalid native instance count/layer");
		/* Metal draw-ID attribute is uint16; reserve the PBS constant-buffer offset. */
		if (batch.instances.size()>65536u-4096u) return Error(ErrorCategory::Unsupported,"instance batch exceeds draw-ID address range");
		auto mesh=this->meshes.FindNativeMesh(mesh_token); auto *material=this->materials.FindNativeMaterial(material_token);
		if (!mesh || !material) return Error(ErrorCategory::InvalidData,"stale native instance resources");
		const auto mesh_info=this->meshes.NativeMeshInfo(mesh_token); if (!mesh_info) return mesh_info.GetError();
		std::set< std::array<uint32_t,4> > ids;
		for (const auto &instance:batch.instances) {
			const auto &id=instance.object_id;
			const World3D::RenderObjectKey key{static_cast<World3D::RenderObjectCategory>(id[0]),id[1],uint64_t(id[2])|(uint64_t(id[3])<<32)};
			if (id[0]>8 || !key.IsValid() || !ids.insert(id).second) return Error(ErrorCategory::InvalidData,"invalid instance identity");
			for (float v:instance.transform) if(!std::isfinite(v)) return Error(ErrorCategory::InvalidData,"nonfinite instance matrix");
			for (const auto &colour:{instance.colour,instance.company_colour}) for(float v:colour) if(!std::isfinite(v)||v<0||v>1) return Error(ErrorCategory::InvalidData,"invalid instance colour");
			const auto &bounds=mesh_info.Value().bounds;
			for (int corner=0;corner<8;++corner) {
				const double p[]{corner&1?bounds.max.x:bounds.min.x,corner&2?bounds.max.y:bounds.min.y,corner&4?bounds.max.z:bounds.min.z};
				for(int row=0;row<3;++row) {
					const auto *m=&instance.transform[row*4]; const double v=m[0]*p[0]+m[1]*p[1]+m[2]*p[2]+m[3];
					if(std::abs(v)>std::numeric_limits<float>::max()) return Error(ErrorCategory::InvalidData,"instance bounds overflow");
				}
			}
		}
		auto entry=std::make_unique<Entry>(); entry->mesh=mesh_token; entry->material=material_token; entry->key=batch.key;
		try {
			entry->stream=this->hlms.CreateBatch(batch.instances);
			entry->node=this->scene.getRootSceneNode(Ogre::SCENE_DYNAMIC)->createChildSceneNode();
			for(size_t i=0;i<batch.instances.size();++i) {
				auto *item=this->scene.createItem(mesh,Ogre::SCENE_DYNAMIC); entry->items.push_back(item);
				this->hlms.Bind(item->getSubItem(0),entry->stream,i);
				const auto bound=this->meshes.BindItem(mesh_token,item,batch.instances[i].transform); if (!bound) throw std::runtime_error(bound.GetError().Message());
				item->setDatablock(material); item->setCastShadows(batch.key.cast_shadows);
				item->setRenderQueueGroup(10+static_cast<uint8_t>(batch.key.layer)*10);
				item->setVisibilityFlags(World3DLightGroups(static_cast<World3D::RenderObjectCategory>(batch.instances[i].object_id[0]),batch.key.layer));
				entry->node->attachObject(item);
			}
			return entry;
		} catch(const std::exception &e) { this->Remove(*entry); return Error(ErrorCategory::Internal,e.what()); }
	}
};
World3DOgreInstanceResources::World3DOgreInstanceResources(Ogre::Root &root,Ogre::SceneManager &scene,World3DOgreInstancedHlms &hlms,World3DOgreMeshResources &meshes,World3DOgreMaterialResources &materials) : impl(std::make_unique<Impl>(root,scene,hlms,meshes,materials)) {}
World3DOgreInstanceResources::~World3DOgreInstanceResources()
{
	const auto live=this->impl->live; for(auto handle:live) this->Destroy(handle.Value());
}
Result<uint64_t> World3DOgreInstanceResources::Create(uint64_t mesh,uint64_t material,const World3D::Scene::InstanceBatch &batch)
{
	const auto admitted=this->impl->thread.Admit("native instance create"); if(!admitted) return admitted.GetError();
	auto entry=this->impl->Make(mesh,material,batch); if(!entry) return entry.GetError();
	const auto handle=this->impl->table.Create(std::move(entry.Value())); this->impl->live.push_back(handle); return handle.Value();
}
Status World3DOgreInstanceResources::Update(uint64_t token,const World3D::Scene::InstanceBatch &batch)
{
	const auto admitted=this->impl->thread.Admit("native instance update"); if(!admitted) return admitted;
	auto *entry=this->impl->table.Get(InstanceHandle::FromValue(token)); if(!entry) return Failure(ErrorCategory::InvalidData,"stale instance");
	if((*entry)->key!=batch.key) return Failure(ErrorCategory::InvalidData,"instance update changed batch key");
	auto next=this->impl->Make((*entry)->mesh,(*entry)->material,batch); if(!next) return next.GetError();
	this->impl->Remove(**entry); *entry=std::move(next.Value()); return Status::Ok();
}
Status World3DOgreInstanceResources::Destroy(uint64_t token)
{
	const auto admitted=this->impl->thread.Admit("native instance destroy"); if(!admitted) return admitted;
	const auto handle=InstanceHandle::FromValue(token); auto *entry=this->impl->table.Get(handle);
	if(!entry) return Failure(ErrorCategory::InvalidData,"stale instance");
	this->impl->Remove(**entry); this->impl->table.Destroy(handle); std::erase(this->impl->live,handle); return Status::Ok();
}
size_t World3DOgreInstanceResources::LiveCount() const { return this->impl->table.LiveCount(); }
