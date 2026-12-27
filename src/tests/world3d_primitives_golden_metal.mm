/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/world3d_ogre_semantic_pass.h"
#include "../video/cocoa/world3d_ogre_mesh_resources.h"
#include "../video/cocoa/world3d_ogre_material_resources.h"
#include "../video/cocoa/world3d_ogre_object_resources.h"
#include "../video/cocoa/world3d_ogre_instance_resources.h"
#include "../video/cocoa/world3d_ogre_instanced_hlms.h"
#include "../world3d/scene/diagnostic_proxy.h"
#include "../world3d/landscape/terrain_uv.h"
#include "../world3d/landscape/terrain_semantics.h"
#include "../world3d/picking/hover_highlight.h"
#include "../3rdparty/nlohmann/json.hpp"
#include "OgreRoot.h"
#include "OgreAbiUtils.h"
#include "OgreArchiveManager.h"
#include "OgreHlmsManager.h"
#include "OgreHlmsUnlit.h"
#include "OgreHlmsUnlitDatablock.h"
#include "OgreHlmsSamplerblock.h"
#include "OgreSceneNode.h"
#include "OgreItem.h"
#include "Vao/OgreVaoManager.h"
#include "OgreRenderSystem.h"
#include "OgreSceneManager.h"
#include "OgreCamera.h"
#include "OgreWindow.h"
#include "OgreTextureGpuManager.h"
#include "OgreTextureGpu.h"
#include "OgreTextureBox.h"
#include "OgreImage2.h"
#include "Compositor/OgreCompositorManager2.h"
#include "Compositor/OgreCompositorWorkspace.h"
#include "Compositor/OgreCompositorNode.h"
#include "Compositor/Pass/OgreCompositorPass.h"
#include "OgreRenderPassDescriptor.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cmath>
#include <map>
#include <chrono>
using namespace World3D;
using namespace World3D::Scene;
using namespace World3D::Backend;
namespace {
constexpr uint32_t GoldenSide=512;
void Require(bool condition,const char *message) { if (!condition) throw std::runtime_error(message); }
std::vector<uint8_t> Capture(Ogre::Root &root,Ogre::TextureGpu *target)
{
	for (int i=0;i<4;++i) Require(root.renderOneFrame(),"colour frame");
	Ogre::Image2 image; image.convertFromTexture(target,0,0); const auto box=image.getData(0); Require(box.width==GoldenSide && box.height==GoldenSide && box.bytesPerPixel==4,"colour readback layout");
	std::vector<uint8_t> result(GoldenSide*GoldenSide*4); for (size_t y=0;y<GoldenSide;++y) std::memcpy(result.data()+y*GoldenSide*4,box.at(0,y,0),GoldenSide*4); return result;
}
MeshDescriptor Quad()
{
	MeshDescriptor mesh; mesh.positions={{-.4f,-.4f,0},{.4f,-.4f,0},{.4f,.4f,0},{-.4f,.4f,0}}; mesh.normals.assign(4,{0,0,1}); mesh.uv0.resize(4); mesh.colours.assign(4,{1,1,1,1}); mesh.company_mask.resize(4); mesh.indices={0,1,2,0,2,3}; mesh.bounds={{-.4f,-.4f,0},{.4f,.4f,0}}; return mesh;
}
void SemanticSmoke(Ogre::Root &root,Ogre::SceneManager &scene,Ogre::Camera &camera,Ogre::CompositorWorkspace &workspace,Ogre::TextureGpu *target,World3DOgreMeshResources &meshes,World3DOgreMaterialResources &materials,World3DOgreObjectResources &objects)
{
	const auto geometry=std::make_shared<const MeshDescriptor>(Quad()); MaterialDescriptor material; material.mode=MaterialMode::Emissive; material.base_colour={1,0,0,1}; material.double_sided=true;
	const auto mesh=meshes.CreateNativeMesh(*geometry,false),mat=materials.CreateNativeMaterial(material); Require(bool(mesh) && bool(mat),"smoke assets");
	ObjectDescriptor descriptor; descriptor.mesh=MeshHandle::FromValue(mesh.Value()); descriptor.material=MaterialHandle::FromValue(mat.Value()); descriptor.key={RenderObjectCategory::Object,1,0x123456789abcdef0ULL};
	const auto object=objects.CreateNativeObject(mesh.Value(),mat.Value(),descriptor); Require(bool(object),"smoke object"); const auto colour=Capture(root,target);
	World3DOgreSemanticPass semantic(root,scene,camera,workspace,meshes); SemanticPrimitive input; input.mesh=geometry; input.material=material; input.instance.object_id=descriptor.key;
	const auto check=[&](bool visible) {
		const auto ids=semantic.Render({&input,1},GoldenSide,GoldenSide); Require(bool(ids),"W08-017 semantic GPU pass absent"); Require(ids.Value().rgba.size()==GoldenSide*GoldenSide*4,"semantic size");
		const size_t centre=(256*GoldenSide+256)*4; const auto key=ids.Value().table.Decode({ids.Value().rgba[centre],ids.Value().rgba[centre+1],ids.Value().rgba[centre+2]});
		Require(bool(key)==visible,"semantic alpha visibility"); if (key) Require(key->object==descriptor.key && key->layer==RenderLayer::OpaqueObjects,"semantic full key/layer");
		Require(workspace.getEnabled() && Capture(root,target)==colour,"semantic altered source state"); Require(meshes.LiveCount()==1 && materials.LiveCount()==1 && objects.LiveCount()==1,"semantic leaked resources");
	};
	check(true); input.material.mode=MaterialMode::Cutout; input.material.base_colour[3]=.25f; check(false); input.material.base_colour[3]=.5f; check(true); input.material.mode=MaterialMode::Transparent; input.material.base_colour[3]=0; check(false);
	Require(bool(objects.DestroyNativeObject(object.Value())) && bool(materials.DestroyNativeMaterial(mat.Value())) && bool(meshes.DestroyNativeMesh(mesh.Value())),"smoke teardown");
	std::cout<<"PASS semantic_smoke=512 full_id_and_layer=1 cutoff_equality=1 zero_alpha_absent=1 source_state_restored=1\n";
}
struct GoldenReference { std::vector<uint8_t> rgba; std::vector<std::optional<SemanticKey>> keys; };
struct GoldenFragment { bool hit=false; double z=-INFINITY,alpha=1; std::array<double,3> rgb{}; };
GoldenReference Reference(std::span<const SemanticPrimitive> primitives)
{
	GoldenReference out{std::vector<uint8_t>(GoldenSide*GoldenSide*4,0),std::vector<std::optional<SemanticKey>>(GoldenSide*GoldenSide)};
	for (size_t i=0;i<GoldenSide*GoldenSide;++i) out.rgba[i*4+3]=255;
	std::vector<double> opaque_depth(GoldenSide*GoldenSide,-INFINITY),id_depth=opaque_depth;
	std::vector<GoldenFragment> fragments(GoldenSide*GoldenSide);
	for (int phase=0;phase<2;++phase) for (const auto &p:primitives) {
		const bool transparent=p.material.mode==MaterialMode::Transparent; if (transparent!=(phase==1)) continue;
		std::fill(fragments.begin(),fragments.end(),GoldenFragment{}); const auto &mesh=*p.mesh;
		struct Vertex { double x,y,z,alpha; std::array<double,3> rgb; }; std::vector<Vertex> vertices;
		for (size_t i=0;i<mesh.positions.size();++i) {
			const auto v=mesh.positions[i]; const auto &m=p.instance.transform;
			const double x=double(m[0])*v.x+double(m[1])*v.y+double(m[2])*v.z+m[3],y=double(m[4])*v.x+double(m[5])*v.y+double(m[6])*v.z+m[7],z=double(m[8])*v.x+double(m[9])*v.y+double(m[10])*v.z+m[11];
			const double weight=mesh.company_mask[i]; Vertex point{(x+4)*64,(4-y)*64,z,p.material.base_colour[3]*mesh.colours[i][3]*p.instance.colour[3]*(1-weight+weight*p.instance.company_colour[3]),{}};
			for (size_t c=0;c<3;++c) point.rgb[c]=p.material.base_colour[c]*(p.material.mode==MaterialMode::Emissive?1:1/3.14159265358979323846)*mesh.colours[i][c]*p.instance.colour[c]*(1-weight+weight*p.instance.company_colour[c]);
			vertices.push_back(point);
		}
		for (size_t triangle=0;triangle<mesh.indices.size();triangle+=3) {
			const auto &a=vertices[mesh.indices[triangle]],&b=vertices[mesh.indices[triangle+1]],&c=vertices[mesh.indices[triangle+2]];
			const double area=(b.y-c.y)*(a.x-c.x)+(c.x-b.x)*(a.y-c.y); if (std::abs(area)<1e-10) continue;
			const int left=std::max(0,int(std::floor(std::min({a.x,b.x,c.x})))),right=std::min(511,int(std::ceil(std::max({a.x,b.x,c.x}))));
			const int top=std::max(0,int(std::floor(std::min({a.y,b.y,c.y})))),bottom=std::min(511,int(std::ceil(std::max({a.y,b.y,c.y}))));
			for (int py=top;py<=bottom;++py) for (int px=left;px<=right;++px) {
				const double x=px+.5,y=py+.5,wa=((b.y-c.y)*(x-c.x)+(c.x-b.x)*(y-c.y))/area,wb=((c.y-a.y)*(x-c.x)+(a.x-c.x)*(y-c.y))/area,wc=1-wa-wb;
				if (wa< -1e-9 || wb< -1e-9 || wc< -1e-9) continue;
				const double alpha=wa*a.alpha+wb*b.alpha+wc*c.alpha;
				if ((p.material.mode==MaterialMode::Cutout && alpha+1e-8<p.material.alpha_cutoff) || (transparent && alpha<=0)) continue;
				const double z=wa*a.z+wb*b.z+wc*c.z; auto &pixel=fragments[py*GoldenSide+px]; if (pixel.hit && z<pixel.z) continue;
				pixel.hit=true; pixel.z=z; pixel.alpha=alpha; for (size_t channel=0;channel<3;++channel) pixel.rgb[channel]=wa*a.rgb[channel]+wb*b.rgb[channel]+wc*c.rgb[channel];
			}
		}
		for (size_t i=0;i<fragments.size();++i) {
			const auto &f=fragments[i]; if (!f.hit || f.z+1e-8<opaque_depth[i]) continue;
			for (size_t channel=0;channel<3;++channel) {
				const double value=transparent?f.rgb[channel]*f.alpha+(out.rgba[i*4+channel]/255.0)*(1-f.alpha):f.rgb[channel];
				out.rgba[i*4+channel]=uint8_t(std::clamp(std::lround(value*255),0l,255l));
			}
			if (!transparent) opaque_depth[i]=f.z;
			if (f.z+1e-8>=id_depth[i]) { out.keys[i]=SemanticKey{p.instance.object_id,p.layer}; id_depth[i]=f.z; }
		}
	}
	return out;
}
double LinearSsim(const std::vector<uint8_t> &a,const std::vector<uint8_t> &b)
{
	std::array<double,11> kernel{}; double total=0;
	for (int i=-5;i<=5;++i) { kernel[i+5]=std::exp(-double(i*i)/(2*1.5*1.5)); total+=kernel[i+5]; } for (double &w:kernel) w/=total;
	double sum=0; size_t samples=0;
	for (int y=5;y<507;++y) for (int x=5;x<507;++x) for (size_t channel=0;channel<3;++channel) {
		double mx=0,my=0,xx=0,yy=0,xy=0;
		for (int dy=-5;dy<=5;++dy) for (int dx=-5;dx<=5;++dx) {
			const size_t index=((y+dy)*GoldenSide+x+dx)*4+channel; const double weight=kernel[dx+5]*kernel[dy+5],av=a[index]/255.0,bv=b[index]/255.0;
			mx+=weight*av; my+=weight*bv; xx+=weight*av*av; yy+=weight*bv*bv; xy+=weight*av*bv;
		}
		sum+=((2*mx*my+.0001)*(2*(xy-mx*my)+.0009))/((mx*mx+my*my+.0001)*(std::max(0.0,xx-mx*mx)+std::max(0.0,yy-my*my)+.0009)); ++samples;
	}
	return sum/samples;
}
void SavePpm(const std::filesystem::path &path,const std::vector<uint8_t> &rgba)
{
	std::ofstream file(path,std::ios::binary); file<<"P6\n512 512\n255\n"; for (size_t i=0;i<rgba.size();i+=4) file.write(reinterpret_cast<const char *>(rgba.data()+i),3); Require(bool(file),"golden image write");
}
std::shared_ptr<const MeshDescriptor> Cube()
{
	MeshDescriptor cube; cube.positions={{-.6f,-.2f,-.2f},{.6f,-.2f,-.2f},{.6f,.2f,-.2f},{-.6f,.2f,-.2f},{-.6f,-.2f,.2f},{.6f,-.2f,.2f},{.6f,.2f,.2f},{-.6f,.2f,.2f}};
	cube.indices={0,2,1,0,3,2,4,5,6,4,6,7,0,1,5,0,5,4,3,7,6,3,6,2,0,4,7,0,7,3,1,2,6,1,6,5}; cube.normals.assign(8,{0,0,1}); cube.uv0.resize(8); cube.colours.assign(8,{1,1,1,1}); cube.company_mask.assign(8,1); cube.bounds={{-.6f,-.2f,-.2f},{.6f,.2f,.2f}}; return std::make_shared<const MeshDescriptor>(std::move(cube));
}
void GoldenScene(Ogre::Root &root,Ogre::SceneManager &scene,Ogre::Camera &camera,Ogre::CompositorWorkspace &workspace,Ogre::TextureGpu *target,World3DOgreMeshResources &meshes,World3DOgreMaterialResources &materials,World3DOgreObjectResources &objects,const std::filesystem::path &output)
{
	struct Actor { SemanticPrimitive primitive; bool instanced=false,deleted=false; uint64_t token=0; };
	std::vector<Actor> actors; const auto quad=std::make_shared<const MeshDescriptor>(Quad());
	const auto add=[&](std::shared_ptr<const MeshDescriptor> mesh,MaterialDescriptor material,RenderObjectKey key,RenderLayer layer,float x,float y,float z,bool instanced=false) -> Actor & {
		Actor actor; actor.primitive.mesh=std::move(mesh); actor.primitive.material=material; actor.primitive.instance.object_id=key; actor.primitive.layer=layer; actor.primitive.instance.transform[3]=x; actor.primitive.instance.transform[7]=y; actor.primitive.instance.transform[11]=z; actor.instanced=instanced; actors.push_back(std::move(actor)); return actors.back();
	};
	MaterialDescriptor red; red.base_colour={.8f,.1f,.1f,1}; red.double_sided=true;
	add(quad,red,{RenderObjectCategory::Tile,1,1},RenderLayer::Terrain,-3,3,0);
	red.mode=MaterialMode::Cutout; red.base_colour[3]=.5f; add(quad,red,{RenderObjectCategory::Tile,2,1},RenderLayer::CutoutVegetation,-1.8f,3,0);
	red.base_colour[3]=.25f; add(quad,red,{RenderObjectCategory::Tile,3,1},RenderLayer::CutoutVegetation,-.6f,3,0);
	MaterialDescriptor blue; blue.mode=MaterialMode::Emissive; blue.base_colour={.1f,.2f,.8f,1}; blue.double_sided=true; add(quad,blue,{RenderObjectCategory::Tile,10,1},RenderLayer::Terrain,.6f,3,0);
	red.mode=MaterialMode::Transparent; red.base_colour[3]=.5f; add(quad,red,{RenderObjectCategory::Tile,4,1},RenderLayer::Transparent,.6f,3,.2f);
	red.mode=MaterialMode::Emissive; red.base_colour[3]=1; add(quad,red,{RenderObjectCategory::Tile,5,1},RenderLayer::Effects,1.8f,3,0);
	red.mode=MaterialMode::Transparent; red.base_colour[3]=0; add(quad,red,{RenderObjectCategory::Tile,6,1},RenderLayer::Transparent,3,2,0);
	red.mode=MaterialMode::Emissive; red.base_colour={1,0,1,1}; add(quad,red,{RenderObjectCategory::Object,900,1},RenderLayer::OpaqueObjects,3,3,0).deleted=true;
	for (uint32_t i=0;i<4;++i) {
		auto coloured=Quad(); coloured.colours.assign(4,{.25f,.5f,1.f,i==0?1.f:float(i-1)*.5f});
		MaterialDescriptor material; material.mode=i==0?MaterialMode::Emissive:MaterialMode::Cutout; material.double_sided=true;
		add(std::make_shared<const MeshDescriptor>(std::move(coloured)),material,{RenderObjectCategory::Object,910+i,1},RenderLayer::CutoutVegetation,-3+2*float(i),2,0);
	}
	const auto cube=Cube(); MaterialDescriptor white; white.mode=MaterialMode::Emissive; white.double_sided=true;
	for (uint32_t i=0;i<3;++i) {
		auto &actor=add(cube,white,{RenderObjectCategory::Vehicle,1+i,0x123456789abcdef0ULL+i},RenderLayer::OpaqueObjects,-2+2*float(i),1,0,true); actor.primitive.instance.company_colour={0,0,0,1}; actor.primitive.instance.company_colour[i]=1;
		if (i==1) actor.primitive.instance.transform={0,-1,0,0,1,0,0,1,0,0,1,0};
	}
	for (uint32_t i=0;i<7;++i) {
		auto proxy=BuildDiagnosticProxy(static_cast<ProxyClass>(i)); Require(bool(proxy),"golden proxy"); const auto layer=(i==2 || i==3)?RenderLayer::Infrastructure:(i==6?RenderLayer::Effects:RenderLayer::OpaqueObjects);
		add(std::make_shared<const MeshDescriptor>(std::move(proxy->mesh)),proxy->material,{RenderObjectCategory::Object,100+i,1},layer,-3+2*float(i%4),i<4?-1.2f:-3.2f,0);
	}
	std::map<const MeshDescriptor *,uint64_t> mesh_tokens; std::vector<uint64_t> material_tokens; std::vector<InstanceDescriptor> instance_data; uint64_t instance_material=0,instance_mesh=0;
	for (auto &actor:actors) {
		const auto &p=actor.primitive;
		if (!mesh_tokens.contains(p.mesh.get())) { const auto mesh=meshes.CreateNativeMesh(*p.mesh,false); Require(bool(mesh),"golden mesh"); mesh_tokens[p.mesh.get()]=mesh.Value(); }
		const auto mesh=mesh_tokens.at(p.mesh.get());
		if (actor.instanced) {
			if (!instance_material) { const auto mat=materials.CreateNativeMaterial(p.material); Require(bool(mat),"instance material"); instance_material=mat.Value(); material_tokens.push_back(mat.Value()); }
			instance_mesh=mesh; instance_data.push_back(p.instance); continue;
		}
		const auto mat=materials.CreateNativeMaterial(p.material); Require(bool(mat),"golden material"); material_tokens.push_back(mat.Value());
		ObjectDescriptor d; d.mesh=MeshHandle::FromValue(mesh); d.material=MaterialHandle::FromValue(mat.Value()); d.key=p.instance.object_id; d.layer=p.layer; d.transform.translation={p.instance.transform[3],p.instance.transform[7],p.instance.transform[11]};
		const auto object=objects.CreateNativeObject(mesh,mat.Value(),d); Require(bool(object),"golden object"); actor.token=object.Value();
	}
	auto &hlms=*static_cast<World3DOgreInstancedHlms *>(root.getHlmsManager()->getHlms(Ogre::HLMS_PBS)); World3DOgreInstanceResources instances(root,scene,hlms,meshes,materials);
	InstanceBatchKey batch_key; batch_key.mesh=MeshHandle::FromValue(instance_mesh); batch_key.material=MaterialHandle::FromValue(instance_material); const auto packed=BuildInstanceBatch(batch_key,instance_data); Require(bool(packed),"golden batch"); const auto batch=instances.Create(instance_mesh,instance_material,*packed); Require(bool(batch),"golden instancing");
	const auto with_deleted=Capture(root,target); Require(with_deleted[(64*GoldenSide+448)*4]>200,"deleted candidate was never rendered");
	for (auto &actor:actors) if (actor.deleted) { Require(bool(objects.DestroyNativeObject(actor.token)),"golden delete"); actor.token=0; }
	std::vector<SemanticPrimitive> input; for (const auto &actor:actors) if (!actor.deleted) input.push_back(actor.primitive);
	const auto colour=Capture(root,target); const auto reference=Reference(input); SavePpm(output/"actual.ppm",colour); SavePpm(output/"reference.ppm",reference.rgba);
	const size_t baseline_meshes=meshes.LiveCount(),baseline_materials=materials.LiveCount(),baseline_objects=objects.LiveCount();
	World3DOgreSemanticPass semantic(root,scene,camera,workspace,meshes); const auto semantic_count=root.getHlmsManager()->getHlms(Ogre::HLMS_UNLIT)->getDatablockMap().size();
	const auto ids=semantic.Render(input,GoldenSide,GoldenSide); Require(bool(ids),"golden semantic pass"); const auto repeated=semantic.Render(input,GoldenSide,GoldenSide); Require(bool(repeated),"repeat semantic pass"); Require(ids.Value().rgba==repeated.Value().rgba,"semantic capture not deterministic");
	Require(Capture(root,target)==colour,"semantic pass changed colour scene"); Require(meshes.LiveCount()==baseline_meshes && materials.LiveCount()==baseline_materials && objects.LiveCount()==baseline_objects && root.getHlmsManager()->getHlms(Ogre::HLMS_UNLIT)->getDatablockMap().size()==semantic_count,"golden semantic resource leak");
	std::ofstream raw(output/"semantic.rgba",std::ios::binary); raw.write(reinterpret_cast<const char *>(ids.Value().rgba.data()),ids.Value().rgba.size());
	std::ofstream layers(output/"semantic-layers.u8",std::ios::binary),indices(output/"semantic-indices.u32le",std::ios::binary),table(output/"semantic-table.json"); table<<"{\"schema\":1,\"encoding\":\"rgb24-frame-index\",\"keys\":[";
	for (size_t i=0;i<ids.Value().table.Keys().size();++i) { const auto key=ids.Value().table.Keys()[i]; if (i) table<<','; table<<"{\"index\":"<<i+1<<",\"category\":"<<unsigned(key.object.category)<<",\"id\":"<<key.object.authoritative_id<<",\"generation\":"<<key.object.generation<<",\"layer\":"<<unsigned(key.layer)<<'}'; } table<<"]}\n";
	size_t bad_ids=0; int maximum_error=0; std::map<SemanticKey,size_t> coverage;
	for (size_t i=0;i<GoldenSide*GoldenSide;++i) {
		const auto &rgba=ids.Value().rgba; const auto key=ids.Value().table.Decode({rgba[i*4],rgba[i*4+1],rgba[i*4+2]});
		if (key) ++coverage[*key]; if (key!=reference.keys[i] || (!key && (rgba[i*4] || rgba[i*4+1] || rgba[i*4+2]))) { if (bad_ids==0) std::cout<<"first_bad_id_pixel="<<i%GoldenSide<<','<<i/GoldenSide<<"\n"; ++bad_ids; }
		for (size_t c=0;c<3;++c) maximum_error=std::max(maximum_error,std::abs(int(colour[i*4+c])-int(reference.rgba[i*4+c])));
		const uint8_t layer=key?uint8_t(key->layer):255; layers.write(reinterpret_cast<const char *>(&layer),1); const uint8_t index[]{rgba[i*4],rgba[i*4+1],rgba[i*4+2],0}; indices.write(reinterpret_cast<const char *>(index),4);
	}
	const double ssim=LinearSsim(colour,reference.rgba); std::cout<<"golden_max_rgb_error="<<maximum_error<<" linear_rgb_ssim="<<ssim<<" id_layer_mismatches="<<bad_ids<<"\n";
	std::ofstream metrics(output/"metrics.json"); metrics<<"{\"width\":512,\"height\":512,\"maximum_rgb_error\":"<<maximum_error<<",\"linear_rgb_ssim\":"<<ssim<<",\"id_layer_mismatches\":"<<bad_ids<<"}\n";
	Require(maximum_error<=8,"golden RGB error"); Require(ssim>=.995,"golden SSIM"); Require(bad_ids==0,"golden ID/layer coverage");
	for (const auto &p:input) {
		const auto count=coverage[{p.instance.object_id,p.layer}];
		// Tile10 contributes blue through tile4, but the nearest semantic surface is4.
		const bool no_nearest_pixel=(p.instance.object_id.category==RenderObjectCategory::Tile && (p.instance.object_id.authoritative_id==3 || p.instance.object_id.authoritative_id==6 || p.instance.object_id.authoritative_id==10)) || (p.instance.object_id.category==RenderObjectCategory::Object && p.instance.object_id.authoritative_id==911);
		Require(no_nearest_pixel?count==0:count>=10,"missing or unexpected primitive coverage");
	}
	Require(coverage[{{RenderObjectCategory::Object,900,1},RenderLayer::OpaqueObjects}]==0,"deleted object ID remains");
	Require(bool(instances.Destroy(batch.Value())),"golden batch teardown"); for (const auto &actor:actors) if (actor.token) Require(bool(objects.DestroyNativeObject(actor.token)),"golden object teardown");
	for (uint64_t mat:material_tokens) Require(bool(materials.DestroyNativeMaterial(mat)),"golden material teardown"); for (const auto &[descriptor,mesh]:mesh_tokens) Require(bool(meshes.DestroyNativeMesh(mesh)),"golden mesh teardown");
	Require(meshes.LiveCount()==0 && materials.LiveCount()==0 && objects.LiveCount()==0,"golden baseline not restored");
	std::cout<<"PASS golden=512x512 material_modes=4 company_instances=3 proxy_classes=7 deletion=1 exact_semantic_layers=1 baseline_restored=1\n";
}
void RawAlphaCoverage(Ogre::Root &root,Ogre::SceneManager &scene,Ogre::Camera &camera,Ogre::CompositorWorkspace &workspace,Ogre::TextureGpu *target,World3DOgreMeshResources &meshes,World3DOgreMaterialResources &materials,const std::filesystem::path &output)
{
	MeshDescriptor triangle; triangle.positions={{-1,-.5f,0},{1,-.5f,0},{0,1,0}}; triangle.normals.assign(3,{0,0,1}); triangle.uv0.resize(3); triangle.colours={{1,1,1,-1},{1,1,1,1},{1,1,1,1}}; triangle.company_mask.resize(3); triangle.indices={0,1,2}; triangle.bounds={{-1,-.5f,0},{1,1,0}};
	SemanticPrimitive primitive; primitive.mesh=std::make_shared<const MeshDescriptor>(triangle); primitive.material.mode=MaterialMode::Cutout; primitive.material.double_sided=true; primitive.instance.object_id={RenderObjectCategory::Object,922,1};
	const auto mesh=meshes.CreateNativeMesh(triangle,false); const auto material=materials.CreateNativeMaterial(primitive.material); Require(bool(mesh) && bool(material),"raw alpha assets");
	InstanceBatchKey key; key.mesh=MeshHandle::FromValue(mesh.Value()); key.material=MaterialHandle::FromValue(material.Value());
	const auto batch=BuildInstanceBatch(key,{&primitive.instance,1}); Require(bool(batch),"raw alpha CPU batch");
	auto &hlms=*static_cast<World3DOgreInstancedHlms *>(root.getHlmsManager()->getHlms(Ogre::HLMS_PBS)); World3DOgreInstanceResources instances(root,scene,hlms,meshes,materials);
	const auto handle=instances.Create(mesh.Value(),material.Value(),*batch); Require(bool(handle),"raw alpha instance");
	const auto colour=Capture(root,target); const auto reference=Reference({&primitive,1}); SavePpm(output/"raw-alpha-actual.ppm",colour); SavePpm(output/"raw-alpha-reference.ppm",reference.rgba);
	World3DOgreSemanticPass semantic(root,scene,camera,workspace,meshes); const auto ids=semantic.Render({&primitive,1},GoldenSide,GoldenSide); Require(bool(ids),"raw alpha semantic capture");
	const size_t centre=256*GoldenSide+256; Require(colour[centre*4]==0 && !reference.keys[centre],"raw alpha native centroid must discard");
	size_t mismatches=0; int error=0;
	for (size_t i=0;i<GoldenSide*GoldenSide;++i) {
		const auto &rgba=ids.Value().rgba; const auto decoded=ids.Value().table.Decode({rgba[i*4],rgba[i*4+1],rgba[i*4+2]});
		if (decoded!=reference.keys[i] || (!decoded && (rgba[i*4] || rgba[i*4+1] || rgba[i*4+2]))) ++mismatches;
		for (size_t c=0;c<3;++c) error=std::max(error,std::abs(int(colour[i*4+c])-int(reference.rgba[i*4+c])));
	}
	std::cout<<"raw_alpha_id_mismatches="<<mismatches<<" raw_alpha_rgb_error="<<error<<"\n";
	Require(mismatches==0 && error<=8,"raw alpha interpolation coverage differs"); Require(Capture(root,target)==colour,"raw alpha capture state restoration");
	Require(bool(instances.Destroy(handle.Value())) && bool(materials.DestroyNativeMaterial(material.Value())) && bool(meshes.DestroyNativeMesh(mesh.Value())),"raw alpha teardown");
	Require(meshes.LiveCount()==0 && materials.LiveCount()==0,"raw alpha baseline");
	std::cout<<"PASS raw_alpha_centroid_absent=1 exact_pixel_coverage=1 baseline_restored=1\n";
}
void DynamicCullingBounds(Ogre::Root &root,Ogre::SceneManager &scene,Ogre::TextureGpu *target,World3DOgreMeshResources &meshes,World3DOgreMaterialResources &materials,World3DOgreObjectResources &objects,const std::filesystem::path &output)
{
	auto old_geometry=Quad(); for (auto &p:old_geometry.positions) p.x+=10; old_geometry.bounds.min.x+=10; old_geometry.bounds.max.x+=10; old_geometry.company_mask.assign(4,1);
	const auto mesh=meshes.CreateNativeMesh(old_geometry,true); const auto fixed_mesh=meshes.CreateNativeMesh(Quad(),false); Require(bool(mesh) && bool(fixed_mesh),"dynamic bounds meshes");
	MaterialDescriptor white; white.mode=MaterialMode::Emissive; white.double_sided=true; auto blue=white; blue.base_colour={0,0,1,1};
	const auto material=materials.CreateNativeMaterial(white); const auto blue_material=materials.CreateNativeMaterial(blue); Require(bool(material) && bool(blue_material),"dynamic bounds materials");
	ObjectDescriptor object; object.mesh=MeshHandle::FromValue(mesh.Value()); object.material=MaterialHandle::FromValue(material.Value()); object.key={RenderObjectCategory::Object,923,1}; object.transform.translation={-1,1,0};
	const auto ordinary=objects.CreateNativeObject(mesh.Value(),material.Value(),object); Require(bool(ordinary),"dynamic bounds ordinary");
	object.key.authoritative_id=924; object.mesh=MeshHandle::FromValue(fixed_mesh.Value()); object.material=MaterialHandle::FromValue(blue_material.Value()); object.transform.translation={2,2,0};
	const auto unrelated=objects.CreateNativeObject(fixed_mesh.Value(),blue_material.Value(),object); Require(bool(unrelated),"dynamic bounds unrelated");
	InstanceDescriptor instance; instance.object_id={RenderObjectCategory::Object,925,1}; instance.transform={0,-2,0,1,2,0,0,-1,0,0,1,0}; instance.company_colour={0,1,0,1};
	InstanceBatchKey key; key.mesh=MeshHandle::FromValue(mesh.Value()); key.material=MaterialHandle::FromValue(material.Value()); const auto batch=BuildInstanceBatch(key,{&instance,1}); Require(bool(batch),"dynamic bounds CPU batch");
	auto &hlms=*static_cast<World3DOgreInstancedHlms *>(root.getHlmsManager()->getHlms(Ogre::HLMS_PBS)); World3DOgreInstanceResources instances(root,scene,hlms,meshes,materials);
	const auto handle=instances.Create(mesh.Value(),material.Value(),*batch); Require(bool(handle),"dynamic bounds instance");
	const auto items=[&] { std::vector<Ogre::MovableObject *> result; auto iterator=scene.getMovableObjectIterator("Item"); while (iterator.hasMoreElements()) result.push_back(iterator.getNext()); return result; };
	const auto original_items=items(); const auto before=Capture(root,target);
	const auto counts=[](const std::vector<uint8_t> &pixels) { std::array<size_t,3> out{}; for (size_t i=0;i<pixels.size();i+=4) { if (pixels[i]>200 && pixels[i+1]>200 && pixels[i+2]>200) ++out[0]; if (pixels[i]<8 && pixels[i+1]>200 && pixels[i+2]<8) ++out[1]; if (pixels[i]<8 && pixels[i+1]<8 && pixels[i+2]>200) ++out[2]; } return out; };
	const auto initial=counts(before); Require(initial[0]==0 && initial[1]==0 && initial[2]>=10,"old bounds fixture not outside frustum");
	auto next=Quad(); next.company_mask.assign(4,1); Require(bool(meshes.UpdateNativeMesh(mesh.Value(),next)),"dynamic mesh update");
	const auto after=Capture(root,target); SavePpm(output/"dynamic-bounds-before.ppm",before); SavePpm(output/"dynamic-bounds-after.ppm",after); const auto visible=counts(after);
	std::cout<<"dynamic_bounds_ordinary_pixels="<<visible[0]<<" instance_pixels="<<visible[1]<<" unchanged_blue_pixels="<<visible[2]<<"\n";
	Require(items()==original_items && objects.LiveCount()==2 && instances.LiveCount()==1,"dynamic bounds recreated bindings");
	for (size_t y=0;y<200;++y) for (size_t x=330;x<512;++x) for (size_t c=0;c<4;++c) Require(before[(y*512+x)*4+c]==after[(y*512+x)*4+c],"dynamic update altered unrelated object");
	auto overflow=next; overflow.bounds.min.x=-std::numeric_limits<float>::max(); overflow.bounds.max.x=std::numeric_limits<float>::max();
	const auto rejected=meshes.UpdateNativeMesh(mesh.Value(),overflow); const auto info=meshes.NativeMeshInfo(mesh.Value()); Require(bool(info),"dynamic bounds info");
	Require(visible[0]>=10 && visible[1]>=10 && visible[2]==initial[2],"bound Items remain culled after dynamic update");
	Require(!rejected && info.Value().bounds.max.x==next.bounds.max.x && Capture(root,target)==after,"dynamic bounds overflow changed GPU state");
	Require(bool(instances.Destroy(handle.Value())),"dynamic bounds instance teardown");
	ObjectDescriptor scaled; scaled.mesh=MeshHandle::FromValue(mesh.Value()); scaled.material=MaterialHandle::FromValue(material.Value()); scaled.key={RenderObjectCategory::Object,923,1}; scaled.transform.translation={-1,1,0}; scaled.transform.scale={2,2,1};
	Require(bool(objects.UpdateNativeObject(ordinary.Value(),scaled)),"dynamic bounds changed ordinary transform"); const auto scaled_colour=Capture(root,target);
	Require(!meshes.UpdateNativeMesh(mesh.Value(),overflow) && Capture(root,target)==scaled_colour,"ordinary parent transform overflow changed GPU state");
	Require(bool(objects.DestroyNativeObject(ordinary.Value())) && bool(objects.DestroyNativeObject(unrelated.Value())),"dynamic bounds object teardown");
	Require(bool(meshes.UpdateNativeMesh(mesh.Value(),next)),"dynamic bounds unregister left dangling Item");
	Require(bool(materials.DestroyNativeMaterial(material.Value())) && bool(materials.DestroyNativeMaterial(blue_material.Value())) && bool(meshes.DestroyNativeMesh(mesh.Value())) && bool(meshes.DestroyNativeMesh(fixed_mesh.Value())),"dynamic bounds asset teardown");
	Require(meshes.LiveCount()==0 && materials.LiveCount()==0 && objects.LiveCount()==0,"dynamic bounds baseline");
	std::cout<<"PASS dynamic_bounds_existing_items=1 ordinary_and_affine_instance=1 overflow_atomic=1 unregister_safe=1 baseline_restored=1\n";
}
void TerrainUvCoverage(Ogre::Root &root,Ogre::SceneManager &scene,Ogre::Camera &camera,Ogre::TextureGpu *target,World3DOgreMeshResources &meshes,const std::filesystem::path &output)
{
	using namespace World3D::Landscape;
	camera.setOrthoWindow(8,8); camera.setPosition(0,0,8); camera.lookAt(0,0,0);
	for (bool wall:{false,true}) {
		std::vector<MeshDescriptor> parts; MeshDescriptor combined;
		for (int part=0;part<2;++part) {
			const float start=15+part; TerrainMesh source; source.vertices.resize(4); source.indices={0,2,1,0,3,2};
			const std::array<Vec3,4> positions=wall?std::array<Vec3,4>{{{0,0,start},{0,0,start+1},{0,1,start+1},{0,1,start}}}:std::array<Vec3,4>{{{start,0,0},{start+1,0,0},{start+1,0,1},{start,0,1}}};
			for (size_t i=0;i<4;++i) { source.vertices[i].position=positions[i]; source.vertices[i].normal=*PackTerrainNormal(wall?Vec3{1,0,0}:Vec3{0,1,0}); }
			const auto uv=TerrainUV(source); Require(bool(uv),"terrain UV preparation"); auto descriptor=TerrainDescriptor(*uv); Require(bool(descriptor),"terrain UV descriptor");
			for (auto &p:descriptor->positions) p=wall?Vec3{p.z-16,p.y-.5f,0}:Vec3{p.x-16,p.z-.5f,0}; descriptor->normals.assign(4,{0,0,1}); descriptor->bounds={{start-16,-.5f,0},{start+1-16,.5f,0}};
			const auto offset=uint32_t(combined.positions.size()); for (auto index:descriptor->indices) combined.indices.push_back(offset+index);
			combined.positions.insert(combined.positions.end(),descriptor->positions.begin(),descriptor->positions.end()); combined.normals.insert(combined.normals.end(),descriptor->normals.begin(),descriptor->normals.end()); combined.uv0.insert(combined.uv0.end(),descriptor->uv0.begin(),descriptor->uv0.end()); combined.colours.insert(combined.colours.end(),descriptor->colours.begin(),descriptor->colours.end()); combined.company_mask.insert(combined.company_mask.end(),descriptor->company_mask.begin(),descriptor->company_mask.end()); parts.push_back(std::move(*descriptor));
		}
		combined.bounds={{-1,-.5f,0},{1,.5f,0}};
		auto *textures=root.getRenderSystem()->getTextureGpuManager(); const std::string name=wall?"W09-013 wall":"W09-013 ground";
		auto *texture=textures->createTexture(name,Ogre::GpuPageOutStrategy::Discard,Ogre::TextureFlags::ManualTexture,Ogre::TextureTypes::Type2D); texture->setResolution(2,2); texture->setPixelFormat(Ogre::PFG_RGBA8_UNORM); texture->_transitionTo(Ogre::GpuResidency::Resident,static_cast<Ogre::uint8 *>(nullptr)); texture->_setNextResidencyStatus(Ogre::GpuResidency::Resident);
		std::array<uint8_t,16> pixels{255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255}; Ogre::Image2 image; image.loadDynamicImage(pixels.data(),2,2,1,Ogre::TextureTypes::Type2D,Ogre::PFG_RGBA8_UNORM,false); image.uploadTo(texture,0,0);
		auto *hlms=static_cast<Ogre::HlmsUnlit *>(root.getHlmsManager()->getHlms(Ogre::HLMS_UNLIT)); const auto baseline=hlms->getDatablockMap().size(); Ogre::HlmsMacroblock macro; macro.mCullMode=Ogre::CULL_NONE; auto *block=hlms->createDatablock(name,name,macro,Ogre::HlmsBlendblock(),{}); auto *unlit=static_cast<Ogre::HlmsUnlitDatablock *>(block); unlit->setUseColour(true); unlit->setColour(Ogre::ColourValue::White); Ogre::HlmsSamplerblock sampler; sampler.mMinFilter=sampler.mMagFilter=Ogre::FO_POINT; sampler.mMipFilter=Ogre::FO_NONE; sampler.mU=sampler.mV=Ogre::TAM_WRAP; unlit->setTexture(0,texture,&sampler);
		auto *node=scene.getRootSceneNode(Ogre::SCENE_DYNAMIC)->createChildSceneNode();
		const auto draw=[&](std::span<const MeshDescriptor> input) {
			std::vector<uint64_t> tokens; std::vector<Ogre::Item *> items;
			for (const auto &mesh:input) { const auto token=meshes.CreateNativeMesh(mesh,false); Require(bool(token),"UV native mesh"); tokens.push_back(token.Value()); auto *item=scene.createItem(meshes.FindNativeMesh(token.Value()),Ogre::SCENE_DYNAMIC); item->setDatablock(block); item->setCastShadows(false); item->setRenderQueueGroup(10); node->attachObject(item); items.push_back(item); }
			const auto captured=Capture(root,target); auto *vao=root.getRenderSystem()->getVaoManager(); vao->waitForSpecificFrameToFinish(vao->getFrameCount()); for (auto *item:items) scene.destroyItem(item); for (auto token:tokens) Require(bool(meshes.DestroyNativeMesh(token)),"UV mesh teardown"); return captured;
		};
		const auto separate=draw(parts),joined=draw({&combined,1}); size_t mismatches=0;
		for (size_t i=0;i<separate.size();i+=4) for (size_t c=0;c<3;++c) mismatches+=separate[i+c]!=joined[i+c];
		SavePpm(output/(wall?"uv-wall-chunks.ppm":"uv-ground-chunks.ppm"),separate); SavePpm(output/(wall?"uv-wall-monolithic.ppm":"uv-ground-monolithic.ppm"),joined);
		size_t samples=0; for (int y:wall?std::array<int,2>{244,252}:std::array<int,2>{240,272}) for (int x:{208,240,272,304}) { const double u=16+(x+.5-256)/64.0,v=(.5+(256-y-.5)/64.0)*(wall?4:1); const size_t texel=(size_t(std::floor(v*2))%2)*2+size_t(std::floor(u*2))%2; const size_t pixel=(size_t(y)*GoldenSide+x)*4; for (size_t c=0;c<3;++c) Require(separate[pixel+c]==pixels[texel*4+c],"UV independent sample colour"); ++samples; }
		Require(mismatches==0,"terrain UV chunk seam"); scene.destroySceneNode(node); hlms->destroyDatablock(block->getName()); textures->destroyTexture(texture); Require(meshes.LiveCount()==0 && hlms->getDatablockMap().size()==baseline,"UV baseline resources");
		std::cout<<"PASS terrain_uv_region="<<(wall?"wall":"ground")<<" rgb_channel_mismatches="<<mismatches<<" independent_samples="<<samples<<" baseline_restored=1\n";
	}
}
}
namespace {
void TerrainIdCoverage(Ogre::Root &root,Ogre::SceneManager &scene,Ogre::Camera &camera,Ogre::CompositorWorkspace &workspace,Ogre::TextureGpu *target,World3DOgreMeshResources &meshes,World3DOgreMaterialResources &materials,World3DOgreObjectResources &objects,const std::filesystem::path &output)
{
	constexpr uint64_t generation=0xfedcba9876543210ULL;
	std::vector<Snapshot::TerrainRecord> tiles;
	for (uint32_t y=0;y<2;++y) for (uint32_t x=0;x<2;++x) { Snapshot::TerrainRecord tile; tile.key={RenderObjectCategory::Tile,y*2+x,generation}; tile.x=x; tile.y=y; tile.tile_class=Snapshot::TileClass::Clear; tiles.push_back(tile); }
	const auto geometry=Landscape::BuildTerrainProxy(tiles,{0,0},2,2); Require(bool(geometry) && geometry->vertices.size()==9 && geometry->faces.size()==8,"terrain ID shared grid");
	const auto descriptor=Landscape::TerrainDescriptor(*geometry); Require(bool(descriptor),"terrain ID descriptor"); MaterialDescriptor material; material.mode=MaterialMode::Emissive; material.base_colour={.2f,.7f,.3f,1}; material.double_sided=true;
	auto primitives=Landscape::TerrainSemantics(*geometry,*descriptor,material); Require(bool(primitives) && primitives->size()==4,"terrain ID primitives");
	const auto mesh=meshes.CreateNativeMesh(*descriptor,false); const auto mat=materials.CreateNativeMaterial(material); Require(bool(mesh) && bool(mat),"terrain ID assets");
	ObjectDescriptor object; object.key=tiles[0].key; object.mesh=MeshHandle::FromValue(mesh.Value()); object.material=MaterialHandle::FromValue(mat.Value()); object.layer=RenderLayer::Terrain; object.transform.translation={-1,1,0}; object.transform.rotation={float(std::sqrt(.5)),0,0,float(std::sqrt(.5))};
	const auto token=objects.CreateNativeObject(mesh.Value(),mat.Value(),object); Require(bool(token),"terrain ID colour object");
	for (auto &p:*primitives) p.instance.transform={1,0,0,-1,0,0,-1,1,0,1,0,0};
	const auto colour=Capture(root,target); World3DOgreSemanticPass semantic(root,scene,camera,workspace,meshes); const auto ids=semantic.Render(*primitives,GoldenSide,GoldenSide); Require(bool(ids),"terrain ID capture");
	Require(Capture(root,target)==colour,"terrain ID colour restoration"); SavePpm(output/"terrain-ids.ppm",ids.Value().rgba); SavePpm(output/"terrain-colour.ppm",colour);
	size_t covered=0,mismatches=0; std::map<SemanticKey,size_t> seen;
	for (uint32_t y=0;y<GoldenSide;++y) for (uint32_t x=0;x<GoldenSide;++x) {
		const size_t index=(size_t(y)*GoldenSide+x)*4; const std::array<uint8_t,3> rgb{ids.Value().rgba[index],ids.Value().rgba[index+1],ids.Value().rgba[index+2]}; const auto decoded=ids.Value().table.Decode(rgb);
		if (x>=192 && x<320 && y>=192 && y<320) { ++covered; const SemanticKey expected{{RenderObjectCategory::Tile,uint32_t(x>=256)+2*uint32_t(y>=256),generation},RenderLayer::Terrain}; if (!decoded || *decoded!=expected) ++mismatches; if (decoded) ++seen[*decoded]; }
		else if (decoded || rgb!=std::array<uint8_t,3>{}) ++mismatches;
	}
	Require(covered==16384 && seen.size()==4 && mismatches==0,"terrain ID independent pixel oracle");
	Require(bool(objects.DestroyNativeObject(token.Value())) && bool(materials.DestroyNativeMaterial(mat.Value())) && bool(meshes.DestroyNativeMesh(mesh.Value())),"terrain ID teardown"); Require(meshes.LiveCount()==0 && materials.LiveCount()==0 && objects.LiveCount()==0,"terrain ID baselines");
	std::cout<<"PASS terrain_id_pixels="<<covered<<" full_keys="<<seen.size()<<" mismatches="<<mismatches<<" colour_restored=1 baselines=0\n";
}
}
namespace {
void HoverTintGolden(Ogre::Root &root,Ogre::SceneManager &scene,Ogre::Camera &camera,Ogre::CompositorWorkspace &workspace,Ogre::TextureGpu *target,World3DOgreMeshResources &meshes,World3DOgreMaterialResources &materials,World3DOgreObjectResources &objects,const std::filesystem::path &output)
{
	using namespace World3D::Picking;
	const RenderObjectKey selected{RenderObjectCategory::Object,7,0xfedcba9876543210ULL};
	const PickResult hit{selected,PickLayer::Structure,2,{0,0,0},{0,0,1},{0,0},0};
	const auto tint=BuildHoverHighlight(hit),invalid=BuildHoverHighlight(hit,true,false);Require(bool(tint) && bool(invalid),"hover descriptors absent");
	const auto geometry=std::make_shared<const MeshDescriptor>(Quad());const auto mesh=meshes.CreateNativeMesh(*geometry,false);Require(bool(mesh),"hover mesh");
	std::array<SemanticPrimitive,3> primitives;
	const std::array keys{selected,RenderObjectKey{selected.category,selected.authoritative_id,selected.generation+1},RenderObjectKey{RenderObjectCategory::Object,99,9}};
	const std::array positions{Vec3{-.4f,0,0},Vec3{1,0,0},Vec3{0,0,.5f}};
	for(size_t i=0;i<primitives.size();++i) {auto &p=primitives[i];p.mesh=geometry;p.instance.object_id=keys[i];p.material.mode=MaterialMode::Emissive;p.material.double_sided=true;p.material.cast_shadows=p.material.receive_shadows=false;p.material.base_colour=i==2?std::array{.05f,.1f,.25f,1.f}:std::array{.2f,.2f,.2f,1.f};p.instance.transform[3]=positions[i].x;p.instance.transform[11]=positions[i].z;}
	const auto draw=[&](const std::optional<HoverRenderItem> &effect) {
		std::vector<uint64_t> actors,mats;
		for(size_t i=0;i<primitives.size();++i) {
			const auto &p=primitives[i];auto material=p.material;if(effect)if(const auto changed=ApplyHoverTint(*effect,p.instance.object_id,material))material=*changed;
			const auto mat=materials.CreateNativeMaterial(material);Require(bool(mat),"hover material");mats.push_back(mat.Value());
			ObjectDescriptor d;d.mesh=MeshHandle::FromValue(mesh.Value());d.material=MaterialHandle::FromValue(mat.Value());d.key=p.instance.object_id;d.layer=p.layer;d.transform.translation=positions[i];
			const auto actor=objects.CreateNativeObject(mesh.Value(),mat.Value(),d);Require(bool(actor),"hover original draw replacement");actors.push_back(actor.Value());
		}
		Require(objects.LiveCount()==3,"hover duplicated geometry");const auto pixels=Capture(root,target);
		for(auto token:actors)Require(bool(objects.DestroyNativeObject(token)),"hover actor teardown");for(auto token:mats)Require(bool(materials.DestroyNativeMaterial(token)),"hover material teardown");return pixels;
	};
	for(float distance:{8.f,32.f}) {
		camera.setProjectionType(Ogre::PT_PERSPECTIVE);camera.setFOVy(Ogre::Degree(60));camera.setAspectRatio(1);camera.setPosition(0,0,distance);camera.lookAt(0,0,0);
		const auto baseline=draw({}),coloured=draw(tint),red=draw(invalid);Require(draw(tint)==coloured,"hover repeated capture changed");Require(draw(BuildHoverHighlight(hit,false))==baseline,"hover off differs from baseline");
		World3DOgreSemanticPass semantic(root,scene,camera,workspace,meshes);const auto ids=semantic.Render(primitives,GoldenSide,GoldenSide);Require(bool(ids),"hover semantic oracle");
		auto tinted=primitives;for(auto &p:tinted)if(const auto material=ApplyHoverTint(*tint,p.instance.object_id,p.material))p.material=*material;const auto after=semantic.Render(tinted,GoldenSide,GoldenSide);Require(bool(after) && after.Value().rgba==ids.Value().rgba,"hover changed semantic coverage");
		size_t selected_pixels=0,changed_pixels=0,bad_pixels=0;int maximum_error=0;
		for(size_t i=0;i<GoldenSide*GoldenSide;++i) {
			const auto key=ids.Value().table.Decode({ids.Value().rgba[i*4],ids.Value().rgba[i*4+1],ids.Value().rgba[i*4+2]});const bool expected=key && key->object==selected;bool changed=false;
			for(size_t c=0;c<3;++c) {changed|=baseline[i*4+c]!=coloured[i*4+c];if(!expected && (baseline[i*4+c]!=coloured[i*4+c] || baseline[i*4+c]!=red[i*4+c]))++bad_pixels;
				if(expected) {const std::array<int,3> wanted{122,100,51},wanted_red{122,42,42};maximum_error=std::max({maximum_error,std::abs(int(coloured[i*4+c])-wanted[c]),std::abs(int(red[i*4+c])-wanted_red[c])});}}
			selected_pixels+=expected;changed_pixels+=changed;
		}
		const std::string name=distance==8?"hover-near":"hover-far";SavePpm(output/(name+"-base.ppm"),baseline);SavePpm(output/(name+"-tint.ppm"),coloured);SavePpm(output/(name+"-invalid.ppm"),red);SavePpm(output/(name+"-ids.ppm"),ids.Value().rgba);
		std::cout<<"hover_tint distance="<<distance<<" selected_pixels="<<selected_pixels<<" changed_pixels="<<changed_pixels<<" outside_changes="<<bad_pixels<<" rgb_error="<<maximum_error<<"\n";
		Require(selected_pixels>=16 && changed_pixels==selected_pixels && bad_pixels==0 && maximum_error<=1,"hover near/far full-key pixel oracle");Require(meshes.LiveCount()==1 && materials.LiveCount()==0 && objects.LiveCount()==0,"hover capture resources leaked");
	}
	Require(bool(meshes.DestroyNativeMesh(mesh.Value())),"hover mesh teardown");Require(meshes.LiveCount()==0 && materials.LiveCount()==0 && objects.LiveCount()==0,"hover baselines");camera.setProjectionType(Ogre::PT_ORTHOGRAPHIC);camera.setOrthoWindow(8,8);camera.setPosition(0,0,8);camera.lookAt(0,0,0);
	std::cout<<"PASS hover_tint near_far=2 selected_full_key_only=1 no_duplicate_geometry=1 off_restored=1 baselines=0\n";
}
void TerrainMultichunkGolden(Ogre::Root &root,Ogre::SceneManager &scene,Ogre::Camera &camera,Ogre::CompositorWorkspace &source_workspace,World3DOgreMeshResources &meshes,World3DOgreMaterialResources &materials,World3DOgreObjectResources &objects,const std::filesystem::path &output,bool benchmark=false)
{
	using nlohmann::json; std::ifstream fixture(output/"fixture.json"); Require(bool(fixture),"W09-019 fixture missing; run explicit hidden CPU exporter"); json data; fixture>>data;
	Require(data.at("schema")==1 && data.at("map_side")==48 && data.at("capture_side")==512 && data.at("chunks").size()==9 && data.at("slope_count")==19 && data.at("foundation_count").get<size_t>()>0,"terrain fixture contract"); const auto generation=data.at("generation").get<uint64_t>(); Require(generation==0xfedcba9876543210ULL,"terrain fixture full generation");
	source_workspace.setEnabled(false); auto *textures=root.getRenderSystem()->getTextureGpuManager(); auto *target=textures->createTexture("W09-019 colour",Ogre::GpuPageOutStrategy::Discard,Ogre::TextureFlags::RenderToTexture,Ogre::TextureTypes::Type2D); target->setResolution(GoldenSide,GoldenSide); target->setPixelFormat(Ogre::PFG_RGBA8_UNORM); target->_setDepthBufferDefaults(8,true,Ogre::PFG_D32_FLOAT); target->scheduleTransitionTo(Ogre::GpuResidency::Resident);
	auto *compositor=root.getCompositorManager2(); compositor->createBasicWorkspaceDef("W09-019 colour",Ogre::ColourValue(0,0,0,1),Ogre::IdString()); auto *workspace=compositor->addWorkspace(&scene,target,&camera,"W09-019 colour",true);
	Ogre::TextureGpu *depth=nullptr; for (auto *node:workspace->getNodeSequence()) for (auto *pass:node->_getPasses()) { auto *render=pass->getRenderPassDesc(); if (render && render->mDepth.texture) { render->mDepth.storeAction=Ogre::StoreAction::Store; render->entriesModified(Ogre::RenderPassDescriptor::Depth); depth=render->mDepth.texture; } }
	Require(depth && depth->getPixelFormat()==Ogre::PFG_D32_FLOAT,"actual D32 attachment unavailable");
	MaterialDescriptor material; material.mode=MaterialMode::Emissive; material.double_sided=true; const auto mat=materials.CreateNativeMaterial(material); Require(bool(mat),"terrain golden material"); std::vector<uint64_t> mesh_tokens,object_tokens; std::vector<SemanticPrimitive> primitives; std::vector<MeshDescriptor> benchmark_meshes;
	const auto point=[](const json &v) { return Vec3{v.at(0).get<float>(),v.at(1).get<float>(),v.at(2).get<float>()}; };
	for (const auto &chunk:data.at("chunks")) {
		MeshDescriptor descriptor; Landscape::TerrainMesh geometry;
		for (const auto &v:chunk.at("vertices")) { const auto p=point(v.at(0)); if (descriptor.positions.empty()) descriptor.bounds={p,p}; else { descriptor.bounds.min={std::min(descriptor.bounds.min.x,p.x),std::min(descriptor.bounds.min.y,p.y),std::min(descriptor.bounds.min.z,p.z)}; descriptor.bounds.max={std::max(descriptor.bounds.max.x,p.x),std::max(descriptor.bounds.max.y,p.y),std::max(descriptor.bounds.max.z,p.z)}; } descriptor.positions.push_back(p); descriptor.normals.push_back(point(v.at(1))); descriptor.uv0.push_back(v.at(2).get<std::array<float,2>>()); descriptor.colours.push_back(v.at(3).get<std::array<float,4>>()); descriptor.company_mask.push_back(0); Landscape::TerrainVertex vertex; vertex.position=p; geometry.vertices.push_back(vertex); }
		descriptor.indices=chunk.at("indices").get<std::vector<uint32_t>>(); geometry.indices=descriptor.indices;
		if (benchmark) benchmark_meshes.push_back(descriptor);
		for (const auto &f:chunk.at("faces")) geometry.faces.push_back({{RenderObjectCategory::Tile,f.at(0).get<uint32_t>(),generation},f.at(1).get<uint32_t>(),f.at(2).get<uint32_t>(),f.at(3).get<bool>()});
		const auto semantic=Landscape::TerrainSemantics(geometry,descriptor,material); Require(bool(semantic),"imported terrain semantic pairing"); primitives.insert(primitives.end(),semantic->begin(),semantic->end()); const auto token=meshes.CreateNativeMesh(descriptor,false); Require(bool(token),"terrain golden mesh"); mesh_tokens.push_back(token.Value());
		ObjectDescriptor object; object.key={RenderObjectCategory::Tile,chunk.at("key").at(1).get<uint32_t>()*16*48+chunk.at("key").at(0).get<uint32_t>()*16,generation}; object.mesh=MeshHandle::FromValue(token.Value()); object.material=MaterialHandle::FromValue(mat.Value()); object.layer=RenderLayer::Terrain; object.transform.translation={-4,4,0}; object.transform.rotation={float(std::sqrt(.5)),0,0,float(std::sqrt(.5))}; object.transform.scale={1.f/6,1,1.f/6}; const auto placed=objects.CreateNativeObject(token.Value(),mat.Value(),object); Require(bool(placed),"terrain golden object"); object_tokens.push_back(placed.Value());
	}
	Require(primitives.size()==2209,"terrain golden source tile count"); for (auto &p:primitives) p.instance.transform={1.f/6,0,0,-4,0,0,-1.f/6,4,0,1,0,0};
	const auto colour=Capture(root,target); Ogre::Image2 depth_image; depth_image.convertFromTexture(depth,0,0); const auto box=depth_image.getData(0); Require(box.width==GoldenSide && box.height==GoldenSide && box.bytesPerPixel==4,"terrain depth readback layout"); std::vector<float> gpu_depth(GoldenSide*GoldenSide); for (size_t y=0;y<GoldenSide;++y) std::memcpy(gpu_depth.data()+y*GoldenSide,box.at(0,y,0),GoldenSide*sizeof(float));
	World3DOgreSemanticPass semantic(root,scene,camera,*workspace,meshes); const auto ids=semantic.Render(primitives,GoldenSide,GoldenSide); Require(bool(ids),"terrain multichunk ID capture"); Require(Capture(root,target)==colour,"terrain multichunk colour restoration");
	const bool reverse=root.getRenderSystem()->isReverseDepth(); size_t mismatches=0,covered=0,depth_bad=0; int rgb_error=0; double max_depth_error=0; std::vector<uint8_t> reference(GoldenSide*GoldenSide*4,0); const auto heights=data.at("height_reference").get<std::vector<double>>(); Require(heights.size()==gpu_depth.size(),"terrain height reference size");
	for (uint32_t py=0;py<GoldenSide;++py) for (uint32_t px=0;px<GoldenSide;++px) {
		const uint32_t x=uint32_t((px+.5)*48/512),y=uint32_t((py+.5)*48/512); const size_t pixel=size_t(py)*GoldenSide+px,index=pixel*4; const auto decoded=ids.Value().table.Decode({ids.Value().rgba[index],ids.Value().rgba[index+1],ids.Value().rgba[index+2]}); const bool inside=x<47 && y<47;
		if (inside) { ++covered; const SemanticKey expected{{RenderObjectCategory::Tile,y*48+x,generation},RenderLayer::Terrain}; if (!decoded || *decoded!=expected) ++mismatches; } else if (decoded || ids.Value().rgba[index] || ids.Value().rgba[index+1] || ids.Value().rgba[index+2]) ++mismatches;
		const std::array<double,3> expected_colour=!inside?std::array<double,3>{}:x<16?std::array<double,3>{.28,.55,.16}:x<32?std::array<double,3>{.82,.88,.9}:std::array<double,3>{.7,.53,.28}; for (size_t c=0;c<3;++c) { reference[index+c]=uint8_t(std::lround(expected_colour[c]*255)); rgb_error=std::max(rgb_error,std::abs(int(reference[index+c])-int(colour[index+c]))); } reference[index+3]=255;
		const double expected_depth=inside?(reverse?(100-8+heights[pixel])/99.9:(8-heights[pixel]-.1)/99.9):(reverse?0:1); const double error=std::abs(gpu_depth[pixel]-expected_depth); max_depth_error=std::max(max_depth_error,error); if (!std::isfinite(gpu_depth[pixel]) || error>(inside?(1.0/32)/99.9+2e-6:2e-6)) ++depth_bad;
	}
	SavePpm(output/"terrain-multichunk-colour.ppm",colour); SavePpm(output/"terrain-multichunk-reference.ppm",reference); SavePpm(output/"terrain-multichunk-ids.ppm",ids.Value().rgba); std::ofstream depth_file(output/"terrain-depth.f32",std::ios::binary); depth_file.write(reinterpret_cast<const char *>(gpu_depth.data()),gpu_depth.size()*sizeof(float)); depth_file.close(); Require(bool(depth_file),"terrain GPU depth file");
	std::cout<<"terrain_multichunk chunks=9 covered="<<covered<<" keys="<<ids.Value().table.Keys().size()<<" id_mismatches="<<mismatches<<" rgb_max="<<rgb_error<<" depth_bad="<<depth_bad<<" depth_max="<<max_depth_error<<" reverse="<<reverse<<"\n";
	Require(covered==251001 && ids.Value().table.Keys().size()==2209 && mismatches==0 && rgb_error<=1 && depth_bad==0,"terrain multichunk independent golden oracle");
	for (auto token:object_tokens) Require(bool(objects.DestroyNativeObject(token)),"terrain golden object teardown"); for (auto token:mesh_tokens) Require(bool(meshes.DestroyNativeMesh(token)),"terrain golden mesh teardown");
	if (benchmark) {
		using BenchClock=std::chrono::steady_clock; const auto elapsed=[](BenchClock::time_point start)->uint64_t { return std::chrono::duration_cast<std::chrono::nanoseconds>(BenchClock::now()-start).count(); }; std::vector<uint64_t> submit,frame_wait,bytes,vertices;
		for (uint32_t run=0;run<5;++run) for (size_t chunk=0;chunk<benchmark_meshes.size();++chunk) {
			const auto &descriptor=benchmark_meshes[chunk]; const auto start=BenchClock::now(); const auto token=meshes.CreateNativeMesh(descriptor,false); submit.push_back(elapsed(start)); Require(bool(token),"benchmark native upload"); bytes.push_back(descriptor.positions.size()*56+descriptor.indices.size()*4); vertices.push_back(descriptor.positions.size());
			ObjectDescriptor object; object.key={RenderObjectCategory::Tile,uint32_t(chunk),generation}; object.mesh=MeshHandle::FromValue(token.Value()); object.material=MaterialHandle::FromValue(mat.Value()); object.layer=RenderLayer::Terrain; object.transform.translation={-4,4,0}; object.transform.rotation={float(std::sqrt(.5)),0,0,float(std::sqrt(.5))}; object.transform.scale={1.f/6,1,1.f/6}; const auto placed=objects.CreateNativeObject(token.Value(),mat.Value(),object); Require(bool(placed),"benchmark native object");
			const auto render=BenchClock::now(); Require(root.renderOneFrame(),"benchmark submitted frame"); auto *vao=root.getRenderSystem()->getVaoManager(); vao->waitForSpecificFrameToFinish(vao->getFrameCount()); frame_wait.push_back(elapsed(render)); Require(bool(objects.DestroyNativeObject(placed.Value())) && bool(meshes.DestroyNativeMesh(token.Value())),"benchmark native teardown");
		}
		Require(bool(materials.DestroyNativeMaterial(mat.Value())),"benchmark material teardown"); Require(meshes.LiveCount()==0 && materials.LiveCount()==0 && objects.LiveCount()==0,"benchmark resource baselines before report");
		const auto distribution=[](std::vector<uint64_t> values) { std::sort(values.begin(),values.end()); return json{{"count",values.size()},{"median",values[(values.size()-1)/2]},{"p95",values[size_t(std::ceil(values.size()*.95))-1]},{"max",values.back()}}; };
		json report{{"schema",1},{"backend","physical Metal,API Validation enabled,512x512 warmed diagnostic scene"},{"native_upload_submit_cpu_ns",distribution(submit)},{"native_render_and_completion_wait_ns",distribution(frame_wait)},{"chunk_vertices",distribution(vertices)},{"packed_upload_bytes_upper_bound",distribution(bytes)},{"gpu_timestamp_ns",nullptr},{"gpu_resources_live_end",0}}; std::ofstream file(output/"native-benchmark.json"); file<<report.dump(2)<<'\n'; file.close(); Require(bool(file),"native benchmark report"); std::cout<<"PASS terrain_benchmark native_upload_samples="<<submit.size()<<" gpu_timestamp_unavailable=1\n";
	}
	if (!benchmark) Require(bool(materials.DestroyNativeMaterial(mat.Value())),"terrain golden material teardown"); Require(meshes.LiveCount()==0 && materials.LiveCount()==0 && objects.LiveCount()==0,"terrain golden baselines"); compositor->removeWorkspace(workspace); textures->destroyTexture(target); source_workspace.setEnabled(true); std::cout<<"PASS terrain_multichunk actual_D32_readback=1 colour_restored=1 baselines=0\n";
}
}
int main(int argc,char **argv)
{
	@autoreleasepool {
		try {
			Require(argc==4 || (argc==5 && (std::string(argv[4])=="--terrain" || std::string(argv[4])=="--terrain-benchmark")),"args: Metal plugin, media, output directory [--terrain|--terrain-benchmark]"); [NSApplication sharedApplication]; const std::filesystem::path output(argv[3]); NSWindow *context_window=nil;
			if (argc==5) Require(std::filesystem::is_regular_file(output/"fixture.json"),"W09-019 requires explicit exported fixture.json");
			{
			const auto cookie=Ogre::generateAbiCookie(); Ogre::Root root(&cookie,"","",(output/"golden-ogre.log").string()); root.loadPlugin(argv[1],false,nullptr);
			auto *renderer=root.getRenderSystemByName("Metal Rendering Subsystem"); Require(renderer,"Metal unavailable"); root.setRenderSystem(renderer); root.initialise(false);
			Ogre::NameValuePairList params; params["hidden"]="true"; params["gamma"]="No"; auto *context=root.createRenderWindow("W08-017 offscreen context",64,64,false,&params);
			const void *view=nullptr; context->getCustomAttribute("UIView",&view); context_window=[reinterpret_cast<NSView *>(const_cast<void *>(view)).window retain]; context_window.releasedWhenClosed=NO;
			Ogre::String path; Ogre::StringVector paths; Ogre::ArchiveVec libraries; auto &archives=Ogre::ArchiveManager::getSingleton();
			Ogre::HlmsUnlit::getDefaultPaths(path,paths); for (const auto &p:paths) libraries.push_back(archives.load((std::filesystem::path(argv[2])/p).string(),"FileSystem",true));
			root.getHlmsManager()->registerHlms(OGRE_NEW Ogre::HlmsUnlit(archives.load((std::filesystem::path(argv[2])/path).string(),"FileSystem",true),&libraries));
			libraries.clear(); Ogre::HlmsPbs::getDefaultPaths(path,paths); for (const auto &p:paths) libraries.push_back(archives.load((std::filesystem::path(argv[2])/p).string(),"FileSystem",true));
			root.getHlmsManager()->registerHlms(OGRE_NEW World3DOgreInstancedHlms(archives.load((std::filesystem::path(argv[2])/path).string(),"FileSystem",true),&libraries));
			auto *scene=root.createSceneManager(Ogre::ST_GENERIC,1,"W08-017"); auto *camera=scene->createCamera("W08-017 camera"); camera->setProjectionType(Ogre::PT_ORTHOGRAPHIC); camera->setOrthoWindow(8,8); camera->setPosition(0,0,8); camera->lookAt(0,0,0); camera->setNearClipDistance(.1f); camera->setFarClipDistance(100);
			scene->setAmbientLight(Ogre::ColourValue(1,1,1),Ogre::ColourValue(1,1,1),Ogre::Vector3::UNIT_Y);
			auto *textures=renderer->getTextureGpuManager(); auto *target=textures->createTexture("W08-017 colour",Ogre::GpuPageOutStrategy::Discard,Ogre::TextureFlags::RenderToTexture,Ogre::TextureTypes::Type2D); target->setResolution(GoldenSide,GoldenSide); target->setPixelFormat(Ogre::PFG_RGBA8_UNORM); target->scheduleTransitionTo(Ogre::GpuResidency::Resident);
			auto *compositor=root.getCompositorManager2(); compositor->createBasicWorkspaceDef("W08-017 colour",Ogre::ColourValue(0,0,0,1),Ogre::IdString()); auto *workspace=compositor->addWorkspace(scene,target,camera,"W08-017 colour",true);
			World3DOgreMeshResources meshes(root); World3DOgreMaterialResources materials(root); World3DOgreObjectResources objects(root,*scene,meshes,materials);
			SemanticSmoke(root,*scene,*camera,*workspace,target,meshes,materials,objects);
			GoldenScene(root,*scene,*camera,*workspace,target,meshes,materials,objects,output);
			RawAlphaCoverage(root,*scene,*camera,*workspace,target,meshes,materials,output);
			DynamicCullingBounds(root,*scene,target,meshes,materials,objects,output);
			TerrainUvCoverage(root,*scene,*camera,target,meshes,output);
			TerrainIdCoverage(root,*scene,*camera,*workspace,target,meshes,materials,objects,output);
			HoverTintGolden(root,*scene,*camera,*workspace,target,meshes,materials,objects,output);
			if (argc==5) TerrainMultichunkGolden(root,*scene,*camera,*workspace,meshes,materials,objects,output,std::string(argv[4])=="--terrain-benchmark");
			compositor->removeWorkspace(workspace); textures->destroyTexture(target); root.destroySceneManager(scene); root.shutdown();
			}
			[context_window close]; context_window.contentView=nil; [context_window release]; return 0;
		} catch (const std::exception &error) { std::cerr<<"FAIL "<<error.what()<<"\n"; return 1; }
	}
}
