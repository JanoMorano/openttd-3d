/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/world3d_ogre_mesh_resources.h"
#include "../video/cocoa/world3d_ogre_material_resources.h"
#include "OgreHlmsPbsDatablock.h"
#include "OgreRenderSystem.h"
#include "OgreRenderQueue.h"
#include "Vao/OgreVaoManager.h"
#include "../video/cocoa/world3d_ogre_instance_resources.h"
#include "../video/cocoa/world3d_ogre_object_resources.h"
#include "../world3d/scene/diagnostic_proxy.h"
#include "../world3d/landscape/tree_proxy.h"
#include "../world3d/scene/resource_retirement.h"
#include "../video/cocoa/world3d_ogre_frame_fence.h"
#include "../video/cocoa/world3d_ogre_instanced_hlms.h"
#include "../video/cocoa/world3d_candidate_bridge_api.h"
#include "OgreAbiUtils.h"
#include "OgreRoot.h"
#include "OgreArchiveManager.h"
#include "OgreHlmsManager.h"
#include "OgreHlmsUnlit.h"
#include "OgreHlmsPbs.h"
#include "OgreHlmsUnlitDatablock.h"
#include "OgreCamera.h"
#include "OgreItem.h"
#include "OgreSceneManager.h"
#include "OgreWindow.h"
#include "OgreTextureGpu.h"
#include "OgreTextureGpuManager.h"
#include "OgreImage2.h"
#include "OgreTextureBox.h"
#include "Compositor/OgreCompositorManager2.h"
#include "Compositor/OgreCompositorWorkspace.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <thread>

