/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/world3d_ogre_mesh_resources.h"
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
void Require(bool ok, const char *message) { if (!ok) throw std::runtime_error(message); }
MeshDescriptor Mesh(bool cube)
{
	MeshDescriptor mesh;
	if (!cube) {
		mesh.positions = {{-0.6f,-0.6f,0}, {0.6f,-0.6f,0}, {0,0.6f,0}};
		mesh.indices = {0,1,2};
	} else {
		mesh.positions = {{-.4f,-.4f,-.4f},{.4f,-.4f,-.4f},{.4f,.4f,-.4f},{-.4f,.4f,-.4f},{-.4f,-.4f,.4f},{.4f,-.4f,.4f},{.4f,.4f,.4f},{-.4f,.4f,.4f}};
		mesh.indices = {0,2,1,0,3,2,4,5,6,4,6,7,0,1,5,0,5,4,3,7,6,3,6,2,0,4,7,0,7,3,1,2,6,1,6,5};
	}
	const size_t n = mesh.positions.size();
	mesh.normals.assign(n, {0,0,1}); mesh.uv0.resize(n);
	mesh.colours.assign(n, {1,1,1,1}); mesh.company_mask.resize(n);
	mesh.bounds = {{-.6f,-.6f,-.6f},{.6f,.6f,.6f}};
	return mesh;
}
std::vector<uint8_t> Capture(Ogre::Root &root, Ogre::TextureGpu *texture)
{
	for (int i = 0; i < 4; ++i) Require(root.renderOneFrame(), "frame failed");
	Ogre::Image2 image; image.convertFromTexture(texture,0,0);
	const auto box = image.getData(0);
	Require(box.width == 256 && box.height == 256 && box.bytesPerPixel == 4, "wrong physical readback format");
	std::vector<uint8_t> out(256*256*4);
	for (size_t y=0; y<256; ++y) std::memcpy(out.data()+y*256*4, box.at(0,y,0),256*4);
	return out;
}
size_t Covered(const std::vector<uint8_t> &pixels)
{
	size_t result=0;
	for (size_t i=0;i<pixels.size();i+=4) if (pixels[i]>150 && pixels[i+1]<100) ++result;
	return result;
}
size_t Changed(const std::vector<uint8_t> &a,const std::vector<uint8_t> &b)
{
	size_t result=0;
	for (size_t i=0;i<a.size();i+=4) if (!std::equal(a.begin()+i,a.begin()+i+4,b.begin()+i)) ++result;
	return result;
}
void BridgeRoundTrip(char **argv)
{
	const auto *base = World3DCandidateBridgeGetApiV1(1u,sizeof(W3DBridgeApiV1));
	const auto *api = World3DCandidateBridgeGetMeshApiV1(1u,sizeof(W3DBridgeMeshApiV1));
	Require(base != nullptr && api != nullptr,"mesh ABI absent");
	Require(World3DCandidateBridgeGetMeshApiV1(2u,0u)==nullptr && World3DCandidateBridgeGetMeshApiV1(1u,sizeof(*api)+1)==nullptr,"mesh ABI version/size negotiation");
	char message[1024]{}; W3DBridgeError error{reinterpret_cast<uintptr_t>(message),sizeof(message),0};
	W3DBridgeHandle owner = 0; Require(base->create(&owner,&error)==0,"bridge owner create");
	NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0,0,128,128) styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
	window.releasedWhenClosed = NO;
	NSView *host = [[NSView alloc] initWithFrame:window.contentView.bounds]; window.contentView = host;
	const auto scale = window.backingScaleFactor;
	W3DBridgeConfig config{sizeof(config),1u,reinterpret_cast<uintptr_t>(host),{128,128},{static_cast<uint32_t>(128*scale),static_cast<uint32_t>(128*scale)},1u,
		reinterpret_cast<uintptr_t>(argv[1]),reinterpret_cast<uintptr_t>(argv[2]),reinterpret_cast<uintptr_t>(WORLD3D_MESH_TEST_PBS_CACHE),reinterpret_cast<uintptr_t>(WORLD3D_MESH_TEST_UNLIT_CACHE)};
	Require(base->initialise(owner,&config,&error)==0,message);
	auto source=Mesh(false); const auto address=[](const auto &v) { return uint64_t(reinterpret_cast<uintptr_t>(v.data())); };
	W3DBridgeMeshDescriptor wire{sizeof(wire),1u,1u,source.positions.size(),source.indices.size(),1u,0u,
		address(source.positions),address(source.normals),address(source.uv0),address(source.colours),address(source.company_mask),address(source.indices),0u,
		{-.6f,-.6f,-.6f,.6f,.6f,.6f}};
	uint32_t category=0; uint64_t token=0;
	Require(api->create_mesh(owner,&wire,&token,&category,&error)==0 && token!=0 && category==0,"bridge native allocation");
	W3DBridgeMeshInfo info{}; info.size=sizeof(info); info.version=1;
	Require(api->mesh_info(owner,1u,token,&info,&category,&error)==0 && info.vertices==3 && info.index_count==3 && info.vertex_stride==56 && info.index_bits==16 && info.dynamic==1,"bridge GPU metadata round trip");
	source.positions[0].x=-.3f;
	Require(api->update_mesh(owner,token,&wire,&category,&error)==0,"bridge update");
	wire.positions=0;
	Require(api->update_mesh(owner,token,&wire,&category,&error)!=0 && category==5,"invalid bridge descriptor category"); wire.positions=address(source.positions);
	std::thread wrong([&] { api->update_mesh(owner,token,&wire,&category,&error); }); wrong.join();
	Require(category==6,"native bridge wrong-thread category");
	Require(api->destroy_mesh(owner,1u,token,&category,&error)==0,"bridge destruction");
	Require(api->destroy_mesh(owner,1u,token,&category,&error)!=0 && category==5,"native stale bridge category");
	uint64_t leftover=0; Require(api->create_mesh(owner,&wire,&leftover,&category,&error)==0,"bridge shutdown resource fixture");
	Require(base->shutdown(owner,1u,&error)==0,"bridge shutdown");
	W3DBridgeCounts counts{}; Require(base->get_counts(owner,&counts,&error)==0 && counts.engine_root==0 && counts.render_system==0 && counts.renderer_children==0 && counts.workspaces==0,"native shutdown drainage");
	config.generation=2; Require(base->initialise(owner,&config,&error)==0,"bridge resize generation restart");
	Require(api->mesh_info(owner,1u,leftover,&info,&category,&error)!=0 && category==5,"old surface generation rejected");
	Require(base->shutdown(owner,2u,&error)==0,"bridge second shutdown"); base->destroy(owner); owner=0;
	[window close]; [host release]; [window release];
	std::cout << "PASS production_mesh_abi=1 categorized_errors=InvalidData,Internal source_generation_rejected=1 shutdown_engine_count=0\n";
}

