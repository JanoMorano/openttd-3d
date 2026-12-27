/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "world3d_ogre_object_resources.h"
#include "world3d_light_groups.h"
#include "world3d_ogre_mesh_resources.h"
#include "world3d_ogre_material_resources.h"
#include "OgreRoot.h"
#include "OgreSceneManager.h"
#include "OgreSceneNode.h"
#include "OgreItem.h"
#include "OgreRenderSystem.h"
#include "Vao/OgreVaoManager.h"
using namespace World3D::Backend;
struct World3DOgreObjectResources::Impl {
	struct Entry { ObjectDescriptor descriptor; uint64_t mesh; Ogre::Item *item=nullptr; Ogre::SceneNode *node=nullptr; };
	Ogre::Root &root;
	Ogre::SceneManager &scene;
	World3DOgreMeshResources &meshes;
	World3DOgreMaterialResources &materials;
	RenderThreadGuard thread;
	ResourceTable<ResourceKind::Object,Entry> table;
	std::vector<ObjectHandle> live;
	Impl(Ogre::Root &r,Ogre::SceneManager &s,World3DOgreMeshResources &m,World3DOgreMaterialResources &d) : root(r),scene(s),meshes(m),materials(d) { thread.Claim(); }
	Status Validate(uint64_t mesh,const ObjectDescriptor &descriptor)
	{
		const auto info=this->meshes.NativeMeshInfo(mesh); if (!info) return info.GetError();
		if (!descriptor.mesh || !descriptor.material || !descriptor.key.IsValid() || descriptor.layer>World3D::Scene::RenderLayer::Selection || !World3D::Scene::BuildRenderBounds(info.Value().bounds,descriptor.transform)) return Failure(ErrorCategory::InvalidData,"invalid native object descriptor");
		return Status::Ok();
	}
	void Apply(Entry &entry,const ObjectDescriptor &descriptor)
	{
		const auto &t=descriptor.transform; const auto &q=t.rotation;
		const double length=std::sqrt(double(q.x)*q.x+double(q.y)*q.y+double(q.z)*q.z+double(q.w)*q.w);
		Ogre::Quaternion rotation(q.w/length,q.x/length,q.y/length,q.z/length);
		entry.node->setPosition(t.translation.x,t.translation.y,t.translation.z);
		entry.node->setOrientation(rotation); entry.node->setScale(t.scale.x,t.scale.y,t.scale.z);
		entry.descriptor=descriptor;
	}
	void Remove(Entry &entry)
	{
		this->root.getRenderSystem()->getVaoManager()->waitForTailFrameToFinish();
		if (entry.item) { this->meshes.UnbindItem(entry.mesh,entry.item); this->scene.destroyItem(entry.item); }
		if (entry.node) this->scene.destroySceneNode(entry.node);
	}
};
World3DOgreObjectResources::World3DOgreObjectResources(Ogre::Root &r,Ogre::SceneManager &s,World3DOgreMeshResources &m,World3DOgreMaterialResources &d) : impl(std::make_unique<Impl>(r,s,m,d)) {}
World3DOgreObjectResources::~World3DOgreObjectResources() { const auto handles=this->impl->live; for (auto h:handles) this->DestroyNativeObject(h.Value()); }
Result<uint64_t> World3DOgreObjectResources::CreateNativeObject(uint64_t mesh,uint64_t material,const ObjectDescriptor &descriptor)
{
	const auto admitted=this->impl->thread.Admit("native object create"); if (!admitted) return admitted.GetError();
	const auto valid=this->impl->Validate(mesh,descriptor); if (!valid) return valid.GetError();
	auto native_mesh=this->impl->meshes.FindNativeMesh(mesh); auto *native_material=this->impl->materials.FindNativeMaterial(material);
	if (!native_mesh || !native_material) return Error(ErrorCategory::InvalidData,"stale native object assets");
	Impl::Entry entry{descriptor,mesh};
	try {
		entry.node=this->impl->scene.getRootSceneNode(Ogre::SCENE_DYNAMIC)->createChildSceneNode();
		entry.item=this->impl->scene.createItem(native_mesh,Ogre::SCENE_DYNAMIC); entry.item->setDatablock(native_material);
		const auto bound=this->impl->meshes.BindItem(mesh,entry.item); if (!bound) throw std::runtime_error(bound.GetError().Message());
		entry.item->setRenderQueueGroup(10+static_cast<uint8_t>(descriptor.layer)*10);
		entry.item->setVisibilityFlags(World3DLightGroups(descriptor.key.category,descriptor.layer));
		entry.node->attachObject(entry.item); this->impl->Apply(entry,descriptor);
	} catch (const std::exception &e) { this->impl->Remove(entry); return Error(ErrorCategory::Internal,e.what()); }
	const auto handle=this->impl->table.Create(entry); this->impl->live.push_back(handle); return handle.Value();
}
Status World3DOgreObjectResources::UpdateNativeObject(uint64_t token,const ObjectDescriptor &descriptor)
{
	const auto admitted=this->impl->thread.Admit("native object update"); if (!admitted) return admitted;
	auto *entry=this->impl->table.Get(ObjectHandle::FromValue(token)); if (!entry) return Failure(ErrorCategory::InvalidData,"stale native object");
	const auto &old=entry->descriptor;
	if (old.mesh!=descriptor.mesh || old.material!=descriptor.material || old.key!=descriptor.key || old.layer!=descriptor.layer) return Failure(ErrorCategory::InvalidData,"object binding is immutable");
	const auto valid=this->impl->Validate(entry->mesh,descriptor); if (!valid) return valid;
	this->impl->Apply(*entry,descriptor); return Status::Ok();
}
Status World3DOgreObjectResources::DestroyNativeObject(uint64_t token)
{
	const auto admitted=this->impl->thread.Admit("native object destroy"); if (!admitted) return admitted;
	const auto handle=ObjectHandle::FromValue(token); auto *entry=this->impl->table.Get(handle);
	if (!entry) return Failure(ErrorCategory::InvalidData,"stale native object");
	this->impl->Remove(*entry); this->impl->table.Destroy(handle); std::erase(this->impl->live,handle); return Status::Ok();
}
size_t World3DOgreObjectResources::LiveCount() const { return this->impl->table.LiveCount(); }
