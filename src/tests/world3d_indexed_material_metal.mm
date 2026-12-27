/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/world3d_ogre_texture_resources.h"
#include "../video/cocoa/world3d_ogre_mesh_resources.h"
#include "../video/cocoa/world3d_ogre_material_resources.h"
#include "../video/cocoa/world3d_ogre_instance_resources.h"
#include "../video/cocoa/world3d_ogre_instanced_hlms.h"
#include "../video/cocoa/world3d_ogre_semantic_pass.h"
#include "OgreAbiUtils.h"
#include "OgreRoot.h"
#include "OgreRenderSystem.h"
#include "OgreArchiveManager.h"
#include "OgreHlmsManager.h"
#include "OgreHlmsDatablock.h"
#include "OgreHlmsUnlit.h"
#include "OgreCamera.h"
#include "OgreRay.h"
#include "OgreSceneManager.h"
#include "OgreSceneNode.h"
#include "OgreLight.h"
#include "OgreWindow.h"
#include "OgreTextureGpu.h"
#include "OgreTextureGpuManager.h"
#include "OgreImage2.h"
#include "OgreTextureBox.h"
#include "Compositor/OgreCompositorManager2.h"
#include "Compositor/OgreCompositorWorkspace.h"
#include "Compositor/OgreCompositorNode.h"
#include "Compositor/OgreCompositorNodeDef.h"
#include "Compositor/OgreCompositorShadowNode.h"
#include "Compositor/OgreCompositorShadowNodeDef.h"
#include "Compositor/Pass/PassScene/OgreCompositorPassSceneDef.h"
#include "Compositor/Pass/OgreCompositorPass.h"
#include "OgreRenderPassDescriptor.h"
#include "OgreVector4.h"
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <optional>
#include <set>
#include <CommonCrypto/CommonDigest.h>
#include "../3rdparty/nlohmann/json.hpp"
#include "../world3d/picking/ray_geometry.h"