void Save(const std::filesystem::path &path,const std::vector<uint8_t> &pixels)
{
	std::ofstream file(path,std::ios::binary); file << "P6\n256 256\n255\n";
	for (size_t i=0;i<pixels.size();i+=4) file.write(reinterpret_cast<const char *>(pixels.data()+i),3);
	Require(bool(file),"cannot save physical fixture");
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
			auto *context = root.createRenderWindow("W08-005 hidden GPU context",256,256,false,&params);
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
			auto *scene=root.createSceneManager(Ogre::ST_GENERIC,1,"W08-005");
			auto *camera=scene->createCamera("W08-005 camera"); camera->setProjectionType(Ogre::PT_ORTHOGRAPHIC); camera->setOrthoWindow(2,2);
			camera->setPosition(0,0,5); camera->lookAt(0,0,0); camera->setNearClipDistance(.1f);
			Ogre::HlmsMacroblock macro; macro.mCullMode=Ogre::CULL_NONE;
			auto *material=static_cast<Ogre::HlmsUnlitDatablock *>(root.getHlmsManager()->getHlms(Ogre::HLMS_UNLIT)->createDatablock("W08-005 red","W08-005 red",macro,Ogre::HlmsBlendblock(),Ogre::HlmsParamVec()));
			material->setUseColour(true); material->setColour(Ogre::ColourValue(1,.05f,.05f,1));
			auto *textures=renderer->getTextureGpuManager();
			auto *readback=textures->createTexture("W08-005 readback",Ogre::GpuPageOutStrategy::Discard,Ogre::TextureFlags::RenderToTexture,Ogre::TextureTypes::Type2D);
			readback->setResolution(256,256); readback->setPixelFormat(Ogre::PFG_RGBA8_UNORM); readback->scheduleTransitionTo(Ogre::GpuResidency::Resident);
			auto *compositor=root.getCompositorManager2(); compositor->createBasicWorkspaceDef("W08-005 workspace",Ogre::ColourValue(0,0,0,1),Ogre::IdString());
			auto *workspace=compositor->addWorkspace(scene,readback,camera,"W08-005 workspace",true);
			World3DOgreMeshResources meshes(root);
			Require(meshes.LiveCount()==0,"initial count"); auto source=Mesh(false);
			const auto triangle=meshes.CreateNativeMesh(source,false); Require(bool(triangle),"native triangle allocation failed");
			auto cubeSource=Mesh(true); const auto cube=meshes.CreateNativeMesh(cubeSource,true); Require(bool(cube),"native cube allocation failed");
			Require(meshes.LiveCount()==2,"two live meshes");
			auto *node=scene->getRootSceneNode(Ogre::SCENE_DYNAMIC)->createChildSceneNode();
			auto *item=scene->createItem(meshes.FindNativeMesh(triangle.Value()),Ogre::SCENE_DYNAMIC); item->setDatablock(material); node->attachObject(item);
			const auto triangleImage=Capture(root,readback); const auto trianglePixels=Covered(triangleImage); Require(trianglePixels>=100,"triangle pixel coverage"); Save(output/"triangle.ppm",triangleImage);
			for (auto &p:source.positions) p.x+=100; source.indices={2,1,0};
			const auto immutable=meshes.UpdateNativeMesh(triangle.Value(),source);
			Require(!immutable && immutable.GetError().Category()==ErrorCategory::Unsupported,"native immutable update category");
			Require(Changed(triangleImage,Capture(root,readback))==0,"caller source was borrowed");
			scene->destroyItem(item); item=scene->createItem(meshes.FindNativeMesh(cube.Value()),Ogre::SCENE_DYNAMIC); item->setDatablock(material); node->attachObject(item);
			const auto cubeImage=Capture(root,readback); const auto cubePixels=Covered(cubeImage); Require(cubePixels>=100,"cube pixel coverage"); Save(output/"cube.ppm",cubeImage);
			for (auto &p:cubeSource.positions) p.x+=.3f;
			cubeSource.bounds.min.x+=.3f; cubeSource.bounds.max.x+=.3f;
			Require(bool(meshes.UpdateNativeMesh(cube.Value(),cubeSource)),"dynamic upload failed");
			const auto updated=Capture(root,readback); const auto changed=Changed(cubeImage,updated); Require(changed>=100,"dynamic upload did not alter rendered geometry"); Save(output/"updated.ppm",updated);
			scene->destroyItem(item);
			Require(bool(meshes.DestroyNativeMesh(triangle.Value())) && meshes.LiveCount()==1,"count two to one");
			Require(bool(meshes.DestroyNativeMesh(cube.Value())) && meshes.LiveCount()==0,"count one to zero");
			const auto stale=meshes.NativeMeshInfo(cube.Value());
			Require(!stale && stale.GetError().Category()==ErrorCategory::InvalidData,"native stale info category");
			for (size_t n:{65536u,65537u}) {
				auto large=Mesh(false); large.positions.resize(n); large.normals.resize(n); large.uv0.resize(n); large.colours.resize(n); large.company_mask.resize(n);
				const auto h=meshes.CreateNativeMesh(large,false); Require(bool(h),"index fixture creation"); const auto info=meshes.NativeMeshInfo(h.Value()); Require(bool(info),"native buffer query");
				Require(info.Value().vertices==n && info.Value().vertex_stride==56 && info.Value().index_width==(n==65536?IndexWidth::Bits16:IndexWidth::Bits32),"actual GPU index width");
				Require(bool(meshes.DestroyNativeMesh(h.Value())),"index fixture destruction");
			}
			Require(meshes.LiveCount()==0,"final native count");
			compositor->removeWorkspace(workspace); textures->destroyTexture(readback); root.destroySceneManager(scene); meshes.Clear(); root.shutdown();
			std::cout << "PASS triangle_pixels="<<trianglePixels<<" cube_pixels="<<cubePixels<<" source_changed_pixels=0 dynamic_changed_pixels="<<changed<<" actual_index_bits=16,32 live_counts=0,2,1,0 final_live=0\n";
			}
			[contextWindow close]; contextWindow.contentView = nil; [contextWindow release];
			BridgeRoundTrip(argv);
			return 0;
		} catch (const std::exception &e) { std::cerr << "FAIL "<<e.what()<<"\n"; return 1; }
	}
}
