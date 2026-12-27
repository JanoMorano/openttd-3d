/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "world3d_ogre_semantic_pass.h"
#include "world3d_ogre_mesh_resources.h"
#include "world3d_ogre_texture_resources.h"
#include "OgreRoot.h"
#include "OgreSceneManager.h"
#include "OgreSceneNode.h"
#include "OgreMovableObject.h"
#include "OgreItem.h"
#include "OgreHlmsManager.h"
#include "OgreHlmsUnlit.h"
#include "OgreHlmsUnlitDatablock.h"
#include "OgreHlmsSamplerblock.h"
#include "OgreRenderSystem.h"
#include "OgreTextureGpu.h"
#include "OgreTextureGpuManager.h"
#include "OgreTextureBox.h"
#include "OgreImage2.h"
#include "Vao/OgreVaoManager.h"
#include "Compositor/OgreCompositorManager2.h"
#include "Compositor/OgreCompositorWorkspace.h"
#include "Compositor/OgreCompositorNode.h"
#include "Compositor/OgreCompositorNodeDef.h"
#include "Compositor/OgreCompositorWorkspaceDef.h"
#include "Compositor/Pass/PassScene/OgreCompositorPassSceneDef.h"
#include "Compositor/Pass/OgreCompositorPass.h"
#include "OgreRenderPassDescriptor.h"
#include "OgreRenderQueue.h"
#include <atomic>
#include <set>
#include <map>
using namespace World3D::Backend;
using namespace World3D::Scene;
namespace { std::atomic<uint64_t> next_semantic_pass{0}; }
struct World3DOgreSemanticPass::Impl {
	Ogre::Root &root;
	Ogre::SceneManager &scene;
	Ogre::Camera &camera;
	Ogre::CompositorWorkspace &source;
	Ogre::CompositorWorkspace *secondary;
	World3DOgreMeshResources &meshes;
	World3DOgreTextureResources masks;
	RenderThreadGuard owner;
	std::string name,node_name;
	uint64_t serial=0;
	bool world_hud=false;
	Impl(Ogre::Root &r,Ogre::SceneManager &s,Ogre::Camera &c,Ogre::CompositorWorkspace &w,World3DOgreMeshResources &m,Ogre::CompositorWorkspace *second) : root(r),scene(s),camera(c),source(w),secondary(second),meshes(m),masks(r)
	{
		this->owner.Claim(); this->name="World3DSemantic"+std::to_string(++next_semantic_pass);
		this->node_name="AutoGen "+Ogre::IdString(this->name+"/Node").getReleaseText();
		auto *manager=this->root.getCompositorManager2();
		this->world_hud=this->scene.findCameraNoThrow("W39-UI-Camera")!=nullptr;
		if (!this->world_hud) manager->createBasicWorkspaceDef(this->name,Ogre::ColourValue(0,0,0,1),Ogre::IdString());
		else {
			this->node_name=this->name+"/Node"; auto *node=manager->addNodeDefinition(this->node_name);
			node->addTextureSourceName("Target",0,Ogre::TextureDefinitionBase::TEXTURE_INPUT); node->setNumTargetPass(1);
			auto *target=node->addTargetPass("Target"); target->setNumPasses(2);
			for (unsigned i=0;i<2;++i) {
				auto *pass=static_cast<Ogre::CompositorPassSceneDef *>(target->addPass(Ogre::PASS_SCENE));
				pass->mIncludeOverlays=false; pass->mFirstRQ=0; pass->mLastRQ=250; pass->mVisibilityMask=i?2:1;
				if(i) pass->mCameraName="W39-UI-Camera";
				pass->mLoadActionColour[0]=i?Ogre::LoadAction::Load:Ogre::LoadAction::Clear; pass->mClearColour[0]=Ogre::ColourValue(0,0,0,1);
				pass->mLoadActionDepth=Ogre::LoadAction::Clear; pass->mClearDepth=1; pass->mStoreActionDepth=Ogre::StoreAction::Store;
			}
			manager->addWorkspaceDefinition(this->name)->connectExternal(0,this->node_name,0);
		}
	}
	~Impl()
	{
		try { auto *manager=this->root.getCompositorManager2(); manager->removeWorkspaceDefinition(this->name); manager->removeNodeDefinition(this->node_name); } catch (...) {}
	}
};
World3DOgreSemanticPass::World3DOgreSemanticPass(Ogre::Root &r,Ogre::SceneManager &s,Ogre::Camera &c,Ogre::CompositorWorkspace &w,World3DOgreMeshResources &m,Ogre::CompositorWorkspace *second) : impl(std::make_unique<Impl>(r,s,c,w,m,second)) {}
World3DOgreSemanticPass::~World3DOgreSemanticPass() = default;
Result<SemanticCapture> World3DOgreSemanticPass::Render(std::span<const SemanticPrimitive> input,uint32_t width,uint32_t height,uint32_t batch_vertices,World3DSemanticDepthCapture *output_depth)
{
	const auto admitted=this->impl->owner.Admit("semantic capture"); if (!admitted) return admitted.GetError();
	if (!width || !height) return Error(ErrorCategory::InvalidData,"empty semantic capture");
	std::vector<SemanticKey> keys; for (const auto &p:input) keys.push_back({p.instance.object_id,p.layer});
	const auto table=SemanticIdTable::Build(keys); if (!table) return Error(ErrorCategory::InvalidData,"invalid semantic keys");
	auto &state=*this->impl; auto *compositor=state.root.getCompositorManager2(); auto *textures=state.root.getRenderSystem()->getTextureGpuManager();
	auto *hlms=static_cast<Ogre::HlmsUnlit *>(state.root.getHlmsManager()->getHlms(Ogre::HLMS_UNLIT));
	if (!hlms) return Error(ErrorCategory::MissingResource,"Unlit HLMS unavailable");
	const bool was_enabled=state.source.getEnabled();
	const bool secondary_enabled=state.secondary && state.secondary->getEnabled();
	std::vector<std::pair<Ogre::MovableObject *,bool>> original;
	std::set<Ogre::MovableObject *> seen;
	const auto remember=[&](auto &&self,Ogre::SceneNode *node) -> void {
		for (size_t i=0;i<node->numAttachedObjects();++i) { auto *object=node->getAttachedObject(i); if (seen.insert(object).second) original.emplace_back(object,object->getVisible()); }
		for (size_t i=0;i<node->numChildren();++i) self(self,static_cast<Ogre::SceneNode *>(node->getChild(i)));
	};
	remember(remember,state.scene.getRootSceneNode(Ogre::SCENE_DYNAMIC)); remember(remember,state.scene.getRootSceneNode(Ogre::SCENE_STATIC));
	Ogre::TextureGpu *target=nullptr, *depth=nullptr, *ui_depth=nullptr; Ogre::CompositorWorkspace *workspace=nullptr; Ogre::SceneNode *node=nullptr;
	std::vector<Ogre::Item *> items; std::vector<uint64_t> meshes; std::vector<Ogre::HlmsDatablock *> materials;
	std::map<const IndexedCoverage *,uint64_t> mask_tokens;
	std::vector<std::pair<uint8_t,Ogre::RenderQueue::Modes>> queue_modes;
	const auto cleanup=[&]() noexcept {
		bool exact=true; const auto attempt=[&](auto operation) { try { operation(); } catch (...) { exact=false; } };
		attempt([&] { auto *vao=state.root.getRenderSystem()->getVaoManager(); vao->waitForSpecificFrameToFinish(vao->getFrameCount()); });
		if (workspace) attempt([&] { compositor->removeWorkspace(workspace); });
		for (auto *item:items) attempt([&] { state.scene.destroyItem(item); });
		if (node) attempt([&] { state.scene.destroySceneNode(node); });
		for (auto *material:materials) attempt([&] { hlms->destroyDatablock(material->getName()); });
		if(materials.empty() || exact) attempt([&] { if(!state.masks.Clear()) exact=false; });
		for (uint64_t token:meshes) attempt([&] { if (!state.meshes.DestroyNativeMesh(token)) exact=false; });
		if (target) attempt([&] { textures->destroyTexture(target); });
		if (depth) attempt([&] { textures->destroyTexture(depth); });
		if (ui_depth) attempt([&] { textures->destroyTexture(ui_depth); });
		for (const auto &[object,visible]:original) attempt([&] { object->setVisible(visible); });
		for(const auto &[id,mode]:queue_modes)attempt([&] {state.scene.getRenderQueue()->setRenderQueueMode(id,mode);});
		state.source.setEnabled(was_enabled); if(state.secondary) state.secondary->setEnabled(secondary_enabled); return exact;
	};
	try {
		state.source.setEnabled(false); if(state.secondary) state.secondary->setEnabled(false);
		for (const auto &[object,visible]:original) object->setVisible(false);
		if(batch_vertices)for(unsigned id=1;id<=200;++id) {
			auto *queues=state.scene.getRenderQueue();queue_modes.emplace_back(uint8_t(id),queues->getRenderQueueMode(id));
			queues->setRenderQueueMode(id,Ogre::RenderQueue::FAST);
		}
		node=state.scene.getRootSceneNode(Ogre::SCENE_DYNAMIC)->createChildSceneNode();
		target=textures->createTexture(state.name+"Target",Ogre::GpuPageOutStrategy::Discard,Ogre::TextureFlags::RenderToTexture,Ogre::TextureTypes::Type2D);
		target->setResolution(width,height); target->setPixelFormat(Ogre::PFG_RGBA8_UNORM);
		if(batch_vertices || output_depth) target->_setDepthBufferDefaults(0u,true,Ogre::PFG_D32_FLOAT);
		target->scheduleTransitionTo(Ogre::GpuResidency::Resident);
		workspace=compositor->addWorkspace(&state.scene,target,&state.camera,state.name,true);
		if(batch_vertices || state.world_hud || output_depth) {
			depth=textures->createTexture(state.name+"Depth",Ogre::GpuPageOutStrategy::Discard,Ogre::TextureFlags::RenderToTexture,Ogre::TextureTypes::Type2D);
			depth->setResolution(width,height); depth->setPixelFormat(Ogre::PFG_D32_FLOAT); depth->scheduleTransitionTo(Ogre::GpuResidency::Resident);
			if(state.world_hud) {
				ui_depth=textures->createTexture(state.name+"UiDepth",Ogre::GpuPageOutStrategy::Discard,Ogre::TextureFlags::RenderToTexture,Ogre::TextureTypes::Type2D);
				ui_depth->setResolution(width,height); ui_depth->setPixelFormat(Ogre::PFG_D32_FLOAT); ui_depth->scheduleTransitionTo(Ogre::GpuResidency::Resident);
			}
			for(auto *part:workspace->getNodeSequence()) { size_t index=0; for(auto *pass:part->_getPasses()) { auto *render=pass->getRenderPassDesc();
				render->mDepth.texture=index++ && ui_depth?ui_depth:depth; render->mDepth.storeAction=Ogre::StoreAction::Store; render->entriesModified(Ogre::RenderPassDescriptor::Depth);
			} }
		}
		bool first=true;
		const auto flush=[&] {
			for(int frame=0;frame<(first?4:1);++frame) if(!state.root.renderOneFrame()) throw std::runtime_error("semantic frame failed");
			if(batch_vertices) {
				state.root.getRenderSystem()->getVaoManager()->waitForSpecificFrameToFinish(state.root.getRenderSystem()->getVaoManager()->getFrameCount());
				for(auto *item:items) state.scene.destroyItem(item); items.clear();
				for(auto *material:materials) hlms->destroyDatablock(material->getName()); materials.clear();
				for(uint64_t token:meshes) { const auto removed=state.meshes.DestroyNativeMesh(token); if(!removed) throw std::runtime_error(removed.GetError().Message()); } meshes.clear();
				for(auto *part:workspace->getNodeSequence()) for(auto *pass:part->_getPasses()) { auto *render=pass->getRenderPassDesc();
					render->mColour[0].loadAction=Ogre::LoadAction::Load; render->mDepth.loadAction=Ogre::LoadAction::Load;
					render->entriesModified(Ogre::RenderPassDescriptor::Colour0|Ogre::RenderPassDescriptor::Depth);
				}
			} first=false;
		};
		size_t vertices=0;
		std::vector<size_t> order; for(size_t i=0;i<input.size();++i) order.push_back(i);
		if(state.world_hud) std::stable_partition(order.begin(),order.end(),[&](size_t i){return input[i].layer!=RenderLayer::Selection;});
		for (size_t i:order) {
			if(batch_vertices && !items.empty() && (vertices+input[i].mesh->indices.size()>batch_vertices || items.size()==200)) { flush(); vertices=0; }
			auto prepared=BuildSemanticMesh(input[i],*table); if(!prepared) throw std::runtime_error("invalid semantic geometry");
			Ogre::TextureGpu *mask=nullptr;
			if(input[i].material.palette_texture) {
				const auto &coverage=*input[i].coverage;
				auto found=mask_tokens.find(&coverage);
				if(found==mask_tokens.end()) {
					TextureDescriptor pixels{coverage.indices.width,coverage.indices.height,TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(coverage.indices.bytes.size()*4,255)};
					for(uint32_t y=0;y<pixels.height;++y) for(uint32_t x=0;x<pixels.width;++x) {
						const auto visible=IndexedCoverageVisible(coverage,{(float(x)+.5f)/pixels.width,(float(y)+.5f)/pixels.height});
						if(!visible) throw std::runtime_error(visible.GetError().Message());
						pixels.bytes[(size_t(y)*pixels.width+x)*4+3]=visible.Value()?255:0;
					}
					const auto created=state.masks.CreateNativeTexture(pixels,false); if(!created) throw std::runtime_error(created.GetError().Message());
					found=mask_tokens.emplace(&coverage,created.Value()).first;
				}
				mask=state.masks.FindNativeTexture(found->second);
				/* The binary mask already includes opacity and cutoff. */
				for(auto &colour:prepared->colours) colour[3]=1;
			}
			vertices+=prepared->positions.size();
			const auto mesh=state.meshes.CreateNativeMesh(*prepared,false); if (!mesh) throw std::runtime_error(mesh.GetError().Message()); meshes.push_back(mesh.Value());
			Ogre::HlmsMacroblock macro; macro.mCullMode=input[i].material.double_sided?Ogre::CULL_NONE:Ogre::CULL_CLOCKWISE;
			const auto name=state.name+"Material"+std::to_string(++state.serial);
			auto *block=hlms->createDatablock(name,name,macro,Ogre::HlmsBlendblock(),Ogre::HlmsParamVec()); materials.push_back(block);
			auto *unlit=static_cast<Ogre::HlmsUnlitDatablock *>(block); unlit->setUseColour(true); unlit->setColour(Ogre::ColourValue(1,1,1,1));
			if(mask) {
				Ogre::HlmsSamplerblock sampler; sampler.mMinFilter=sampler.mMagFilter=Ogre::FO_POINT; sampler.mMipFilter=Ogre::FO_NONE;
				sampler.mU=sampler.mV=sampler.mW=Ogre::TAM_CLAMP;
				unlit->setTexture(0,mask,&sampler); unlit->setTextureUvSource(0,0);
				unlit->setAlphaTest(Ogre::CMPF_GREATER,false,true); unlit->setAlphaTestThreshold(.5f);
			} else {
				if (input[i].material.mode==MaterialMode::Cutout) { unlit->setAlphaTest(Ogre::CMPF_GREATER,false,true); unlit->setAlphaTestThreshold(input[i].material.alpha_cutoff); }
				if (input[i].material.mode==MaterialMode::Transparent) { unlit->setAlphaTest(Ogre::CMPF_GREATER_EQUAL,false,true); unlit->setAlphaTestThreshold(0); }
			}
			auto *item=state.scene.createItem(state.meshes.FindNativeMesh(mesh.Value()),Ogre::SCENE_DYNAMIC); items.push_back(item); item->setDatablock(block); item->setCastShadows(false);
			if(state.world_hud) item->setVisibilityFlags(input[i].layer==RenderLayer::Selection?2:1);
			/* One diagnostic queue per canonical owner: material allocation IDs must
			 * not decide coplanar overlaps. No original item/queue is modified. */
			item->setRenderQueueGroup(batch_vertices?static_cast<uint8_t>(items.size()):10+10*static_cast<uint8_t>(input[i].layer)); node->attachObject(item);
		}
		flush();
		Ogre::Image2 image; image.convertFromTexture(target,0,0); auto box=image.getData(0);
		if (box.width!=width || box.height!=height || box.bytesPerPixel!=4) throw std::runtime_error("semantic readback layout");
		SemanticCapture capture{width,height,*table,std::vector<uint8_t>(size_t(width)*height*4)};
		for (size_t y=0;y<height;++y) std::memcpy(capture.rgba.data()+y*width*4,box.at(0,y,0),size_t(width)*4);
		World3DSemanticDepthCapture captured_depth;
		if(output_depth) {
			Ogre::Image2 depth_image; depth_image.convertFromTexture(depth,0,0); const auto depth_box=depth_image.getData(0);
			if(depth_box.width!=width || depth_box.height!=height || depth_box.bytesPerPixel!=sizeof(float)) throw std::runtime_error("semantic depth readback layout");
			captured_depth.values.resize(size_t(width)*height); captured_depth.reverse_depth=state.root.getRenderSystem()->isReverseDepth();
			for(size_t y=0;y<height;++y) std::memcpy(captured_depth.values.data()+y*width,depth_box.at(0,y,0),size_t(width)*sizeof(float));
		}
		if (!cleanup()) return Error(ErrorCategory::Internal,"semantic cleanup failed");
		if(output_depth) *output_depth=std::move(captured_depth);
		return capture;
	} catch (const std::exception &error) { cleanup(); return Error(ErrorCategory::Internal,error.what()); }
}