using namespace World3D::Backend;
using namespace World3D::Scene;
namespace {
void Require(bool ok, const char *message) { if (!ok) throw std::runtime_error(message); }
struct WindowLease {
	NSWindow *window = nil;
	~WindowLease() { [window close]; window.contentView = nil; [window release]; }
};
struct RenderTarget {
	Ogre::Root &root;
	Ogre::SceneManager *scene = nullptr;
	Ogre::Camera *camera = nullptr;
	Ogre::TextureGpu *texture = nullptr;
	Ogre::TextureGpu *depth = nullptr; // Borrowed actual colour-pass attachment.
	Ogre::CompositorWorkspace *workspace = nullptr;
	Ogre::Light *caster = nullptr;
	Ogre::SceneNode *caster_node = nullptr;
	explicit RenderTarget(Ogre::Root &root) : root(root) {}
	~RenderTarget()
	{
		if (workspace) root.getCompositorManager2()->removeWorkspace(workspace);
		if (texture) root.getRenderSystem()->getTextureGpuManager()->destroyTexture(texture);
		if (scene) root.destroySceneManager(scene);
	}
	void Initialize()
	{
		scene = root.createSceneManager(Ogre::ST_GENERIC, 1, "W44-008 indexed colour");
		camera = scene->createCamera("indexed colour camera");
		camera->setProjectionType(Ogre::PT_ORTHOGRAPHIC); camera->setOrthoWindow(2, 2); camera->setNearClipDistance(.1f); camera->setFarClipDistance(100);
		texture = root.getRenderSystem()->getTextureGpuManager()->createTexture("indexed colour readback", Ogre::GpuPageOutStrategy::Discard, Ogre::TextureFlags::RenderToTexture, Ogre::TextureTypes::Type2D);
		texture->setResolution(256, 256); texture->setPixelFormat(Ogre::PFG_RGBA8_UNORM_SRGB); texture->_setDepthBufferDefaults(8u, true, Ogre::PFG_D32_FLOAT); texture->scheduleTransitionTo(Ogre::GpuResidency::Resident);
		auto *compositor = root.getCompositorManager2();
		compositor->createBasicWorkspaceDef("indexed colour workspace", Ogre::ColourValue(0,0,0,1), Ogre::IdString());
		workspace = compositor->addWorkspace(scene, texture, camera, "indexed colour workspace", true);
		for (auto *node : workspace->getNodeSequence()) for (auto *pass : node->_getPasses()) {
			auto *render = pass->getRenderPassDesc();
			if (render && render->mDepth.texture) { depth = render->mDepth.texture; render->mDepth.storeAction = Ogre::StoreAction::Store; render->entriesModified(Ogre::RenderPassDescriptor::Depth); }
		}
		Require(depth && depth->getPixelFormat() == Ogre::PFG_D32_FLOAT, "indexed colour actual D32 attachment");
	}
	void EnableCaster()
	{
		auto *compositor = root.getCompositorManager2();
		Ogre::ShadowNodeHelper::ShadowParam shadow{};
		shadow.technique = Ogre::SHADOWMAP_UNIFORM; shadow.resolution[0] = {256,256}; shadow.addLightType(Ogre::Light::LT_SPOTLIGHT);
		Ogre::ShadowNodeHelper::createShadowNodeWithSettings(compositor, root.getRenderSystem()->getCapabilities(), "indexed caster shadow", {shadow}, false);
		compositor->validateAllNodes();
		auto *definition = compositor->getShadowNodeDefinitionNonConst("indexed caster shadow");
		Require(definition->getNumShadowTextureDefinitions() == 1, "single genuine caster map definition");
		auto *map = definition->getShadowTextureDefinitionNonConst(0);
		map->constantBiasScale = map->normalOffsetBias = map->autoConstantBiasScale = map->autoNormalOffsetBiasScale = 0;
		for (size_t i = 0; i < definition->getNumTargetPasses(); ++i) for (auto *pass : definition->getTargetPass(i)->getCompositorPasses()) pass->mStoreActionDepth = Ogre::StoreAction::Store;
		caster = scene->createLight(); caster->setType(Ogre::Light::LT_SPOTLIGHT); caster->setCastShadows(true);
		caster->setSpotlightRange(Ogre::Degree(40), Ogre::Degree(50)); caster->setAttenuation(20,1,0,0);
		caster->setShadowNearClipDistance(.1f); caster->setShadowFarClipDistance(20); caster->setShadowFarDistance(20);
		/* Keep colour lighting unchanged while exercising the real shadow pass. */
		caster->setDiffuseColour(0,0,0); caster->setSpecularColour(0,0,0);
		caster_node = scene->getRootSceneNode(Ogre::SCENE_DYNAMIC)->createChildSceneNode(); caster_node->attachObject(caster);
		compositor->removeWorkspace(workspace); workspace = nullptr;
		const auto node_name = "AutoGen " + Ogre::IdString("indexed colour workspace/Node").getReleaseText();
		auto *node = compositor->getNodeDefinitionNonConst(node_name);
		auto *pass = static_cast<Ogre::CompositorPassSceneDef *>(node->getTargetPass(0)->getCompositorPasses()[0]); pass->mShadowNode = "indexed caster shadow";
		workspace = compositor->addWorkspace(scene, texture, camera, "indexed colour workspace", true); depth = nullptr;
		for (auto *part : workspace->getNodeSequence()) for (auto *render_pass : part->_getPasses()) {
			auto *render = render_pass->getRenderPassDesc();
			if (render && render->mDepth.texture) { depth = render->mDepth.texture; render->mDepth.storeAction = Ogre::StoreAction::Store; render->entriesModified(Ogre::RenderPassDescriptor::Depth); }
		}
		Require(depth && depth->getPixelFormat() == Ogre::PFG_D32_FLOAT, "caster colour actual D32 attachment");
	}
};
struct OwnedResources {
	LifecycleGuard lifecycle;
	RenderThreadGuard thread;
	World3DOgreTextureResources native_textures;
	World3DOgreMeshResources native_meshes;
	World3DOgreMaterialResources native_materials;
	TextureResources textures;
	MeshResources meshes;
	MaterialResources materials;
	World3DOgreInstanceResources instances;
	uint64_t instance = 0;
	uint64_t rear_instance = 0;
	OwnedResources(Ogre::Root &root, Ogre::SceneManager &scene, World3DOgreInstancedHlms &hlms) :
		native_textures(root), native_meshes(root), native_materials(root, &native_textures),
		textures(lifecycle, thread, &native_textures), meshes(lifecycle, thread, &native_meshes),
		materials(lifecycle, thread, &native_materials, false, &textures), instances(root, scene, hlms, native_meshes, native_materials)
	{
		thread.Claim(); lifecycle.Completed(LifecycleCall::Initialize);
	}
	~OwnedResources()
	{
		if (instance) instances.Destroy(instance);
		if (rear_instance) instances.Destroy(rear_instance);
		materials.ReleaseAll(); meshes.ReleaseAll(); textures.ReleaseAll();
	}
};
MeshDescriptor Cube()
{
	MeshDescriptor mesh;
	const std::array<std::array<World3D::Vec3, 3>, 6> faces{{
		{{{0,0,1},{1,0,0},{0,1,0}}}, {{{1,0,0},{0,0,-1},{0,1,0}}},
		{{{0,0,-1},{-1,0,0},{0,1,0}}}, {{{-1,0,0},{0,0,1},{0,1,0}}},
		{{{0,1,0},{1,0,0},{0,0,-1}}}, {{{0,-1,0},{1,0,0},{0,0,1}}}
	}};
	for (const auto &face : faces) {
		const uint32_t base = static_cast<uint32_t>(mesh.positions.size());
		for (const auto &uv : std::array<std::array<float, 2>, 4>{{{0,0},{1,0},{1,1},{0,1}}}) {
			const auto &n = face[0], &u = face[1], &v = face[2];
			mesh.positions.push_back({.5f*n.x+(uv[0]-.5f)*u.x+(uv[1]-.5f)*v.x, .5f*n.y+(uv[0]-.5f)*u.y+(uv[1]-.5f)*v.y, .5f*n.z+(uv[0]-.5f)*u.z+(uv[1]-.5f)*v.z});
			mesh.normals.push_back(n); mesh.uv0.push_back(uv); mesh.colours.push_back({1,1,1,1}); mesh.company_mask.push_back(1);
		}
		for (uint32_t index : {0u,1u,2u,0u,2u,3u}) mesh.indices.push_back(base+index);
	}
	mesh.bounds = {{-.5f,-.5f,-.5f},{.5f,.5f,.5f}};
	Require(mesh.positions.size() == 24 && mesh.indices.size() == 36 && ValidateMeshDescriptor(mesh), "closed cube fixture");
	return mesh;
}
std::vector<uint8_t> Capture(Ogre::Root &root, Ogre::TextureGpu *texture)
{
	for (int frame = 0; frame < 4; ++frame) Require(root.renderOneFrame(), "indexed colour frame failed");
	Ogre::Image2 image; image.convertFromTexture(texture, 0, 0); const auto box = image.getData(0);
	Require(box.width == 256 && box.height == 256 && box.bytesPerPixel == 4, "sRGB readback extent/layout");
	std::vector<uint8_t> pixels(256*256*4);
	for (size_t y = 0; y < 256; ++y) std::memcpy(pixels.data()+y*256*4, box.at(0,y,0), 256*4);
	return pixels;
}
void CheckColours(const std::vector<uint8_t> &pixels, const std::array<uint8_t, 3> &ordinary, const std::array<float, 3> &tint = {1,1,1})
{
	const std::array<std::array<uint8_t, 3>, 4> expected{{{0,0,0}, ordinary, {0,0,0}, {211,67,29}}};
	for (size_t stripe = 0; stripe < 4; ++stripe) {
		const size_t x = 80+32*stripe, pixel = (128*256+x)*4;
		for (size_t channel = 0; channel < 3; ++channel) {
			// Palette sampling decodes sRGB before linear vertex modulation; the target encodes it again.
			const double srgb=expected[stripe][channel]/255.0;
			const double linear=(srgb<=.04045?srgb/12.92:std::pow((srgb+.055)/1.055,2.4))*tint[channel];
			const int encoded=int(std::lround(255*(linear<=.0031308?linear*12.92:1.055*std::pow(linear,1/2.4)-.055)));
			std::cout << "sample x=" << x << " channel=" << channel << " actual=" << unsigned(pixels[pixel+channel]) << " expected=" << encoded << "\n";
			Require(std::abs(int(pixels[pixel+channel])-encoded) <= 3, "indexed UV/source-zero/remapped-zero/sRGB/vertex-tint/company-tint oracle");
		}
	}
}
void Save(const std::filesystem::path &path, const std::vector<uint8_t> &pixels)
{
	std::ofstream file(path, std::ios::binary); file << "P6\n256 256\n255\n";
	for (size_t i = 0; i < pixels.size(); i += 4) file.write(reinterpret_cast<const char *>(pixels.data()+i), 3);
	Require(bool(file), "indexed colour image write");
}
void ColourOracle(Ogre::Root &root, RenderTarget &target, World3DOgreInstancedHlms &hlms, const std::filesystem::path &output)
{
	OwnedResources f(root, *target.scene, hlms);
	auto index = f.textures.Create({4,1,TextureFormat::R8_UNorm,{0,17,42,198}}, false); Require(bool(index), "core index texture");
	TextureDescriptor lut{256,1,TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(1024,255)};
	for (size_t channel = 0; channel < 4; ++channel) { lut.bytes[17*4+channel] = std::array<uint8_t,4>{37,113,211,255}[channel]; lut.bytes[198*4+channel] = std::array<uint8_t,4>{211,67,29,255}[channel]; }
	lut.bytes[42*4+3] = 0; // Resolved remap-to-zero; source0 deliberately has nonzero LUT colour/alpha.
	auto palette = f.textures.Create(lut, true); Require(bool(palette), "core dynamic palette texture");
	auto mesh = f.meshes.Create(Cube(), false); Require(bool(mesh), "core closed cube");
	MaterialDescriptor descriptor; descriptor.mode = MaterialMode::Emissive; descriptor.texture = index.Value(); descriptor.palette_texture = palette.Value(); descriptor.cast_shadows = false; descriptor.receive_shadows = false;
	auto material = f.materials.Create(descriptor);
	if (!material) throw std::runtime_error("indexed core/native material create: "+material.GetError().Message());
	const auto mesh_token = f.meshes.NativeTokenForSubmission(mesh.Value()), material_token = f.materials.NativeTokenForSubmission(material.Value()); Require(bool(mesh_token) && bool(material_token), "resolved native submission tokens");
	const auto mesh_identity = f.native_meshes.FindNativeMesh(mesh_token.Value()); auto *material_identity = f.native_materials.FindNativeMaterial(material_token.Value());
	InstanceBatchKey key; key.mesh = mesh.Value(); key.material = material.Value(); key.cast_shadows = false; key.receive_shadows = false;
	InstanceDescriptor instance; instance.object_id = {World3D::RenderObjectCategory::Object,1,1}; instance.company_colour = {0,0,0,1};
	const std::array<InstanceDescriptor, 1> data{instance}; const auto batch = BuildInstanceBatch(key, data); Require(bool(batch), "real core-handle batch");
	auto native_instance = f.instances.Create(mesh_token.Value(), material_token.Value(), *batch); Require(bool(native_instance), "native indexed instance"); f.instance = native_instance.Value();
	const std::array<Ogre::Vector3, 4> cameras{{{0,0,5},{5,0,0},{0,0,-5},{-5,0,0}}};
	std::vector<uint8_t> before;
	for (size_t yaw = 0; yaw < cameras.size(); ++yaw) {
		target.camera->setPosition(cameras[yaw]); target.camera->lookAt(0,0,0);
		before = Capture(root, target.texture); Save(output/("indexed-yaw-"+std::to_string(yaw*90)+".ppm"), before);
		std::cout << "yaw=" << yaw*90 << "\n"; CheckColours(before, {37,113,211});
	}
	lut.bytes[17*4] = 83; lut.bytes[17*4+1] = 199; lut.bytes[17*4+2] = 41;
	Require(bool(f.textures.Update(palette.Value(), lut)), "dynamic native LUT update");
	const auto after = Capture(root, target.texture); Save(output/"indexed-lut-updated.ppm", after); CheckColours(after, {83,199,41});
	Require(after != before, "LUT update did not change actual pixels");
	Require(f.meshes.NativeTokenForSubmission(mesh.Value()).Value() == mesh_token.Value() && f.materials.NativeTokenForSubmission(material.Value()).Value() == material_token.Value() && f.native_meshes.FindNativeMesh(mesh_token.Value()) == mesh_identity && f.native_materials.FindNativeMaterial(material_token.Value()) == material_identity, "LUT update replaced geometry/material");
	Require(f.native_meshes.LiveCount() == 1 && f.native_materials.LiveCount() == 1 && f.native_textures.LiveCount() == 2 && f.instances.LiveCount() == 1, "indexed resource baseline changed");
	// A temporary closed cube changes only vertex RGB; company black must remain bypassed.
	constexpr std::array<float,3> tint{.25f,.5f,.75f};auto tinted_geometry=Cube();
	for(auto &colour:tinted_geometry.colours)colour={tint[0],tint[1],tint[2],1};
	const auto tinted_mesh=f.meshes.Create(tinted_geometry,false);Require(bool(tinted_mesh),"tinted closed cube mesh");
	const auto tinted_token=f.meshes.NativeTokenForSubmission(tinted_mesh.Value());Require(bool(tinted_token),"tinted cube submission token");
	auto tinted_key=key;tinted_key.mesh=tinted_mesh.Value();const auto tinted_batch=BuildInstanceBatch(tinted_key,data);Require(bool(tinted_batch),"hostile company tinted cube batch");
	Require(bool(f.instances.Destroy(f.instance)),"untinted instance temporary release");f.instance=0;
	const auto tinted_instance=f.instances.Create(tinted_token.Value(),material_token.Value(),*tinted_batch);Require(bool(tinted_instance),"native tinted cube instance");f.instance=tinted_instance.Value();
	const auto tinted=Capture(root,target.texture);Save(output/"indexed-vertex-tint.ppm",tinted);CheckColours(tinted,{83,199,41},tint);
	Require(tinted!=after,"vertex RGB tint did not change actual indexed pixels");
	Require(f.materials.NativeTokenForSubmission(material.Value()).Value()==material_token.Value() && f.native_materials.FindNativeMaterial(material_token.Value())==material_identity && f.native_materials.LiveCount()==1 && f.native_textures.LiveCount()==2 && f.native_meshes.LiveCount()==2 && f.instances.LiveCount()==1,"vertex tint replaced retained palette/index/material resources");
	Require(bool(f.instances.Destroy(f.instance)),"tinted instance release");f.instance=0;
	Require(bool(f.meshes.Destroy(tinted_mesh.Value())),"temporary tinted mesh release");
	const auto restored_instance=f.instances.Create(mesh_token.Value(),material_token.Value(),*batch);Require(bool(restored_instance),"original cube instance restoration");f.instance=restored_instance.Value();
	const auto restored=Capture(root,target.texture);Save(output/"indexed-vertex-restored.ppm",restored);CheckColours(restored,{83,199,41});
	Require(restored==after,"vertex tint restoration did not restore original indexed pixels");
	Require(f.native_meshes.FindNativeMesh(mesh_token.Value())==mesh_identity && f.native_materials.FindNativeMaterial(material_token.Value())==material_identity && f.native_meshes.LiveCount()==1 && f.native_materials.LiveCount()==1 && f.native_textures.LiveCount()==2 && f.instances.LiveCount()==1,"vertex tint restoration changed resource baseline");
	Require(bool(f.instances.Destroy(f.instance)), "indexed instance release"); f.instance = 0;
	Require(bool(f.materials.Destroy(material.Value())), "indexed material release");
	Require(bool(f.meshes.Destroy(mesh.Value())), "indexed mesh release");
	Require(bool(f.textures.Destroy(index.Value())) && bool(f.textures.Destroy(palette.Value())), "indexed core texture release");
	Require(f.instances.LiveCount() == 0 && f.native_materials.LiveCount() == 0 && f.native_meshes.LiveCount() == 0 && f.native_textures.LiveCount() == 0 && f.textures.LiveCount() == 0 && f.materials.LiveCount() == 0, "indexed ownership did not drain");
	std::cout << "PASS indexed_colour_yaws=4 actual_sRGB_tolerance=3 source_zero_discard=1 remapped_zero_discard=1 hostile_company_tint_bypassed=1 dynamic_LUT_without_remesh=1 linear_vertex_tint_and_restoration=1 final_owned=0 caster_semantic_depth_picking_world_gui=NOT_VERIFIED\n";
}
std::vector<float> CaptureDepth(Ogre::TextureGpu *texture)
{
	Ogre::Image2 image; image.convertFromTexture(texture, 0, 0); const auto box = image.getData(0);
	Require(box.width == 256 && box.height == 256 && box.bytesPerPixel == sizeof(float), "indexed D32 readback layout");
	std::vector<float> values(256*256);
	for (size_t y = 0; y < 256; ++y) std::memcpy(values.data()+y*256, box.at(0,y,0), 256*sizeof(float));
	return values;
}
struct LighthouseBody {
	std::shared_ptr<const MeshDescriptor> geometry;
	TextureDescriptor indices,palette;
	World3D::RenderObjectKey key;
};
LighthouseBody ReadLighthouseBody(const std::filesystem::path &path)
{
	std::ifstream input(path);Require(bool(input),"production lighthouse export missing");nlohmann::json data;input>>data;
	Require(data.at("version")==1 && data.at("source_sprite")==2602 && data.at("manifest_sha256")=="602e307bcb5e023cbb39f446aedfa907705c7c78ab18b025088eea99b1d76b77","production lighthouse source identity");
	MeshDescriptor mesh;const auto point=[](const auto &a){return World3D::Vec3{a.at(0).template get<float>(),a.at(1).template get<float>(),a.at(2).template get<float>()};};
	for(const auto &p:data.at("positions"))mesh.positions.push_back(point(p));for(const auto &n:data.at("normals"))mesh.normals.push_back(point(n));
	mesh.tangents=data.at("tangents").get<decltype(mesh.tangents)>();mesh.uv0=data.at("uv0").get<decltype(mesh.uv0)>();mesh.colours=data.at("colours").get<decltype(mesh.colours)>();mesh.company_mask=data.at("company_mask").get<decltype(mesh.company_mask)>();mesh.indices=data.at("indices").get<decltype(mesh.indices)>();mesh.bounds={point(data.at("bounds").at(0)),point(data.at("bounds").at(1))};Require(ValidateMeshDescriptor(mesh),"production lighthouse export mesh");
	LighthouseBody body;body.geometry=std::make_shared<const MeshDescriptor>(std::move(mesh));const auto &key=data.at("key");body.key={World3D::RenderObjectCategory(key.at(0).get<uint8_t>()),key.at(1).get<uint32_t>(),key.at(2).get<uint64_t>()};Require(body.key.IsValid() && body.key.category==World3D::RenderObjectCategory::Object,"production lighthouse logical key");
	std::ifstream indices(path.parent_path()/"indices.r8",std::ios::binary);Require(bool(indices),"production lighthouse index plane missing");body.indices={data.at("atlas_width").get<uint32_t>(),data.at("atlas_height").get<uint32_t>(),TextureFormat::R8_UNorm,{std::istreambuf_iterator<char>(indices),{}}};
	Require(body.indices.bytes.size()<=16u*1024u*1024u && body.indices.bytes.size()==size_t(body.indices.width)*body.indices.height,"production lighthouse index layout");
	std::array<unsigned char,CC_SHA256_DIGEST_LENGTH> digest{};CC_SHA256(body.indices.bytes.data(),CC_LONG(body.indices.bytes.size()),digest.data());std::string hash;constexpr char hex[]="0123456789abcdef";for(auto byte:digest){hash+=hex[byte>>4];hash+=hex[byte&15];}Require(hash==data.at("indices_sha256").get<std::string>(),"production lighthouse index hash");
	body.palette={256,1,TextureFormat::RGBA8_sRGB,data.at("palette").get<std::vector<uint8_t>>()};Require(body.palette.bytes.size()==1024,"production lighthouse palette layout");return body;
}
void LighthouseOracle(Ogre::Root &root,RenderTarget &target,World3DOgreInstancedHlms &hlms,const std::filesystem::path &output,const LighthouseBody &body)
{
	OwnedResources f(root,*target.scene,hlms);const auto indices=f.textures.Create(body.indices,false),palette=f.textures.Create(body.palette,true);Require(bool(indices)&&bool(palette),"production lighthouse owned index/palette upload");
	const auto mesh=f.meshes.Create(*body.geometry,false);Require(bool(mesh),"production lighthouse actual native mesh");MaterialDescriptor descriptor;descriptor.texture=indices.Value();descriptor.palette_texture=palette.Value();descriptor.roughness=1;
	const auto material=f.materials.Create(descriptor);Require(bool(material),"production lighthouse opaque indexed material");InstanceDescriptor instance;instance.object_id=body.key;const auto &b=body.geometry->bounds;instance.transform[3]=-(b.min.x+b.max.x)*.5f;instance.transform[7]=-(b.min.y+b.max.y)*.5f;instance.transform[11]=-(b.min.z+b.max.z)*.5f;
	InstanceBatchKey key;key.mesh=mesh.Value();key.material=material.Value();const std::array instances{instance};const auto batch=BuildInstanceBatch(key,instances);Require(bool(batch),"production lighthouse logical instance");const auto mesh_token=f.meshes.NativeTokenForSubmission(mesh.Value()),material_token=f.materials.NativeTokenForSubmission(material.Value());Require(bool(mesh_token)&&bool(material_token),"production lighthouse native submission tokens");const auto created=f.instances.Create(mesh_token.Value(),material_token.Value(),*batch);Require(bool(created),"production lighthouse native submission");f.instance=created.Value();
	IndexedPaletteLut lut;lut.source_epoch=1;std::copy(body.palette.bytes.begin(),body.palette.bytes.end(),lut.rgba.begin());const auto coverage=CreateIndexedCoverage(body.indices,lut,descriptor);Require(bool(coverage),"production lighthouse coverage");const std::array primitives{SemanticPrimitive{body.geometry,descriptor,instance,RenderLayer::OpaqueObjects,std::make_shared<const IndexedCoverage>(coverage.Value())}};
	World3DOgreSemanticPass semantic(root,*target.scene,*target.camera,*target.workspace,f.native_meshes);target.scene->setAmbientLight(Ogre::ColourValue::White,Ogre::ColourValue::White,Ogre::Vector3::UNIT_Y);const std::array<Ogre::Vector3,4> cameras{{{0,.5f,5},{5,.5f,0},{0,.5f,-5},{-5,.5f,0}}};
	for(size_t yaw=0;yaw<cameras.size();++yaw){
		target.camera->setPosition(cameras[yaw]);target.camera->lookAt(0,0,0);const auto colour=Capture(root,target.texture);const auto depth=CaptureDepth(target.depth);World3DSemanticDepthCapture semantic_depth;const auto ids=semantic.Render(primitives,256,256,0,&semantic_depth);Require(bool(ids)&&semantic_depth.values.size()==depth.size(),"production lighthouse semantic capture");size_t visible=0;std::set<std::array<uint8_t,3>> distinct;
		for(size_t pixel=0;pixel<depth.size();++pixel){const std::array<uint8_t,3> encoded{ids.Value().rgba[4*pixel],ids.Value().rgba[4*pixel+1],ids.Value().rgba[4*pixel+2]};if(encoded==std::array<uint8_t,3>{})continue;const auto decoded=ids.Value().table.Decode(encoded);Require(decoded && decoded->object==body.key && decoded->layer==RenderLayer::OpaqueObjects,"production lighthouse exact semantic owner");Require(std::isfinite(depth[pixel]) && std::abs(depth[pixel]-semantic_depth.values[pixel])<2e-6,"production lighthouse actual colour/semantic D32 parity");++visible;distinct.insert({colour[4*pixel],colour[4*pixel+1],colour[4*pixel+2]});}
		Require(visible>1000 && distinct.size()>5,"production lighthouse textured solid pixels absent");Require(Capture(root,target.texture)==colour && CaptureDepth(target.depth)==depth,"production lighthouse semantic restoration");Save(output/("lighthouse-yaw-"+std::to_string(yaw*90)+".ppm"),colour);
		// Keep the production opaque material: measure its lighting response at each
		// pixel with black/white LUTs, then apply the native source colour in linear space.
		auto white=body.palette,black=body.palette;for(size_t i=1;i<256;++i)for(unsigned c=0;c<3;++c){white.bytes[4*i+c]=255;black.bytes[4*i+c]=0;}
		Require(bool(f.textures.Update(palette.Value(),white)),"production lighthouse white lighting control");const auto lit_white=Capture(root,target.texture);Require(bool(f.textures.Update(palette.Value(),black)),"production lighthouse black lighting control");const auto lit_black=Capture(root,target.texture);Require(bool(f.textures.Update(palette.Value(),body.palette)) && Capture(root,target.texture)==colour,"production lighthouse lighting control restoration");
		const auto linear=[](uint8_t byte){const double v=byte/255.;return v<=.04045?v/12.92:std::pow((v+.055)/1.055,2.4);};
		size_t exact_samples=0;std::set<uint8_t> sampled_indices;const auto &geometry=*body.geometry;
		for(unsigned y=4;y<252;y+=4)for(unsigned x=4;x<252;x+=4){
			const auto ray=target.camera->getCameraToViewportRay((x+.5f)/256,(y+.5f)/256);const auto &o=ray.getOrigin(),&d=ray.getDirection();const World3D::Ray3 query{{o.x,o.y,o.z},{d.x,d.y,d.z}};
			std::optional<World3D::Picking::TriangleRayHit> nearest;std::array<float,2> uv{};
			for(size_t face=0;face<geometry.indices.size();face+=3){std::array<World3D::Vec3,3> points;for(unsigned c=0;c<3;++c){const auto p=geometry.positions[geometry.indices[face+c]];points[c]={p.x+instance.transform[3],p.y+instance.transform[7],p.z+instance.transform[11]};}const auto hit=World3D::Picking::RayTriangle(query,points[0],points[1],points[2]);if(!hit || (nearest && nearest->distance<=hit->distance))continue;nearest=hit;uv={};for(unsigned c=0;c<3;++c)for(unsigned axis=0;axis<2;++axis)uv[axis]+=float(hit->barycentric[c])*geometry.uv0[geometry.indices[face+c]][axis];}
			if(!nearest || std::ranges::any_of(nearest->barycentric,[](double v){return v<.1;}))continue;
			const float u=uv[0]*body.indices.width,v=uv[1]*body.indices.height;if(u-std::floor(u)<.1f || u-std::floor(u)>.9f || v-std::floor(v)<.1f || v-std::floor(v)>.9f)continue;
			const auto index=body.indices.bytes.at(size_t(v)*body.indices.width+size_t(u));Require(index!=0,"production lighthouse exact pick found transparent source");const size_t pixel=size_t(y)*256+x;
			for(unsigned channel=0;channel<3;++channel){const size_t at=4*pixel+channel;Require(lit_white[at]<254,"production lighthouse lighting calibration clipped");const double low=linear(lit_black[at]),value=std::clamp(low+linear(body.palette.bytes[4*index+channel])*(linear(lit_white[at])-low),0.,1.);const int expected=int(std::lround(255*(value<=.0031308?value*12.92:1.055*std::pow(value,1/2.4)-.055)));if(std::abs(int(colour[at])-expected)>3)std::cout<<"lighthouse_source_mismatch x="<<x<<" y="<<y<<" channel="<<channel<<" index="<<unsigned(index)<<" actual="<<unsigned(colour[at])<<" expected="<<expected<<"\n";Require(std::abs(int(colour[at])-expected)<=3,"production lighthouse exact source UV/sRGB colour");}
			const auto &p=nearest->point;const auto clip=target.camera->getProjectionMatrixWithRSDepth()*(target.camera->getViewMatrix()*Ogre::Vector4(p.x,p.y,p.z,1));Require(std::abs(depth[pixel]-clip.z/clip.w)<2e-5,"production lighthouse exact triangle pick/D32");sampled_indices.insert(index);++exact_samples;
		}
		Require(exact_samples>=16 && sampled_indices.size()>=2,"production lighthouse insufficient exact source/pick samples");std::cout<<"lighthouse_exact_source_samples="<<exact_samples<<" source_indices="<<sampled_indices.size()<<"\n";
		auto changed=body.palette;for(size_t i=1;i<256;++i){changed.bytes[4*i]=17;changed.bytes[4*i+1]=211;changed.bytes[4*i+2]=83;}Require(bool(f.textures.Update(palette.Value(),changed)),"production lighthouse palette control upload");const auto control=Capture(root,target.texture);size_t differences=0;for(size_t i=0;i<colour.size();i+=4)if(!std::equal(colour.begin()+i,colour.begin()+i+3,control.begin()+i))++differences;Require(differences>1000,"production lighthouse ignored indexed source palette");Require(bool(f.textures.Update(palette.Value(),body.palette)) && Capture(root,target.texture)==colour,"production lighthouse palette restoration");
		Require(f.native_meshes.LiveCount()==1 && f.native_materials.LiveCount()==1 && f.native_textures.LiveCount()==2 && f.instances.LiveCount()==1,"production lighthouse native resource baseline");std::cout<<"lighthouse_yaw="<<yaw*90<<" body_pixels="<<visible<<" distinct_rgb="<<distinct.size()<<" palette_control_changed="<<differences<<" exact_owner_D32=1\n";
	}
	Require(bool(f.instances.Destroy(f.instance)),"production lighthouse instance drain");f.instance=0;Require(bool(f.materials.Destroy(material.Value()))&&bool(f.meshes.Destroy(mesh.Value())),"production lighthouse geometry drain");Require(bool(f.textures.Destroy(indices.Value()))&&bool(f.textures.Destroy(palette.Value())),"production lighthouse texture drain");Require(f.instances.LiveCount()==0 && f.native_materials.LiveCount()==0 && f.native_meshes.LiveCount()==0 && f.native_textures.LiveCount()==0,"production lighthouse final owned baseline");
	std::cout<<"PASS production_lighthouse_body_yaws=4 indexed_source_palette=1 exact_owner_D32=1 final_owned=0 full_runtime_physical=NOT_VERIFIED\n";
}
void CoverageOracle(Ogre::Root &root, RenderTarget &target, World3DOgreInstancedHlms &hlms, const std::filesystem::path &output, bool caster = false)
{
	OwnedResources f(root, *target.scene, hlms);
	const auto geometry = std::make_shared<const MeshDescriptor>(Cube());
	const auto mesh = f.meshes.Create(*geometry, false); Require(bool(mesh), "coverage core cube");
	const auto mesh_token = f.meshes.NativeTokenForSubmission(mesh.Value()); Require(bool(mesh_token), "coverage native cube");
	const TextureDescriptor front_indices{8,1,TextureFormat::R8_UNorm,{17,0,42,17,18,19,20,17}}, rear_indices{1,1,TextureFormat::R8_UNorm,{198}};
	IndexedPaletteLut lut; lut.source_epoch = 77;
	for (unsigned i = 0; i < 256; ++i) for (unsigned channel = 0; channel < 4; ++channel) lut.rgba[4*i+channel] = std::array<uint8_t,4>{37,113,211,255}[channel];
	for (unsigned channel = 0; channel < 4; ++channel) lut.rgba[4*198+channel] = std::array<uint8_t,4>{211,67,29,255}[channel];
	lut.rgba[4*42+3] = 0; lut.rgba[4*18+3] = 128; lut.rgba[4*19+3] = 127; lut.rgba[4*20+3] = 129;
	const auto front_texture = f.textures.Create(front_indices, false), rear_texture = f.textures.Create(rear_indices, false);
	const auto palette = f.textures.Create({256,1,TextureFormat::RGBA8_sRGB,{lut.rgba.begin(),lut.rgba.end()}}, true);
	Require(bool(front_texture) && bool(rear_texture) && bool(palette), "coverage owned texture triple");
	MaterialDescriptor descriptor; descriptor.mode = MaterialMode::Emissive; descriptor.texture = front_texture.Value(); descriptor.palette_texture = palette.Value(); descriptor.cast_shadows = descriptor.receive_shadows = false;
	descriptor.cast_shadows = caster;
	MaterialDescriptor rear_descriptor = descriptor; rear_descriptor.texture = rear_texture.Value();
	const auto rear_material = f.materials.Create(rear_descriptor); Require(bool(rear_material), "coverage rear material");
	InstanceDescriptor front; front.object_id = {World3D::RenderObjectCategory::Object,30,77}; front.company_colour = {0,0,0,1};
	InstanceDescriptor rear; rear.object_id = {World3D::RenderObjectCategory::Object,31,77}; rear.transform = {.8f,0,0,0,0,.8f,0,0,0,0,.8f,0};
	const auto place = [&](MaterialHandle material, const InstanceDescriptor &instance) {
		InstanceBatchKey key; key.mesh = mesh.Value(); key.material = material; key.cast_shadows = caster; key.receive_shadows = false;
		const std::array data{instance}; const auto batch = BuildInstanceBatch(key, data); Require(bool(batch), "coverage typed instance batch");
		const auto token = f.materials.NativeTokenForSubmission(material); Require(bool(token), "coverage native material token");
		if (caster) f.native_materials.FindNativeMaterial(token.Value())->mShadowConstantBias = 0;
		const auto created = f.instances.Create(mesh_token.Value(), token.Value(), *batch); Require(bool(created), "coverage native instance"); return created.Value();
	};
	f.rear_instance = place(rear_material.Value(), rear);
	const std::array<Ogre::Vector3,4> cameras{{{0,0,5},{5,0,0},{0,0,-5},{-5,0,0}}};
	std::array<std::vector<uint8_t>,4> cutout_reference;
	std::shared_ptr<const IndexedCoverage> previous_coverage;
	World3DOgreSemanticPass semantic(root, *target.scene, *target.camera, *target.workspace, f.native_meshes);
	for (unsigned stage = 0; stage < 4; ++stage) {
		if (stage) { descriptor.mode = MaterialMode::Cutout; descriptor.base_colour[3] = .5f; descriptor.alpha_cutoff = stage == 1 ? 0.f : 64.f/255.f; }
		if (stage == 3) {
			lut.rgba[4*18+3] = 0; lut.rgba[4*19+3] = 255; ++lut.palette_revision;
			Require(bool(f.textures.Update(palette.Value(), {256,1,TextureFormat::RGBA8_sRGB,{lut.rgba.begin(),lut.rgba.end()}})), "coverage LUT alpha update");
			Require(previous_coverage && previous_coverage->lut.rgba[4*18+3] == 128 && previous_coverage->lut.rgba[4*19+3] == 127 && previous_coverage->lut.palette_revision == 0, "presented coverage mutated with LUT producer");
		}
		const auto material = f.materials.Create(descriptor); Require(bool(material), "coverage front material");
		f.instance = place(material.Value(), front);
		const auto coverage = CreateIndexedCoverage(front_indices, lut, descriptor); Require(bool(coverage), "coverage immutable front snapshot");
		const auto published = std::make_shared<const IndexedCoverage>(coverage.Value());
		const auto rear_coverage = CreateIndexedCoverage(rear_indices, lut, rear_descriptor); Require(bool(rear_coverage), "coverage rear successful-upload snapshot");
		const SemanticPrimitive rear_primitive{geometry,rear_descriptor,rear,RenderLayer::OpaqueObjects,std::make_shared<const IndexedCoverage>(rear_coverage.Value())};
		const std::array primitives{SemanticPrimitive{geometry,descriptor,front,RenderLayer::OpaqueObjects,published},rear_primitive};
		/* Literal order: source0, remap0, opaque, alpha128, alpha127, alpha129.
		 * At opacity1/2 and cutoff64/255, alpha128 is exact equality. */
		const std::array<bool,6> visible = stage < 2 ? std::array<bool,6>{false,false,true,true,true,true} : stage == 2 ? std::array<bool,6>{false,false,true,true,false,true} : std::array<bool,6>{false,false,true,false,true,true};
		for (unsigned yaw = 0; yaw < cameras.size(); ++yaw) {
			target.camera->setPosition(cameras[yaw]); target.camera->lookAt(0,0,0);
			if (caster) { target.caster_node->setPosition(cameras[yaw]); target.caster->setDirection(-cameras[yaw].normalisedCopy()); }
			const auto colour = Capture(root, target.texture); const auto colour_depth = CaptureDepth(target.depth);
			Ogre::CompositorShadowNode *shadow = nullptr; std::vector<float> shadow_depth;
			if (caster) {
				shadow = target.workspace->findShadowNode("indexed caster shadow");
				Require(shadow && shadow->getNumActiveShadowCastingLights() == 1 && shadow->isShadowMapIdxActive(0) && shadow->getLightAssociatedWith(0) == target.caster, "genuine spotlight caster pass inactive");
				const auto &maps = shadow->getContiguousShadowMapTex(); Require(maps.size() == 1 && maps[0]->getPixelFormat() == Ogre::PFG_D32_FLOAT, "genuine caster D32 texture");
				shadow_depth = CaptureDepth(maps[0]);
			}
			if (stage == 1) cutout_reference[yaw] = colour;
			Save(output/(std::string(caster ? "caster-coverage-" : "coverage-")+std::to_string(stage)+"-yaw-"+std::to_string(yaw*90)+".ppm"), colour);
			const auto texture_baseline = root.getRenderSystem()->getTextureGpuManager()->getEntries().size();
			World3DSemanticDepthCapture semantic_depth;
			const auto ids = semantic.Render(primitives,256,256,0,&semantic_depth); Require(bool(ids), "indexed semantic native coverage capture");
			Require(semantic_depth.values.size() == 256*256 && semantic_depth.reverse_depth == root.getRenderSystem()->isReverseDepth(), "indexed semantic actual D32/reverse depth");
			for (unsigned stripe = 0; stripe < visible.size(); ++stripe) {
				const size_t pixel = 128*256+88+16*stripe;
				const uint8_t expected_id = visible[stripe] ? 1 : 2;
				Require(ids.Value().rgba[4*pixel] == expected_id && ids.Value().rgba[4*pixel+1] == 0 && ids.Value().rgba[4*pixel+2] == 0, "indexed exact front/rear semantic RGB");
				const auto decoded = ids.Value().table.Decode({ids.Value().rgba[4*pixel],0,0});
				Require(decoded && decoded->object == (visible[stripe] ? front.object_id : rear.object_id) && decoded->layer == RenderLayer::OpaqueObjects, "indexed full semantic owner/layer");
				const float radius = visible[stripe] ? .5f : .4f;
				const Ogre::Vector4 point(cameras[yaw].x*radius/5,0,cameras[yaw].z*radius/5,1);
				const auto clip = target.camera->getProjectionMatrixWithRSDepth() * (target.camera->getViewMatrix() * point);
				const double expected_depth = clip.z/clip.w;
				Require(std::isfinite(colour_depth[pixel]) && std::abs(colour_depth[pixel]-expected_depth) <= 2e-6, "indexed colour analytic front/rear D32");
				Require(std::isfinite(semantic_depth.values[pixel]) && std::abs(semantic_depth.values[pixel]-expected_depth) <= 2e-6 && std::abs(semantic_depth.values[pixel]-colour_depth[pixel]) <= 2e-6, "indexed semantic/colour depth parity");
				if (caster) {
					/* Pick a literal front UV stripe interior, then locate that ray in
					 * the actual perspective shadow map. Its rear hit has radius.4. */
					const float horizontal = 2.f*(88.5f+16*stripe)/256.f-1;
					const Ogre::Vector3 right(cameras[yaw].z/5,0,-cameras[yaw].x/5);
					const Ogre::Vector4 front_point(cameras[yaw].x/10+right.x*horizontal,0,cameras[yaw].z/10+right.z*horizontal,1);
					const auto shadow_matrix = shadow->getViewProjectionMatrix(0);
					const auto sample = shadow_matrix*front_point;
					const double u = sample.x/sample.w, v = sample.y/sample.w;
					Require(u > 0 && u < 1 && v > 0 && v < 1, "caster sample outside actual shadow projection");
					const size_t shadow_pixel = size_t(v*256)*256+size_t(u*256);
					const auto projected = shadow_matrix*point;
					const double expected_shadow = projected.z/projected.w;
					std::cout << "caster_stage=" << stage << " yaw=" << yaw*90 << " stripe=" << stripe << " front=" << visible[stripe] << " texel=" << shadow_pixel << " actual=" << shadow_depth[shadow_pixel] << " expected=" << expected_shadow << "\n";
					Require(std::isfinite(shadow_depth[shadow_pixel]) && std::abs(shadow_depth[shadow_pixel]-expected_shadow) <= 2e-6, "genuine caster literal front/rear analytic D32");
				}
				for (unsigned channel = 0; channel < 3; ++channel) {
					const int expected = !visible[stripe] ? std::array<uint8_t,3>{211,67,29}[channel] : stage == 0 ? std::array<uint8_t,3>{37,113,211}[channel] : cutout_reference[yaw][4*pixel+channel];
					Require(std::abs(int(colour[4*pixel+channel])-expected) <= 3, "indexed coverage actual colour front/rear");
				}
			}
			Require(Capture(root, target.texture) == colour && CaptureDepth(target.depth) == colour_depth, "semantic pass did not restore indexed colour/depth");
			Require(root.getRenderSystem()->getTextureGpuManager()->getEntries().size() == texture_baseline && f.native_textures.LiveCount() == 3 && f.native_meshes.LiveCount() == 1 && f.native_materials.LiveCount() == 2 && f.instances.LiveCount() == 2 && f.textures.LiveCount() == 3 && f.meshes.LiveCount() == 1 && f.materials.LiveCount() == 2, "semantic coverage changed native resource baseline");
			std::cout << "coverage_stage=" << stage << " yaw=" << yaw*90 << " genuine_caster=" << caster << " literal_front_rear_samples=6 exact_ID=1 actual_D32=1 reverse_depth=" << semantic_depth.reverse_depth << " restored_colour_depth=1\n";
		}
		previous_coverage = published;
		Require(bool(f.instances.Destroy(f.instance)), "coverage front instance drain"); f.instance = 0;
		Require(bool(f.materials.Destroy(material.Value())), "coverage front material drain");
	}
	Require(bool(f.instances.Destroy(f.rear_instance)), "coverage rear instance drain"); f.rear_instance = 0;
	Require(bool(f.materials.Destroy(rear_material.Value())) && bool(f.meshes.Destroy(mesh.Value())), "coverage material/mesh drain");
	Require(bool(f.textures.Destroy(front_texture.Value())) && bool(f.textures.Destroy(rear_texture.Value())) && bool(f.textures.Destroy(palette.Value())), "coverage texture drain");
	Require(f.instances.LiveCount() == 0 && f.native_materials.LiveCount() == 0 && f.native_meshes.LiveCount() == 0 && f.native_textures.LiveCount() == 0 && f.textures.LiveCount() == 0 && f.meshes.LiveCount() == 0 && f.materials.LiveCount() == 0, "coverage final owned baseline");
	if (!caster) std::cout << "PASS indexed_coverage_yaws=4 stages=4 source0_remap0=1 cutoff_equality_adjacent_opacity=1 LUT_alpha_snapshot_update=1 colour_D32_ID_semanticD32=1 final_owned=0 caster_picking_runtime_palette_world_gui=NOT_VERIFIED\n";
	else std::cout << "PASS genuine_shadow_caster_yaws=4 stages=4 literal_front_rear_D32=96 explicit_shadow_biases=0 colour_D32_ID_semanticD32=1 final_owned=0 picking_runtime_palette_world_gui=NOT_VERIFIED\n";
}
}
int main(int argc, char **argv)
{
	@autoreleasepool {
		try {
			Require(argc == 4, "args: Metal plugin framework, HLMS media, existing output directory");
			std::optional<LighthouseBody> body;if(const char *path=std::getenv("WORLD3D_LIGHTHOUSE_BODY"))body=ReadLighthouseBody(path);
			[NSApplication sharedApplication]; const std::filesystem::path output(argv[3]); WindowLease window;
			const auto cookie = Ogre::generateAbiCookie(); Ogre::Root root(&cookie, "", "", (output/"indexed-material-ogre.log").string());
			root.loadPlugin(argv[1], false, nullptr); auto *renderer = root.getRenderSystemByName("Metal Rendering Subsystem"); Require(renderer != nullptr, "Metal unavailable"); root.setRenderSystem(renderer); root.initialise(false);
			Ogre::NameValuePairList params; params["hidden"] = "true"; params["gamma"] = "No";
			auto *context = root.createRenderWindow("W44-008 indexed colour hidden", 256, 256, false, &params);
			const void *view = nullptr; context->getCustomAttribute("UIView", &view); window.window = [reinterpret_cast<NSView *>(const_cast<void *>(view)).window retain]; window.window.releasedWhenClosed = NO;
			auto &archives = Ogre::ArchiveManager::getSingleton(); Ogre::String main_path; Ogre::StringVector library_paths; Ogre::ArchiveVec libraries;
			Ogre::HlmsUnlit::getDefaultPaths(main_path, library_paths);
			for (const auto &path : library_paths) libraries.push_back(archives.load((std::filesystem::path(argv[2])/path).string(), "FileSystem", true));
			root.getHlmsManager()->registerHlms(OGRE_NEW Ogre::HlmsUnlit(archives.load((std::filesystem::path(argv[2])/main_path).string(), "FileSystem", true), &libraries));
			libraries.clear(); Ogre::HlmsPbs::getDefaultPaths(main_path, library_paths);
			for (const auto &path : library_paths) libraries.push_back(archives.load((std::filesystem::path(argv[2])/path).string(), "FileSystem", true));
			auto *hlms = OGRE_NEW World3DOgreInstancedHlms(archives.load((std::filesystem::path(argv[2])/main_path).string(), "FileSystem", true), &libraries); root.getHlmsManager()->registerHlms(hlms);
			const char *lower = std::getenv("WORLD3D_INDEXED_LOWER_GPU");
			if (lower && std::strcmp(lower, "1") == 0) {
				hlms->setOptimizationStrategy(Ogre::ConstBufferPool::LowerGpuOverhead);
				std::cout << "indexed_strategy=LowerGpuOverhead\n";
			} else {
				std::cout << "indexed_strategy=default_unchanged\n";
			}
			hlms->setDebugOutputPath(true, false, output.string()+"/");
			{ RenderTarget target(root); target.Initialize(); if(body)LighthouseOracle(root,target,*hlms,output,*body);else{ColourOracle(root, target, *hlms, output); CoverageOracle(root, target, *hlms, output); target.EnableCaster(); CoverageOracle(root, target, *hlms, output, true);} }
			root.shutdown(); return 0;
		} catch (const std::exception &e) { std::cerr << "FAIL " << e.what() << "\n"; return 1; }
	}
}