using namespace World3D::Backend;
using namespace World3D::Scene;
namespace {
void Require(bool ok,const char *message) { if(!ok) throw std::runtime_error(message); }
std::vector<uint8_t> Capture(Ogre::Root &root,Ogre::TextureGpu *target)
{
	for(int i=0;i<4;++i) { root.getRenderSystem()->_resetMetrics(); Require(root.renderOneFrame(),"frame failed"); }
	Ogre::Image2 image; image.convertFromTexture(target,0,0); auto box=image.getData(0);
	Require(box.width==256 && box.height==256 && box.bytesPerPixel==4,"readback format");
	std::vector<uint8_t> out(256*256*4);
	for(size_t y=0;y<256;++y) std::memcpy(out.data()+y*256*4,box.at(0,y,0),256*4);
	return out;
}
void Save(const std::filesystem::path &path,const std::vector<uint8_t> &pixels)
{
	std::ofstream file(path,std::ios::binary); file<<"P6\n256 256\n255\n";
	for(size_t i=0;i<pixels.size();i+=4) file.write(reinterpret_cast<const char *>(pixels.data()+i),3);
	Require(bool(file),"image write");
}
World3D::Scene::InstanceDescriptor Instance(uint32_t id)
{
	World3D::Scene::InstanceDescriptor i; i.object_id={World3D::RenderObjectCategory::Object,id,1}; return i;
}
void TreeProxyStress(Ogre::Root &root,Ogre::SceneManager &scene,Ogre::Camera &camera,Ogre::TextureGpu *target,World3DOgreMeshResources &meshes,World3DOgreMaterialResources &materials,World3DOgreInstanceResources &instances,const std::filesystem::path &output)
{
	using namespace World3D; using namespace World3D::Landscape;
	const auto mesh=meshes.CreateNativeMesh(TreeProxyMesh(),false),material=materials.CreateNativeMaterial(TreeProxyMaterial()); Require(bool(mesh) && bool(material),"W09-026 tree assets");
	InstanceBatchKey key; key.mesh=MeshHandle::FromValue(mesh.Value()); key.material=MaterialHandle::FromValue(material.Value());
	std::map<std::tuple<uint32_t,uint32_t,size_t>,std::vector<InstanceDescriptor>> groups;
	std::vector<InstanceDescriptor> all;
	for(uint32_t y=0;y<50;++y)for(uint32_t x=0;x<50;++x)for(size_t slot=0;slot<4;++slot) {
		Snapshot::VegetationRecord v{{RenderObjectCategory::Tile,y*50+x,7},x,y,4,0,3}; const auto i=PlaceTreeProxy(v,slot,0); groups[{x/16,y/16,slot}].push_back(i); all.push_back(i);
	}
	std::vector<uint64_t> tokens; for(const auto &[address,data]:groups) { const auto batch=BuildInstanceBatch(key,data); Require(bool(batch),"W09-026 ordinal pack"); const auto token=instances.Create(mesh.Value(),material.Value(),*batch); Require(bool(token),"W09-026 native tree batch"); tokens.push_back(token.Value()); }
	scene.setAmbientLight(Ogre::ColourValue(1,1,1),Ogre::ColourValue(1,1,1),Ogre::Vector3::UNIT_Y);
	camera.setOrthoWindow(52,52); camera.setPosition(25,100,25); camera.setOrientation(Ogre::Quaternion(Ogre::Degree(-90),Ogre::Vector3::UNIT_X));
	const auto pixels=Capture(root,target); const auto metrics=root.getRenderSystem()->getMetrics(); Save(output/"trees-10000.ppm",pixels);
	std::cout<<"W09-026 tree_instances="<<metrics.mInstanceCount<<" logical_batches="<<groups.size()<<" physical_draws="<<metrics.mDrawCount<<"\n";
	Require(metrics.mInstanceCount==10000,"W09-026 missing tree submissions");
	size_t covered=0; const auto vp=camera.getProjectionMatrix()*camera.getViewMatrix();
	for(const auto &i:all) { const auto p=vp*Ogre::Vector4(i.transform[3],i.transform[7]+1.15f,i.transform[11],1); const int x=int((p.x/p.w*.5f+.5f)*256),y=int((.5f-p.y/p.w*.5f)*256); Require(x>=0 && x<256 && y>=0 && y<256,"W09-026 root projection"); const size_t offset=(y*256+x)*4; if(pixels[offset+1]>pixels[offset] && pixels[offset+1]>pixels[offset+2])++covered; }
	std::cout<<"W09-026 visible_tree_centres="<<covered<<" expected=10000\n";
	Require(covered==10000,"W09-026 missing visible tree centre");
	Require(metrics.mDrawCount<=64,"W09-026 tree batching exceeds64draws");
	for(auto token:tokens)Require(bool(instances.Destroy(token)),"W09-026 batch teardown");
	Require(bool(materials.DestroyNativeMaterial(material.Value())) && bool(meshes.DestroyNativeMesh(mesh.Value())),"W09-026 tree asset teardown");
	Require(instances.LiveCount()==0 && meshes.LiveCount()==1 && materials.LiveCount()==1,"W09-026 resource baseline");
	scene.setAmbientLight(Ogre::ColourValue(0,0,0),Ogre::ColourValue(0,0,0),Ogre::Vector3::UNIT_Y); camera.setOrientation(Ogre::Quaternion::IDENTITY); camera.setPosition(0,0,5); camera.lookAt(0,0,0); camera.setOrthoWindow(4,4);
}
void BridgeRoundTrip(char **argv)
{
	static_assert(sizeof(W3DBridgeInstanceDescriptor)==80 && sizeof(W3DBridgeInstanceApiV1)==32 && sizeof(W3DBridgeApiV1)==80);
	const auto *base=World3DCandidateBridgeGetApiV1(1,sizeof(W3DBridgeApiV1));
	const auto *mesh_api=World3DCandidateBridgeGetMeshApiV1(1,sizeof(W3DBridgeMeshApiV1));
	const auto *material_api=World3DCandidateBridgeGetMaterialApiV1(1,sizeof(W3DBridgeMaterialApiV1));
	const auto *api=World3DCandidateBridgeGetInstanceApiV1(1,sizeof(W3DBridgeInstanceApiV1));
	Require(base && mesh_api && material_api && api,"instance ABI absent");
	Require(!World3DCandidateBridgeGetInstanceApiV1(2,0) && !World3DCandidateBridgeGetInstanceApiV1(1,sizeof(*api)+1),"instance ABI negotiation");
	char message[1024]{}; W3DBridgeError error{reinterpret_cast<uintptr_t>(message),sizeof(message),0};
	W3DBridgeHandle owner=0; Require(base->create(&owner,&error)==0,"bridge owner");
	NSWindow *window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,128,128) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO]; window.releasedWhenClosed=NO;
	NSView *host=[[NSView alloc] initWithFrame:window.contentView.bounds]; window.contentView=host;
	const auto scale=window.backingScaleFactor;
	W3DBridgeConfig config{sizeof(config),1u,reinterpret_cast<uintptr_t>(host),{128,128},{static_cast<uint32_t>(128*scale),static_cast<uint32_t>(128*scale)},1u,
		reinterpret_cast<uintptr_t>(argv[1]),reinterpret_cast<uintptr_t>(argv[2]),reinterpret_cast<uintptr_t>(WORLD3D_INSTANCE_TEST_PBS_CACHE),reinterpret_cast<uintptr_t>(WORLD3D_INSTANCE_TEST_UNLIT_CACHE)};
	Require(base->initialise(owner,&config,&error)==0,message);
	static_assert(sizeof(W3DBridgeSceneApiV1)==16 && sizeof(W3DBridgeApiV1)==80);
	const auto *scene_api=World3DCandidateBridgeGetSceneApiV1(1,sizeof(W3DBridgeSceneApiV1));Require(scene_api,"W09-027 scene extension absent");
	Require(!World3DCandidateBridgeGetSceneApiV1(2,0) && !World3DCandidateBridgeGetSceneApiV1(1,sizeof(*scene_api)+1),"W09-027 scene extension negotiation");
	Require(scene_api->set_landscape(owner,1,1,&error)==0,"W09-027 enable actual scene");
	Require(scene_api->set_landscape(owner,1,2,&error)!=0 && scene_api->set_landscape(owner,2,0,&error)!=0,"W09-027 invalid scene mode/generation");
	int foreign_scene=0;std::thread scene_worker([&] {foreign_scene=scene_api->set_landscape(owner,1,0,&error);});scene_worker.join();Require(foreign_scene!=0,"W09-027 scene owner thread");
	Require(scene_api->set_landscape(owner,1,0,&error)==0,"W09-027 restore diagnostic scene");std::cout<<"PASS scene_extension=1 malformed_and_foreign_rejected=1 base_abi80_preserved=1\n";
	const auto *fences=World3DCandidateBridgeGetFenceApiV1(1,sizeof(W3DBridgeFenceApiV1)); Require(fences,"W08-015 production fence ABI absent");
	static_assert(sizeof(W3DBridgeFenceApiV1)==24 && sizeof(W3DBridgeFrameProgress)==24);
	Require(!World3DCandidateBridgeGetFenceApiV1(2,0) && !World3DCandidateBridgeGetFenceApiV1(1,sizeof(*fences)+1),"fence negotiation");
	uint32_t fence_category=0; W3DBridgeFrameProgress progress{sizeof(progress),1,0,0};
	Require(fences->progress(owner,1,&progress,&fence_category,&error)==0 && progress.completed<=progress.submitted,"production frame progress");
	const auto before_idle=progress.submitted; Require(fences->wait_idle(owner,1,&fence_category,&error)==0,"production idle wait");
	Require(fences->progress(owner,1,&progress,&fence_category,&error)==0 && progress.completed>=before_idle && progress.completed<=progress.submitted,"production idle progress");
	std::thread fence_worker([&] { fences->progress(owner,1,&progress,&fence_category,&error); }); fence_worker.join(); Require(fence_category==6,"fence owner thread");
	MeshDescriptor triangle; triangle.positions={{0,0,0},{1,0,0},{0,1,0}}; triangle.normals.assign(3,{0,0,1}); triangle.uv0.resize(3); triangle.colours.assign(3,{1,1,1,1}); triangle.company_mask.resize(3); triangle.indices={0,1,2};
	const auto address=[](const auto &v) { return uint64_t(reinterpret_cast<uintptr_t>(v.data())); };
	W3DBridgeMeshDescriptor mesh{sizeof(mesh),1,1,3,3,0,0,address(triangle.positions),address(triangle.normals),address(triangle.uv0),address(triangle.colours),address(triangle.company_mask),address(triangle.indices),0,{0,0,0,1,1,0}};
	W3DBridgeMaterialDescriptor material{sizeof(material),1,1,0,{1,1,1,1},.5f,0,.5f,3,6,0};
	uint32_t category=0; uint64_t mh=0,mat=0,token=0;
	Require(mesh_api->create_mesh(owner,&mesh,&mh,&category,&error)==0,"bridge mesh");
	Require(material_api->create_material(owner,&material,&mat,&category,&error)==0,"bridge material");
	const auto *objects=World3DCandidateBridgeGetObjectApiV1(1,sizeof(W3DBridgeObjectApiV1)); Require(objects,"W08-008 object ABI absent");
	static_assert(sizeof(W3DBridgeObjectDescriptor)==112 && sizeof(W3DBridgeObjectApiV1)==32);
	Require(!World3DCandidateBridgeGetObjectApiV1(2,0) && !World3DCandidateBridgeGetObjectApiV1(1,sizeof(*objects)+1),"object ABI negotiation");
	W3DBridgeObjectDescriptor object{sizeof(object),1,1,mh,mat,0x100000001ULL,0x100000001ULL,1,6,50,2,0,{0,0,0},{0,0,0,1},{1,1,1}};
	uint64_t object_token=0; Require(objects->create_object(owner,&object,&object_token,&category,&error)==0 && object_token,"object ABI creation");
	object.translation[0]=.5f; Require(objects->update_object(owner,object_token,&object,&category,&error)==0,"object ABI update");
	object.layer=256; Require(objects->update_object(owner,object_token,&object,&category,&error)!=0 && category==5,"object full-width validation"); object.layer=2;
	std::thread object_worker([&] { objects->destroy_object(owner,1,object_token,&category,&error); }); object_worker.join(); Require(category==6,"object owner thread");
	Require(objects->destroy_object(owner,1,object_token,&category,&error)==0,"object ABI destroy");
	Require(objects->destroy_object(owner,1,object_token,&category,&error)!=0 && category==5,"object stale token");
	object_token=0; Require(objects->create_object(owner,&object,&object_token,&category,&error)==0,"object leftover");
	InstanceBatchKey key; key.mesh=MeshHandle::FromValue(0x100000001ULL); key.material=MaterialHandle::FromValue(0x100000001ULL);
	const std::vector<InstanceDescriptor> source{Instance(0)}; auto batch=BuildInstanceBatch(key,source); Require(bool(batch),"bridge neutral pack");
	W3DBridgeInstanceDescriptor wire{sizeof(wire),1,1,mh,mat,key.mesh.Value(),key.material.Value(),1,address(batch->instances),2,3,0,0};
	Require(api->create_instances(owner,&wire,&token,&category,&error)==0 && token && category==0,"bridge instance creation");
	batch->instances[0].transform[3]=.25f;
	Require(api->update_instances(owner,token,&wire,&category,&error)==0,"bridge instance update");
	wire.records=0; Require(api->update_instances(owner,token,&wire,&category,&error)!=0 && category==5,"invalid instance pointer"); wire.records=address(batch->instances);
	wire.layer=256; Require(api->update_instances(owner,token,&wire,&category,&error)!=0 && category==5,"invalid full-width layer"); wire.layer=2;
	std::thread worker([&] { api->destroy_instances(owner,1,token,&category,&error); }); worker.join(); Require(category==6,"instance owner thread");
	Require(api->destroy_instances(owner,1,token,&category,&error)==0,"instance destroy");
	Require(api->destroy_instances(owner,1,token,&category,&error)!=0 && category==5,"stale instance token");
	token=0; Require(api->create_instances(owner,&wire,&token,&category,&error)==0,"instance shutdown leftover");
	Require(base->shutdown(owner,1,&error)==0,"instance shutdown");
	config.generation=2; Require(base->initialise(owner,&config,&error)==0,"instance restart");
	Require(api->destroy_instances(owner,1,token,&category,&error)!=0 && category==5,"instance old generation");
	Require(objects->destroy_object(owner,1,object_token,&category,&error)!=0 && category==5,"object old generation");
	Require(fences->progress(owner,1,&progress,&fence_category,&error)!=0 && fence_category==5,"fence old generation");
	std::cout<<"PASS production_fence_abi=1 idle_completion_proven=1 old_generation_rejected=1\n";
	std::cout<<"PASS production_object_abi=1 stale_generation_rejected=1 categories=InvalidData,Internal\n";
	Require(base->shutdown(owner,2,&error)==0,"instance final shutdown"); base->destroy(owner);
	[window close]; [host release]; [window release];
	std::cout<<"PASS production_instance_abi=1 stale_generation_rejected=1 categories=InvalidData,Internal\n";
}
void QueueFrameRegression(char **argv)
{
	const auto *api=World3DCandidateBridgeGetApiV1(1,sizeof(W3DBridgeApiV1));
	char message[1024]{};W3DBridgeError error{reinterpret_cast<uintptr_t>(message),sizeof(message),0};W3DBridgeHandle owner=0;
	Require(api && api->create(&owner,&error)==0,"W09-037 bridge owner");
	NSWindow *window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,128,128) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];window.releasedWhenClosed=NO;
	NSView *host=[[NSView alloc] initWithFrame:window.contentView.bounds];window.contentView=host;[window orderFront:nil];const auto scale=window.backingScaleFactor;
	W3DBridgeConfig config{sizeof(config),1u,reinterpret_cast<uintptr_t>(host),{128,128},{uint32_t(128*scale),uint32_t(128*scale)},1u,reinterpret_cast<uintptr_t>(argv[1]),reinterpret_cast<uintptr_t>(argv[2]),reinterpret_cast<uintptr_t>(WORLD3D_INSTANCE_TEST_PBS_CACHE),reinterpret_cast<uintptr_t>(WORLD3D_INSTANCE_TEST_UNLIT_CACHE)};
	Require(api->initialise(owner,&config,&error)==0,message);
	auto &root=Ogre::Root::getSingleton();auto *scene=root.getSceneManager("W02-011-C1-Scene");auto *queues=scene->getRenderQueue();
	const bool production_queue_v2=queues->getRenderQueueMode(250)==Ogre::RenderQueue::FAST;
	// Permit the rest of the RED oracle to run safely,but never hide bad production initialization.
	queues->setRenderQueueMode(250,Ogre::RenderQueue::FAST);
	const auto *scene_api=World3DCandidateBridgeGetSceneApiV1(1,sizeof(W3DBridgeSceneApiV1));Require(scene_api && scene_api->set_landscape(owner,1,1,&error)==0,"W09-037 actual scene");
	const auto address=[](const auto &v){return uint64_t(reinterpret_cast<uintptr_t>(v.data()));};
	MeshDescriptor triangle;triangle.positions={{0,0,0},{1,0,0},{0,1,0}};triangle.normals.assign(3,{0,0,1});triangle.uv0.resize(3);triangle.colours.assign(3,{1,1,1,1});triangle.company_mask.resize(3);triangle.indices={0,1,2};
	W3DBridgeMeshDescriptor mesh{sizeof(mesh),1,1,3,3,0,0,address(triangle.positions),address(triangle.normals),address(triangle.uv0),address(triangle.colours),address(triangle.company_mask),address(triangle.indices),0,{0,0,0,1,1,0}};
	const auto *meshes=World3DCandidateBridgeGetMeshApiV1(1,sizeof(W3DBridgeMeshApiV1));const auto *materials=World3DCandidateBridgeGetMaterialApiV1(1,sizeof(W3DBridgeMaterialApiV1));const auto *objects=World3DCandidateBridgeGetObjectApiV1(1,sizeof(W3DBridgeObjectApiV1));uint32_t category=0;uint64_t mh=0,mat=0,item=0;
	Require(meshes->create_mesh(owner,&mesh,&mh,&category,&error)==0,"W09-037 triangle");W3DBridgeMaterialDescriptor material{sizeof(material),1,1,0,{1,1,1,1},.5f,0,.5f,3,6,0};Require(materials->create_material(owner,&material,&mat,&category,&error)==0,"W09-037 emissive material");
	W3DBridgeObjectDescriptor object{sizeof(object),1,1,mh,mat,1,1,1,6,50,2,0,{0,0,0},{0,0,0,1},{1,1,1}};Require(objects->create_object(owner,&object,&item,&category,&error)==0,"W09-037 Item");
	const auto width=config.drawable.width,height=config.drawable.height;std::vector<uint8_t> pixels(size_t(width)*height*4,0);
	for(uint32_t y=0;y<height/8;++y)for(uint32_t x=0;x<width;++x){const size_t p=(size_t(y)*width+x)*4;pixels[p]=pixels[p+3]=255;}
	W3DBridgeOverlay overlay{address(pixels),width,0,0,width,height,1};Require(api->set_active(owner,1,&error)==0,"W09-037 activation");
	for(int frame=0;frame<3;++frame)Require(api->present(owner,&overlay,&error)==0,message);
	const auto *capture=World3DCandidateBridgeGetScreenshotApiV1(1,sizeof(W3DBridgeScreenshotApiV1));W3DBridgeExtent extent{};Require(capture && capture->readback_rgba8(owner,1,address(pixels),pixels.size(),&extent,&error)==0,"W09-037 readback");
	size_t white=0,red=0;for(size_t p=0;p<pixels.size();p+=4){white+=pixels[p]>200 && pixels[p+1]>200 && pixels[p+2]>200;red+=pixels[p]>200 && pixels[p+1]<20 && pixels[p+2]<20;}
	auto *renderer=root.getRenderSystem();auto *vao=renderer->getVaoManager();const uint32_t before=vao->getFrameCount();queues->setRenderQueueMode(250,Ogre::RenderQueue::V1_FAST);
	const int rejected=api->present(owner,&overlay,&error);const uint32_t after=vao->getFrameCount();const bool original_error=rejected!=0 && std::string_view(message).find("getRenderOperation")!=std::string_view::npos;
	const bool balanced=after==before+1;
	if(original_error && after==before){renderer->endRenderPassDescriptor();renderer->_endFrameOnce();std::cout<<"W09-037 RED fixture rescued unmatched native frame\n";}
	queues->setRenderQueueMode(250,Ogre::RenderQueue::FAST);
	Require(api->shutdown(owner,1,&error)==0,"W09-037 shutdown");W3DBridgeCounts counts{};Require(api->get_counts(owner,&counts,&error)==0,"W09-037 counts");
	const bool released=counts.engine_root==0 && counts.render_system==0 && counts.workspaces==0 && counts.renderer_children==0 && counts.native_windows==1;
	api->destroy(owner);[window close];[host release];[window release];
	std::cout<<"W09-037 queue_v2="<<production_queue_v2<<" white="<<white<<" red="<<red<<" original_error="<<original_error<<" balanced="<<balanced<<" released="<<released<<"\n";
	Require(production_queue_v2 && white>=10 && red>=10 && original_error && balanced && released,"W09-037 mixed v2 frame / draw-exception lifecycle regression");
}
}
int main(int argc,char **argv)
{
	@autoreleasepool {
		try {
			Require(argc==4 || (argc==5 && std::string_view(argv[4])=="--queue-regression"),"args: Metal plugin, HLMS media, existing output directory [--queue-regression]");
			[NSApplication sharedApplication];
			QueueFrameRegression(argv);if(argc==5)return 0;
			const std::filesystem::path output(argv[3]);
			NSWindow *contextWindow = nil;
			{
			const auto cookie=Ogre::generateAbiCookie();
			Ogre::Root root(&cookie,"","",(output/"metal-ogre.log").string());
			root.loadPlugin(argv[1],false,nullptr); auto *renderer=root.getRenderSystemByName("Metal Rendering Subsystem");
			Require(renderer!=nullptr,"Metal unavailable"); root.setRenderSystem(renderer); root.initialise(false);
			Ogre::NameValuePairList params; params["hidden"]="true"; params["gamma"]="No";
			auto *context = root.createRenderWindow("W08-006 hidden GPU context",256,256,false,&params);
			const void *view = nullptr; context->getCustomAttribute("UIView",&view);
			contextWindow = [reinterpret_cast<NSView *>(const_cast<void *>(view)).window retain];
			contextWindow.releasedWhenClosed = NO;
			Ogre::String mainPath; Ogre::StringVector libraryPaths;
			Ogre::HlmsUnlit::getDefaultPaths(mainPath,libraryPaths);
			auto &archives=Ogre::ArchiveManager::getSingleton(); Ogre::ArchiveVec libraries;
			for (const auto &path:libraryPaths) libraries.push_back(archives.load((std::filesystem::path(argv[2])/path).string(),"FileSystem",true));
			root.getHlmsManager()->registerHlms(OGRE_NEW Ogre::HlmsUnlit(archives.load((std::filesystem::path(argv[2])/mainPath).string(),"FileSystem",true),&libraries));
			libraries.clear(); Ogre::HlmsPbs::getDefaultPaths(mainPath,libraryPaths);
			for (const auto &path:libraryPaths) libraries.push_back(archives.load((std::filesystem::path(argv[2])/path).string(),"FileSystem",true));
			root.getHlmsManager()->registerHlms(OGRE_NEW World3DOgreInstancedHlms(archives.load((std::filesystem::path(argv[2])/mainPath).string(),"FileSystem",true),&libraries));
			auto *scene=root.createSceneManager(Ogre::ST_GENERIC,1,"W08-006");
			auto *camera=scene->createCamera("W08-006 camera"); camera->setProjectionType(Ogre::PT_ORTHOGRAPHIC); camera->setOrthoWindow(2,2);
			camera->setPosition(0,0,5); camera->lookAt(0,0,0); camera->setNearClipDistance(.1f);
			camera->setOrthoWindow(110,110); camera->setPosition(0,0,150); camera->lookAt(0,0,0);
			renderer->setMetricsRecordingEnabled(true);
			auto *textures=renderer->getTextureGpuManager();
			auto *target=textures->createTexture("W08-007 target",Ogre::GpuPageOutStrategy::Discard,Ogre::TextureFlags::RenderToTexture,Ogre::TextureTypes::Type2D);
			target->setResolution(256,256); target->setPixelFormat(Ogre::PFG_RGBA8_UNORM); target->scheduleTransitionTo(Ogre::GpuResidency::Resident);
			auto *compositor=root.getCompositorManager2();
			compositor->createBasicWorkspaceDef("W08-007 workspace",Ogre::ColourValue(0,0,0,1),Ogre::IdString());
			auto *workspace=compositor->addWorkspace(scene,target,camera,"W08-007 workspace",true);
			World3DOgreMeshResources meshes(root); World3DOgreMaterialResources materials(root);
			auto &hlms=*static_cast<World3DOgreInstancedHlms *>(root.getHlmsManager()->getHlms(Ogre::HLMS_PBS));
			World3DOgreInstanceResources instances(root,*scene,hlms,meshes,materials);
			MeshDescriptor cube;
			cube.positions={{-.6f,-.2f,-.2f},{.6f,-.2f,-.2f},{.6f,.2f,-.2f},{-.6f,.2f,-.2f},{-.6f,-.2f,.2f},{.6f,-.2f,.2f},{.6f,.2f,.2f},{-.6f,.2f,.2f}};
			cube.indices={0,2,1,0,3,2,4,5,6,4,6,7,0,1,5,0,5,4,3,7,6,3,6,2,0,4,7,0,7,3,1,2,6,1,6,5};
			cube.normals.assign(8,{0,0,1}); cube.uv0.resize(8); cube.colours.assign(8,{1,1,1,1}); cube.company_mask.assign(8,1);
			cube.bounds={{-.6f,-.2f,-.2f},{.6f,.2f,.2f}};
			auto mesh=meshes.CreateNativeMesh(cube,false); Require(bool(mesh),"mesh create");
			MaterialDescriptor descriptor; descriptor.mode=MaterialMode::Emissive; descriptor.double_sided=true;
			auto material=materials.CreateNativeMaterial(descriptor); Require(bool(material),"material create");
			InstanceBatchKey key; key.mesh=MeshHandle::FromValue(0x100000001ULL); key.material=MaterialHandle::FromValue(0x100000001ULL);
			std::vector<InstanceDescriptor> data;
			for(uint32_t i=0;i<10000;++i) { auto instance=Instance(i); instance.transform[3]=float(i%100)-49.5f; instance.transform[7]=float(i/100)-49.5f; data.push_back(instance); }
			auto batch=BuildInstanceBatch(key,data); Require(bool(batch),"neutral pack");
			auto handle=instances.Create(mesh.Value(),material.Value(),*batch); Require(bool(handle),"native batch create");
			const auto grid=Capture(root,target); const auto metrics=renderer->getMetrics();
			std::cout<<"grid instances="<<metrics.mInstanceCount<<" draws="<<metrics.mDrawCount<<" batches="<<metrics.mBatchCount<<"\n";
			Save(output/"grid.ppm",grid);
			Require(metrics.mInstanceCount==10000 && metrics.mDrawCount==1,"ten thousand instances in one GPU draw");
			/* W09-033: submission counts alone missed the finite SDK draw-ID table. */
			for(auto &i:data) {i.transform[5]=1.5f;i.company_colour={0,1,0,1};}
			batch=BuildInstanceBatch(key,data); Require(bool(batch) && bool(instances.Update(handle.Value(),*batch)),"W09-033 coverage batch");
			const auto coverage=Capture(root,target); const auto coverage_metrics=renderer->getMetrics(); size_t centres=0;
			for(const auto &i:data) { const int x=int((i.transform[3]/110.f+.5f)*256),y=int((.5f-i.transform[7]/110.f)*256); const size_t p=(y*256+x)*4; if(coverage[p+1]>200 && coverage[p]<20 && coverage[p+2]<20)++centres; }
			Save(output/"draw-id-10000.ppm",coverage); std::cout<<"W09-033 draw_id_centres="<<centres<<" submitted="<<coverage_metrics.mInstanceCount<<" draws="<<coverage_metrics.mDrawCount<<"\n";
			Require(centres==10000 && coverage_metrics.mInstanceCount==10000 && coverage_metrics.mDrawCount==1,"W09-033 all ten thousand instance centres");
			data={Instance(0),Instance(1)};
			data[0].transform[3]=-.75f; data[0].company_colour={1,0,0,1};
			data[1].transform={0,-1,0,.75f, 1,0,0,0, 0,0,1,0}; data[1].company_colour={0,1,0,1};
			batch=BuildInstanceBatch(key,data); Require(bool(batch),"marker pack");
			Require(bool(instances.Update(handle.Value(),*batch)),"marker update");
			camera->setOrthoWindow(4,4); camera->setPosition(0,0,5); camera->lookAt(0,0,0);
			const auto markers=Capture(root,target); Save(output/"markers.ppm",markers);
			const auto channel=[&](const auto &pixels,int x,int y,int c) { return pixels[(y*256+x)*4+c]; };
			Require(channel(markers,80,128,0)>200 && channel(markers,176,128,1)>200,"company colours");
			Require(channel(markers,110,128,0)>200 && channel(markers,80,98,0)==0,"horizontal orientation");
			Require(channel(markers,176,98,1)>200 && channel(markers,206,128,1)==0,"vertical orientation");
			data[0].company_colour={0,0,1,1}; Require(Capture(root,target)==markers,"caller data borrowed");
			batch=BuildInstanceBatch(key,data); Require(bool(instances.Update(handle.Value(),*batch)),"company update");
			const auto changed=Capture(root,target); Save(output/"updated.ppm",changed);
			Require(channel(changed,80,128,2)>200 && channel(changed,80,128,0)==0,"company update not visible");
			for(int y=0;y<256;++y) for(int x=128;x<256;++x) for(int c=0;c<4;++c)
				Require(changed[(y*256+x)*4+c]==markers[(y*256+x)*4+c],"unrelated instance changed");
			Require(meshes.LiveCount()==1 && materials.LiveCount()==1,"company update recreated shared resources");
			Require(bool(instances.Destroy(handle.Value())) && instances.LiveCount()==0,"instance teardown");
			TreeProxyStress(root,*scene,*camera,target,meshes,materials,instances,output);
			World3DOgreObjectResources objects(root,*scene,meshes,materials);
			ObjectDescriptor first; first.mesh=key.mesh; first.material=key.material; first.key={World3D::RenderObjectCategory::Object,100,1}; first.transform.translation.x=-.75f;
			ObjectDescriptor second=first; second.key.authoritative_id=101; second.transform.translation.x=.75f;
			const auto left=objects.CreateNativeObject(mesh.Value(),material.Value(),first),right=objects.CreateNativeObject(mesh.Value(),material.Value(),second);
			Require(bool(left) && bool(right),"W08-008 ordinary object creation");
			std::vector<Ogre::MovableObject *> original_items;
			{ auto it=scene->getMovableObjectIterator("Item"); while (it.hasMoreElements()) original_items.push_back(it.getNext()); }
			Require(original_items.size()==2,"ordinary Item count");
			const auto before=Capture(root,target); Save(output/"objects-before.ppm",before);
			first.transform.translation.y=.75f; Require(bool(objects.UpdateNativeObject(left.Value(),first)),"object move");
			std::vector<Ogre::MovableObject *> updated_items;
			{ auto it=scene->getMovableObjectIterator("Item"); while (it.hasMoreElements()) updated_items.push_back(it.getNext()); }
			Require(original_items==updated_items,"object update rebuilt Items");
			first.transform.rotation={0,0,1e30f,1e30f}; Require(bool(objects.UpdateNativeObject(left.Value(),first)),"large quaternion update");
			const auto rotated=Capture(root,target);
			Require(channel(rotated,80,60,0)>200 && channel(rotated,110,80,0)==0,"large quaternion normalized orientation");
			first.transform.rotation={0,0,0,1}; Require(bool(objects.UpdateNativeObject(left.Value(),first)),"object orientation restore");
			const auto moved=Capture(root,target); Save(output/"objects-moved.ppm",moved); Require(moved!=before,"object move invisible");
			for(int y=0;y<256;++y) for(int x=128;x<256;++x) for(int c=0;c<4;++c) Require(moved[(y*256+x)*4+c]==before[(y*256+x)*4+c],"unrelated object rebuilt or moved");
			Require(bool(objects.DestroyNativeObject(left.Value())),"object delete");
			const auto deleted=Capture(root,target); Save(output/"objects-deleted.ppm",deleted);
			for(int y=0;y<256;++y) for(int x=0;x<256;++x) for(int c=0;c<3;++c) Require(deleted[(y*256+x)*4+c]==(x<128?0:moved[(y*256+x)*4+c]),"object delete affected wrong pixels");
			Require(meshes.LiveCount()==1 && materials.LiveCount()==1,"object update recreated assets");
			Require(bool(objects.DestroyNativeObject(right.Value())) && objects.LiveCount()==0,"object teardown");
			std::cout<<"PASS ordinary_objects=2 moved_target_only=1 deleted_target_only=1 live_objects=0\n";
			camera->setOrthoWindow(8,6);
			std::array<uint64_t,7> proxy_meshes{},proxy_materials{},proxy_objects{};
			for (size_t i=0;i<7;++i) {
				const auto proxy=BuildDiagnosticProxy(static_cast<ProxyClass>(i)); Require(bool(proxy),"diagnostic proxy absent");
				const auto pm=meshes.CreateNativeMesh(proxy->mesh,false),pd=materials.CreateNativeMaterial(proxy->material); Require(bool(pm) && bool(pd),"proxy assets");
				proxy_meshes[i]=pm.Value(); proxy_materials[i]=pd.Value();
				ObjectDescriptor object; object.mesh=MeshHandle::FromValue(pm.Value()); object.material=MaterialHandle::FromValue(pd.Value()); object.key={World3D::RenderObjectCategory::Object,uint32_t(200+i),1};
				object.transform.translation={-2.4f+1.6f*float(i%4),i<4?.8f:-1.2f,0};
				const auto po=objects.CreateNativeObject(pm.Value(),pd.Value(),object); Require(bool(po),"proxy object"); proxy_objects[i]=po.Value();
			}
			const auto proxies=Capture(root,target); Save(output/"diagnostic-proxies.ppm",proxies);
			for (size_t i=0;i<7;++i) {
				const auto proxy=BuildDiagnosticProxy(static_cast<ProxyClass>(i)); size_t pixels=0;
				const float x=-2.4f+1.6f*float(i%4),y=i<4?.8f:-1.2f;
				for (int py=0;py<256;++py) for (int px=0;px<256;++px) {
					const float wx=(px+.5f)*8/256-4,wy=3-(py+.5f)*6/256;
					if (wx<x-.7f || wx>x+.7f || wy<y-.1f || wy>y+1.5f) continue;
					bool match=true; for (int c=0;c<3;++c) match=match && std::abs(int(proxies[(py*256+px)*4+c])-int(std::lround(proxy->material.base_colour[c]*255)))<=8;
					if (match) ++pixels;
				}
				std::cout<<"proxy_class="<<i<<" visible_pixels="<<pixels<<"\n"; Require(pixels>=10,"proxy invisible or wrong colour");
			}
			for (size_t i=0;i<7;++i) {
				Require(bool(objects.DestroyNativeObject(proxy_objects[i])),"proxy object delete");
				Require(bool(materials.DestroyNativeMaterial(proxy_materials[i])) && bool(meshes.DestroyNativeMesh(proxy_meshes[i])),"proxy assets delete");
			}
			Require(objects.LiveCount()==0 && meshes.LiveCount()==1 && materials.LiveCount()==1,"proxy resource baseline");
			std::cout<<"PASS diagnostic_proxy_classes=7 pick_bounds=7 resource_baseline_restored=1\n";
			World3DOgreFrameFence frame_fence(root); ResourceRetirement retirement(frame_fence);
			Require(bool(frame_fence.Progress()),"W08-015 native frame progress absent"); size_t retired=0;
			for (uint32_t i=0;i<32;++i) {
				const auto rm=meshes.CreateNativeMesh(cube,false),rd=materials.CreateNativeMaterial(descriptor); Require(bool(rm) && bool(rd),"retirement assets");
				ObjectDescriptor object; object.mesh=MeshHandle::FromValue(rm.Value()); object.material=MaterialHandle::FromValue(rd.Value()); object.key={World3D::RenderObjectCategory::Object,400+i,1};
				const auto ro=objects.CreateNativeObject(rm.Value(),rd.Value(),object); Require(bool(ro),"retirement object"); Capture(root,target);
				const auto used=frame_fence.Progress(); Require(bool(used),"last use fence");
				Require(bool(objects.DestroyNativeObject(ro.Value())),"stop future submission before retirement");
				Require(bool(retirement.Retire(used.Value().submitted,[&,rm,rd,last=used.Value().submitted] {
					const auto proof=frame_fence.Progress(); if (!proof || proof.Value().completed<last) return Failure(ErrorCategory::Internal,"GPU asset retired before completion");
					const auto a=materials.DestroyNativeMaterial(rd.Value()); if (!a) return a;
					const auto b=meshes.DestroyNativeMesh(rm.Value()); if (b) ++retired; return b;
				})),"queue retirement");
				Require(bool(retirement.Collect()),"collect completed GPU assets");
			}
			Require(bool(retirement.DrainIdle()) && retirement.Pending()==0 && retired==32,"retirement idle drain");
			Require(meshes.LiveCount()==1 && materials.LiveCount()==1 && objects.LiveCount()==0,"retirement baseline");
			std::cout<<"PASS retired_gpu_assets=32 pending_after_idle=0 early_destroy=0 resource_baseline_restored=1\n";
			Require(bool(materials.DestroyNativeMaterial(material.Value())),"material teardown");
			Require(bool(meshes.DestroyNativeMesh(mesh.Value())),"mesh teardown");
			compositor->removeWorkspace(workspace); textures->destroyTexture(target); root.destroySceneManager(scene); root.shutdown();
			std::cout<<"PASS instances=10000 draws=1 orientations=horizontal,vertical company_update_without_remesh=1 live_instances=0\n";
			}
			[contextWindow close]; contextWindow.contentView=nil; [contextWindow release];
			BridgeRoundTrip(argv);
			return 0;
		} catch(const std::exception &e) { std::cerr<<"FAIL "<<e.what()<<"\n"; return 1; }
	}
}

