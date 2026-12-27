/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/world3d_ogre_mesh_resources.h"
#include "../video/cocoa/world3d_ogre_material_resources.h"
#include "../video/cocoa/world3d_candidate_bridge_api.h"
#include "OgreHlmsPbsDatablock.h"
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
void Require(bool ok, const char *message) { if (!ok) throw std::runtime_error(message); }
std::vector<uint8_t> Capture(Ogre::Root &root, Ogre::TextureGpu *texture)
{
	for (int i=0;i<4;++i) Require(root.renderOneFrame(), "frame failed");
	Ogre::Image2 image; image.convertFromTexture(texture,0,0);
	const auto box=image.getData(0);
	Require(box.width==256 && box.height==256 && box.bytesPerPixel==4,"readback format");
	std::vector<uint8_t> out(256*256*4);
	for (size_t y=0;y<256;++y) std::memcpy(out.data()+y*256*4,box.at(0,y,0),256*4);
	return out;
}
void Save(const std::filesystem::path &path,const std::vector<uint8_t> &pixels)
{
	std::ofstream file(path,std::ios::binary); file<<"P6\n256 256\n255\n";
	for (size_t i=0;i<pixels.size();i+=4) file.write(reinterpret_cast<const char *>(pixels.data()+i),3);
	Require(bool(file),"image write");
}
void BridgeRoundTrip(char **argv)
{
	static_assert(sizeof(W3DBridgeApiV1)==80);
	static_assert(sizeof(W3DBridgeMaterialDescriptor)==64);
	static_assert(sizeof(W3DBridgeMaterialApiV1)==24);
	const auto *base=World3DCandidateBridgeGetApiV1(1,sizeof(W3DBridgeApiV1));
	const auto *api=World3DCandidateBridgeGetMaterialApiV1(1,sizeof(W3DBridgeMaterialApiV1));
	Require(base && api,"material ABI absent");
	Require(!World3DCandidateBridgeGetMaterialApiV1(2,0) && !World3DCandidateBridgeGetMaterialApiV1(1,sizeof(*api)+1),"material ABI negotiation");
	char message[1024]{}; W3DBridgeError error{reinterpret_cast<uintptr_t>(message),sizeof(message),0};
	W3DBridgeHandle owner=0; Require(base->create(&owner,&error)==0,"bridge owner");
	NSWindow *window=[[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,128,128) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
	window.releasedWhenClosed=NO;
	NSView *host=[[NSView alloc] initWithFrame:window.contentView.bounds]; window.contentView=host;
	const auto scale=window.backingScaleFactor;
	W3DBridgeConfig config{sizeof(config),1u,reinterpret_cast<uintptr_t>(host),{128,128},{static_cast<uint32_t>(128*scale),static_cast<uint32_t>(128*scale)},1u,
		reinterpret_cast<uintptr_t>(argv[1]),reinterpret_cast<uintptr_t>(argv[2]),reinterpret_cast<uintptr_t>(WORLD3D_MATERIAL_TEST_PBS_CACHE),reinterpret_cast<uintptr_t>(WORLD3D_MATERIAL_TEST_UNLIT_CACHE)};
	Require(base->initialise(owner,&config,&error)==0,message);
	W3DBridgeMaterialDescriptor d{sizeof(d),1,1,0,{.8f,.1f,.1f,1},.5f,0,.5f,0,6,0};
	uint64_t token=0; uint32_t category=0;
	Require(api->create_material(owner,&d,&token,&category,&error)==0 && token && category==0,"material bridge create");
	uint64_t invalid=0; d.mode=256;
	Require(api->create_material(owner,&d,&invalid,&category,&error)!=0 && category==5 && invalid==0,"wire mode truncation"); d.mode=0;
	d.flags=8; Require(api->create_material(owner,&d,&invalid,&category,&error)!=0 && category==5,"wire flags"); d.flags=6;
	std::thread worker([&] { api->destroy_material(owner,1,token,&category,&error); }); worker.join();
	Require(category==6,"material bridge owner thread");
	Require(api->destroy_material(owner,1,token,&category,&error)==0,"material bridge destroy");
	Require(api->destroy_material(owner,1,token,&category,&error)!=0 && category==5,"material bridge stale handle");
	token=0; Require(api->create_material(owner,&d,&token,&category,&error)==0,"shutdown leftover");
	Require(base->shutdown(owner,1,&error)==0,"material shutdown");
	config.generation=2; Require(base->initialise(owner,&config,&error)==0,"material restart");
	Require(api->destroy_material(owner,1,token,&category,&error)!=0 && category==5,"material stale surface generation");
	Require(base->shutdown(owner,2,&error)==0,"material restart shutdown"); base->destroy(owner);
	[window close]; [host release]; [window release];
	std::cout<<"PASS production_material_abi=1 old_generation_rejected=1 categories=InvalidData,Internal\n";
}
}
int main(int argc,char **argv)
{
	@autoreleasepool {
		try {
			Require(argc==4,"args: Metal plugin, HLMS media, existing output directory");
			[NSApplication sharedApplication];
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
			root.getHlmsManager()->registerHlms(OGRE_NEW Ogre::HlmsPbs(archives.load((std::filesystem::path(argv[2])/mainPath).string(),"FileSystem",true),&libraries));
			auto *scene=root.createSceneManager(Ogre::ST_GENERIC,1,"W08-006");
			auto *camera=scene->createCamera("W08-006 camera"); camera->setProjectionType(Ogre::PT_ORTHOGRAPHIC); camera->setOrthoWindow(2,2);
			camera->setPosition(0,0,5); camera->lookAt(0,0,0); camera->setNearClipDistance(.1f);
			scene->setAmbientLight(Ogre::ColourValue(1,1,1),Ogre::ColourValue(1,1,1),Ogre::Vector3::UNIT_Y);
			auto *textures=renderer->getTextureGpuManager();
			auto *target=textures->createTexture("W08-006 readback",Ogre::GpuPageOutStrategy::Discard,Ogre::TextureFlags::RenderToTexture,Ogre::TextureTypes::Type2D);
			target->setResolution(256,256); target->setPixelFormat(Ogre::PFG_RGBA8_UNORM); target->scheduleTransitionTo(Ogre::GpuResidency::Resident);
			auto *compositor=root.getCompositorManager2();
			compositor->createBasicWorkspaceDef("W08-006 workspace",Ogre::ColourValue(0,0,0,1),Ogre::IdString());
			auto *workspace=compositor->addWorkspace(scene,target,camera,"W08-006 workspace",true);
			World3DOgreMeshResources meshes(root); World3DOgreMaterialResources materials(root);
			MeshDescriptor quad;
			quad.positions={{-.7f,-.7f,0},{.7f,-.7f,0},{.7f,.7f,0},{-.7f,.7f,0}};
			quad.indices={0,1,2,0,2,3}; quad.normals.assign(4,{0,0,1}); quad.uv0.resize(4);
			quad.colours.assign(4,{1,1,1,1}); quad.company_mask.resize(4); quad.bounds={{-.7f,-.7f,0},{.7f,.7f,0}};
			auto mesh=meshes.CreateNativeMesh(quad,false); Require(bool(mesh),"quad allocation");
			auto *item=scene->createItem(meshes.FindNativeMesh(mesh.Value()),Ogre::SCENE_DYNAMIC);
			scene->getRootSceneNode(Ogre::SCENE_DYNAMIC)->createChildSceneNode()->attachObject(item);
			std::vector<uint8_t> grid(256*256*4,0);
			std::array<int,4> centres{};
			for (int mode=0;mode<4;++mode) {
				MaterialDescriptor d; d.mode=static_cast<MaterialMode>(mode); d.base_colour={.8f,.1f,.1f,1}; d.double_sided=true;
				auto token=materials.CreateNativeMaterial(d); Require(bool(token),"native material create");
				auto *block=materials.FindNativeMaterial(token.Value()); Require(block!=nullptr,"native material lookup");
				item->setDatablock(block);
				const auto pixels=Capture(root,target); centres[mode]=pixels[(128*256+128)*4];
				Require(centres[mode]>20,"mode has no visible centre");
				for (size_t y=0;y<128;++y) for(size_t x=0;x<128;++x)
					std::copy_n(&pixels[((y*2)*256+x*2)*4],4,&grid[((y+(mode/2)*128)*256+x+(mode%2)*128)*4]);
				item->setDatablock(root.getHlmsManager()->getHlms(Ogre::HLMS_PBS)->getDefaultDatablock());
				Require(bool(materials.DestroyNativeMaterial(token.Value())),"native material destroy");
				Require(materials.FindNativeMaterial(token.Value())==nullptr,"stale material lookup");
			}
			Save(output/"material-grid.ppm",grid);
			for (MaterialMode mode:{MaterialMode::Cutout,MaterialMode::Transparent}) {
				std::array<std::array<int,3>,3> rgb{};
				for (int step=0;step<3;++step) {
					MaterialDescriptor d; d.mode=mode; d.base_colour={.8f,.1f,.1f,step*.5f}; d.double_sided=true;
					auto token=materials.CreateNativeMaterial(d); Require(bool(token),"alpha material create");
					item->setDatablock(materials.FindNativeMaterial(token.Value()));
					const auto pixels=Capture(root,target);
					for (int channel=0;channel<3;++channel) rgb[step][channel]=pixels[(128*256+128)*4+channel];
					item->setDatablock(root.getHlmsManager()->getHlms(Ogre::HLMS_PBS)->getDefaultDatablock());
					Require(bool(materials.DestroyNativeMaterial(token.Value())),"alpha material destroy");
				}
				Require(rgb[2][0]>20,"solid colour visibility");
				for (int channel=0;channel<3;++channel) {
					std::cout<<"alpha mode="<<int(mode)<<" channel="<<channel<<" values="<<rgb[0][channel]<<","<<rgb[1][channel]<<","<<rgb[2][channel]<<"\n";
					Require(rgb[0][channel]==0,"alpha zero endpoint");
					if(mode==MaterialMode::Transparent) Require(std::abs(rgb[1][channel]*2-rgb[2][channel])<=16,"alpha half blend tolerance");
					else Require(std::abs(rgb[1][channel]-rgb[2][channel])<=8,"cutout boundary");
				}
			}
			Require(materials.LiveCount()==0,"owned materials leaked");
			scene->destroyItem(item); compositor->removeWorkspace(workspace); textures->destroyTexture(target);
			root.destroySceneManager(scene); materials.Clear(); meshes.Clear(); root.shutdown();
			std::cout<<"PASS material_modes=4 final_materials=0 centres="<<centres[0]<<","<<centres[1]<<","<<centres[2]<<","<<centres[3]<<"\n";
			}
			[contextWindow close]; contextWindow.contentView=nil; [contextWindow release];
			BridgeRoundTrip(argv);
			return 0;
		} catch(const std::exception &e) { std::cerr<<"FAIL "<<e.what()<<"\n"; return 1; }
	}
}

