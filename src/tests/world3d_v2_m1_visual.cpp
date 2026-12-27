/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../video/cocoa/world3d_visual_capture.h"
using namespace World3D;
using namespace World3D::Scene;

TEST_CASE("W38-002 capture requires an unchanged current presented bounded opt-in surface")
{
	CHECK(World3DVisualCaptureAdmitted(true,7,7,1,1600,1200,false));
	CHECK_FALSE(World3DVisualCaptureAdmitted(false,7,7,1,1600,1200,false));
	CHECK_FALSE(World3DVisualCaptureAdmitted(true,0,0,1,1600,1200,false));
	CHECK_FALSE(World3DVisualCaptureAdmitted(true,7,8,1,1600,1200,false));
	CHECK_FALSE(World3DVisualCaptureAdmitted(true,7,7,0,1600,1200,false));
	CHECK_FALSE(World3DVisualCaptureAdmitted(true,7,7,1,0,1200,false));
	CHECK_FALSE(World3DVisualCaptureAdmitted(true,7,7,1,UINT32_MAX,UINT32_MAX,false));
	CHECK_FALSE(World3DVisualCaptureAdmitted(true,7,7,1,1600,1200,true));
}
TEST_CASE("W38-002 owned live submissions retain exact transforms keys layers and replacements")
{
	World3DVisualScene scene;
	auto mesh=std::make_shared<MeshDescriptor>();
	scene.meshes[11]=mesh; scene.materials[12]=MaterialDescriptor{};
	Backend::ObjectDescriptor object; object.key={RenderObjectCategory::Tile,3110,0xfedcba9876543210ULL};
	object.layer=RenderLayer::Terrain; object.transform.translation={2,3,4}; object.transform.scale={2,3,4};
	scene.objects[13]={11,12,object};
	const auto primitives=scene.Primitives(); REQUIRE(primitives); REQUIRE(primitives->size()==1);
	CHECK(primitives->front().mesh==mesh); CHECK(primitives->front().instance.object_id==object.key);
	CHECK(primitives->front().layer==object.layer);
	CHECK(primitives->front().instance.transform==std::array<float,12>{2,0,0,2,0,3,0,3,0,0,4,4});
	InstanceDescriptor tree; tree.object_id={RenderObjectCategory::Tile,91,object.key.generation}; tree.transform[3]=17;
	InstanceBatchKey key{Backend::MeshHandle::FromValue(1),Backend::MaterialHandle::FromValue(2),RenderLayer::OpaqueObjects};
	const auto batch=BuildInstanceBatch(key,std::span(&tree,1)); REQUIRE(batch);
	scene.batches[14]={11,12,*batch};
	const auto both=scene.Primitives(); REQUIRE(both); REQUIRE(both->size()==2);
	/* Stable full-key order, not asynchronous GPU token/creation order. */
	CHECK(both->front().instance.object_id==tree.object_id); CHECK(both->front().instance.transform==tree.transform);
	CHECK(both->front().layer==key.layer);
	scene.objects.erase(13); REQUIRE(scene.Primitives()); CHECK(scene.Primitives()->size()==1);
	scene.meshes.erase(11); CHECK_FALSE(scene.Primitives());
	scene.batches.clear(); REQUIRE(scene.Primitives()); CHECK(scene.Primitives()->empty());
}

TEST_CASE("W38-002 diagnostic archive bounds before copying and accounts for replacements")
{
	World3DVisualScene scene;
	CHECK(scene.CanRetainMesh(1,4,6)); CHECK_FALSE(scene.CanRetainMesh(1,UINT64_MAX,6));
	CHECK_FALSE(scene.CanRetainMesh(1,4,UINT64_MAX));
	auto mesh=std::make_shared<MeshDescriptor>(); mesh->positions.resize(1024); mesh->indices.resize(1024);
	scene.meshes[1]=mesh; CHECK(scene.CanRetainMesh(1,4,6));
	CHECK(scene.CanRetainBatch(1,1)); CHECK_FALSE(scene.CanRetainBatch(1,UINT64_MAX));
	scene.batches[1].descriptor.instances.resize(1024*1024);
	CHECK_FALSE(scene.CanRetainBatch(2,1)); CHECK(scene.CanRetainBatch(1,1));
}

namespace {
World3DVisualScene IndexedVisualScene()
{
	World3DVisualScene scene;
	auto mesh=std::make_shared<MeshDescriptor>();
	mesh->positions={{0,0,0},{1,0,0},{0,1,0}}; mesh->normals.assign(3,{0,0,1});
	mesh->uv0={{{1.f/6,.5f}},{{.5f,.5f}},{{5.f/6,.5f}}}; mesh->colours.assign(3,{.1f,.8f,.2f,.1f});
	mesh->company_mask.assign(3,1); mesh->indices={0,1,2}; mesh->bounds={{0,0,0},{1,1,0}};
	scene.meshes[11]=mesh;
	MaterialDescriptor material; material.texture=Backend::TextureHandle::FromValue(1); material.palette_texture=Backend::TextureHandle::FromValue(2);
	material.mode=MaterialMode::Cutout; material.base_colour[3]=.5f; material.alpha_cutoff=64.f/255;
	scene.materials[12]=material;
	Backend::ObjectDescriptor object; object.key={RenderObjectCategory::Tile,71,9}; object.layer=RenderLayer::Terrain;
	scene.objects[13]={11,12,object};
	scene.textures[21]=std::make_shared<const TextureDescriptor>(TextureDescriptor{3,1,TextureFormat::R8_UNorm,{0,17,18}});
	TextureDescriptor palette{256,1,TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(1024,0)};
	palette.bytes[3]=255; palette.bytes[4*17+3]=128; palette.bytes[4*18+3]=127;
	scene.textures[22]=std::make_shared<const TextureDescriptor>(std::move(palette));
	scene.indexed_materials[12]={21,22};
	return scene;
}
}

TEST_CASE("W44-008 visual indexed coverage publishes actual owned upload bytes into semantic primitives")
{
	auto scene=IndexedVisualScene();
	CHECK_FALSE(scene.Primitives());
	REQUIRE(scene.PublishIndexedCoverage(12,31,0,0));
	CHECK(scene.indexed_source_epoch==31); CHECK(scene.indexed_palette_revision==0);
	const auto primitives=scene.Primitives(); REQUIRE(primitives); REQUIRE(primitives->size()==1);
	const auto &primitive=primitives->front(); REQUIRE(primitive.coverage);
	CHECK(primitive.mesh==scene.meshes.at(11)); CHECK(primitive.instance.object_id==scene.objects.at(13).descriptor.key);
	CHECK(primitive.coverage==scene.indexed_materials.at(12).coverage);
	CHECK(scene.indexed_materials.at(12).index_upload==scene.textures.at(21)); CHECK(scene.indexed_materials.at(12).palette_upload==scene.textures.at(22));
	CHECK(primitive.coverage->indices.bytes==std::vector<uint8_t>{0,17,18});
	CHECK(primitive.coverage->lut.source_epoch==31); CHECK(primitive.coverage->lut.palette_revision==0); CHECK(primitive.coverage->lut.remap_revision==0);
	for(size_t i=0;i<1024;++i) CHECK(primitive.coverage->lut.rgba[i]==scene.textures.at(22)->bytes[i]);
	CHECK(primitive.coverage->opacity==.5f); CHECK(primitive.coverage->alpha_cutoff==64.f/255);
	CHECK(SampleIndexedAlpha(*primitive.coverage,{1.f/6,.5f}).Value()==0);
	CHECK(IndexedCoverageVisible(*primitive.coverage,{.5f,.5f}).Value());
	CHECK_FALSE(IndexedCoverageVisible(*primitive.coverage,{5.f/6,.5f}).Value());
	const SemanticKey key{primitive.instance.object_id,primitive.layer}; const auto table=SemanticIdTable::Build({&key,1}); REQUIRE(table);
	const auto semantic=BuildSemanticMesh(primitive,*table); REQUIRE(semantic); CHECK(semantic->uv0==primitive.mesh->uv0);
	for(const auto &colour:semantic->colours){CHECK(colour[0]==1.f/255);CHECK(colour[1]==0);CHECK(colour[2]==0);CHECK(colour[3]==.5f);}
	CHECK(semantic->company_mask==std::vector<float>{0,0,0});
	const auto old=primitive.coverage;
	scene.textures[22]=std::make_shared<const TextureDescriptor>(*scene.textures.at(22));
	CHECK_FALSE(scene.Primitives()); // Equal bytes in a replacement successful upload still need publication.
	REQUIRE(scene.PublishIndexedCoverage(12,31,1,17));
	auto changed=*scene.textures.at(22); changed.bytes[4*17+3]=0; changed.bytes[4*18+3]=255;
	scene.textures[22]=std::make_shared<const TextureDescriptor>(std::move(changed)); CHECK_FALSE(scene.Primitives());
	REQUIRE(scene.PublishIndexedCoverage(12,31,2,18));
	const auto latest=scene.Primitives(); REQUIRE(latest); REQUIRE(latest->front().coverage);
	CHECK_FALSE(IndexedCoverageVisible(*latest->front().coverage,{.5f,.5f}).Value()); CHECK(IndexedCoverageVisible(*latest->front().coverage,{5.f/6,.5f}).Value());
	CHECK(IndexedCoverageVisible(*old,{.5f,.5f}).Value()); CHECK_FALSE(IndexedCoverageVisible(*old,{5.f/6,.5f}).Value()); CHECK(old->lut.palette_revision==0);
	scene.textures[21]=std::make_shared<const TextureDescriptor>(*scene.textures.at(21)); CHECK_FALSE(scene.Primitives());
	REQUIRE(scene.PublishIndexedCoverage(12,31,2,19));
	CHECK(scene.indexed_materials.at(12).coverage->lut.remap_revision==19);
	scene.indexed_materials.erase(12); CHECK_FALSE(scene.Primitives());
	scene.materials.erase(12); scene.textures.clear();
	REQUIRE(BuildSemanticMesh(primitive,*table)); CHECK(IndexedCoverageVisible(*old,{.5f,.5f}).Value());
	scene.objects.clear(); REQUIRE(scene.Primitives()); CHECK(scene.Primitives()->empty());
	// Existing plain paths do not require uploads or source/palette publication.
	scene.materials[12]=MaterialDescriptor{}; scene.objects[13]={11,12,{}}; scene.objects[13].descriptor.key=key.object;
	const auto plain=scene.Primitives(); REQUIRE(plain); REQUIRE(plain->size()==1); CHECK_FALSE(plain->front().coverage);
	const SemanticKey plain_key{plain->front().instance.object_id,plain->front().layer}; const auto plain_table=SemanticIdTable::Build({&plain_key,1}); REQUIRE(plain_table); CHECK(BuildSemanticMesh(plain->front(),*plain_table));
}

TEST_CASE("W44-008 visual indexed coverage rejects incomplete uploads invalid scalars and unresolved source")
{
	auto scene=IndexedVisualScene();
	SECTION("source zero"){CHECK_FALSE(scene.PublishIndexedCoverage(12,0,0,0));return;}
	SECTION("unknown material"){CHECK_FALSE(scene.PublishIndexedCoverage(99,1,0,0));return;}
	SECTION("missing material"){scene.materials.erase(12);}
	SECTION("missing pair"){scene.indexed_materials.erase(12);}
	SECTION("missing index token"){scene.indexed_materials.at(12).indices=0;}
	SECTION("missing palette token"){scene.indexed_materials.at(12).palette=0;}
	SECTION("missing successful index upload"){scene.textures.erase(21);}
	SECTION("null successful palette upload"){scene.textures[22].reset();}
	SECTION("incomplete Core pair"){scene.materials.at(12).palette_texture={};}
	SECTION("wrong index format"){auto t=*scene.textures.at(21);t.format=TextureFormat::RGBA8_sRGB;t.bytes.resize(12);scene.textures[21]=std::make_shared<const TextureDescriptor>(std::move(t));}
	SECTION("wrong palette format"){scene.textures[22]=std::make_shared<const TextureDescriptor>(TextureDescriptor{256,1,TextureFormat::R8_UNorm,std::vector<uint8_t>(256)});}
	SECTION("wrong palette dimensions"){auto t=*scene.textures.at(22);t.width=128;t.height=2;scene.textures[22]=std::make_shared<const TextureDescriptor>(std::move(t));}
	SECTION("short index upload"){auto t=*scene.textures.at(21);t.bytes.pop_back();scene.textures[21]=std::make_shared<const TextureDescriptor>(std::move(t));}
	SECTION("extra palette byte"){auto t=*scene.textures.at(22);t.bytes.push_back(0);scene.textures[22]=std::make_shared<const TextureDescriptor>(std::move(t));}
	SECTION("nonfinite opacity"){scene.materials.at(12).base_colour[3]=std::numeric_limits<float>::quiet_NaN();}
	SECTION("cutoff outside range"){scene.materials.at(12).alpha_cutoff=1.1f;}
	CHECK_FALSE(scene.PublishIndexedCoverage(12,31,0,0));
	const auto found=scene.indexed_materials.find(12); if(found!=scene.indexed_materials.end())CHECK_FALSE(found->second.coverage);
}

TEST_CASE("W44-008 visual indexed coverage rejects mixed stale metadata without replacing prior publication")
{
	auto scene=IndexedVisualScene(); scene.materials[14]=scene.materials.at(12); scene.indexed_materials[14]={21,22};
	auto second=scene.objects.at(13); second.material=14; ++second.descriptor.key.authoritative_id; scene.objects[15]=second;
	REQUIRE(scene.PublishIndexedCoverage(12,31,7,40)); CHECK_FALSE(scene.Primitives());
	REQUIRE(scene.PublishIndexedCoverage(14,31,7,900)); REQUIRE(scene.Primitives()); CHECK(scene.Primitives()->size()==2);
	const auto prior=scene.indexed_materials.at(12).coverage;
	CHECK_FALSE(scene.PublishIndexedCoverage(12,30,100,41)); CHECK_FALSE(scene.PublishIndexedCoverage(12,31,6,41));
	CHECK(scene.indexed_materials.at(12).coverage==prior); CHECK(scene.indexed_source_epoch==31); CHECK(scene.indexed_palette_revision==7);
	REQUIRE(scene.PublishIndexedCoverage(12,31,8,41)); CHECK_FALSE(scene.Primitives());
	REQUIRE(scene.PublishIndexedCoverage(14,31,8,0)); REQUIRE(scene.Primitives());
	CHECK(scene.indexed_materials.at(14).coverage->lut.remap_revision==0);
	REQUIRE(scene.PublishIndexedCoverage(12,32,0,0)); CHECK_FALSE(scene.Primitives());
	REQUIRE(scene.PublishIndexedCoverage(14,32,0,0)); REQUIRE(scene.Primitives());
	CHECK_FALSE(scene.PublishIndexedCoverage(12,31,UINT64_MAX,UINT64_MAX)); CHECK(scene.indexed_source_epoch==32); CHECK(scene.indexed_palette_revision==0);
	CHECK(prior->lut.source_epoch==31); CHECK(prior->lut.palette_revision==7); CHECK(prior->lut.remap_revision==40);
}

TEST_CASE("W44-008 visual texture shadow budget accounts actual bytes replacements and entry cap")
{
	auto scene=IndexedVisualScene(); constexpr uint64_t limit=128u*1024u*1024u;
	CHECK(scene.CanRetainTexture(99,limit-1027)); CHECK_FALSE(scene.CanRetainTexture(99,limit-1026));
	CHECK(scene.CanRetainTexture(21,limit-1024)); CHECK_FALSE(scene.CanRetainTexture(21,limit-1023)); CHECK_FALSE(scene.CanRetainTexture(99,UINT64_MAX));
	scene.textures.clear(); const auto tiny=std::make_shared<const TextureDescriptor>(TextureDescriptor{1,1,TextureFormat::R8_UNorm,{1}});
	for(uint64_t token=1;token<=65535;++token)scene.textures[token]=tiny;
	CHECK_FALSE(scene.CanRetainTexture(65536,1)); CHECK(scene.CanRetainTexture(1,1));
}

#if defined(WORLD3D_V2_VISUAL_GPU_TEST)
#import <Cocoa/Cocoa.h>
#include "../video/cocoa/cocoa_v.h"
#include "../video/cocoa/world3d_frontend.h"
#include "../world3d/frontend/render_guard.h"
#include "../openttd.h"
#include "../window_gui.h"
#include <atomic>
#include <fstream>
#include <filesystem>
namespace {
void VisualNeed(bool ok,const std::string &message) { if(!ok) throw std::runtime_error(message); }
void ExerciseVisualCapture()
{
	auto &driver=*static_cast<VideoDriver_Cocoa *>(VideoDriver::GetInstance()); auto &front=*driver.world3d_frontend;
	std::string error; World3DVisualCapture menu;
	VisualNeed(front.Menu() && front.Menu()->Scene(),"actual M1 menu missing");
	VisualNeed(front.Resources().CaptureVisual(menu,error),error);
	VisualNeed(!menu.ids.table.Keys().empty(),"actual menu lacks GPU semantic keys");
	VisualNeed(std::any_of(menu.depth.begin(),menu.depth.end(),[&](float d){return menu.reverse_depth ? d>0 : d<1;}),"actual menu lacks nonbackground D32");
	World3DVisualCapture repeat; VisualNeed(front.Resources().CaptureVisual(repeat,error),error);
	VisualNeed(menu.colour==repeat.colour && menu.ids.rgba==repeat.ids.rgba && menu.depth==repeat.depth,"unchanged actual menu capture is nondeterministic");
	VisualNeed(front.SetMenuVisible(false,error),error);
	MeshDescriptor mesh; mesh.positions={{-2,-2,0},{2,-2,0},{2,2,0},{-2,2,0}};
	mesh.normals.assign(4,{0,0,1}); mesh.uv0.assign(4,{0,0}); mesh.colours.assign(4,{1,1,1,1}); mesh.company_mask.assign(4,0);
	mesh.indices={0,1,2,0,2,3}; mesh.bounds={{-2,-2,0},{2,2,0}};
	/* Degenerate tails force two capture batches without adding visible geometry. */
	mesh.indices.resize(200004,0);
	MaterialDescriptor material; material.mode=MaterialMode::Emissive; material.double_sided=true;
	auto &resources=front.Resources(); const auto geometry=resources.CreateNativeMesh(mesh,false); VisualNeed(bool(geometry),"visual fixture GPU mesh rejected");
	const auto paint=resources.CreateNativeMaterial(material); VisualNeed(bool(paint),"visual fixture GPU material rejected");
	Backend::ObjectDescriptor object; object.mesh=Backend::MeshHandle::FromValue(1); object.material=Backend::MaterialHandle::FromValue(2);
	object.key={RenderObjectCategory::Tile,123,0xfedcba9876543210ULL}; object.layer=RenderLayer::Terrain;
	const auto back=resources.CreateNativeObject(geometry.Value(),paint.Value(),object); VisualNeed(bool(back),"visual back object rejected");
	object.key.authoritative_id=456; object.transform.translation.z=1;
	const auto near=resources.CreateNativeObject(geometry.Value(),paint.Value(),object); VisualNeed(bool(near),"visual near object rejected");
	World3DVisualCapture rejected; VisualNeed(!resources.CaptureVisual(rejected,error),"modified-since-present scene was captured");
	const auto size=front.Lifecycle().Extent(); const auto generation=front.Lifecycle().Stamp().surface_generation;
	World3DRuntimeCamera camera{generation,{0,0,8},{0,0,0},45,.1f,100,
		{0,0,size.logical_width,size.logical_height},{0,0,size.drawable_width,size.drawable_height}};
	VisualNeed(front.SetCamera(camera,error),error); VisualNeed(front.Present(error),error);
	World3DVisualCapture actual; VisualNeed(resources.CaptureVisual(actual,error),error);
	const size_t centre=size_t(actual.ids.height/2)*actual.ids.width+actual.ids.width/2, i=centre*4;
	const auto selected=actual.ids.table.Decode({actual.ids.rgba[i],actual.ids.rgba[i+1],actual.ids.rgba[i+2]});
	VisualNeed(selected && selected->object==object.key && selected->layer==object.layer,"actual GPU occlusion selected wrong full object key/layer");
	const double expected=actual.reverse_depth ? .1*(100-7)/(7*99.9) : 100*(7-.1)/(7*99.9);
	VisualNeed(std::abs(actual.depth[centre]-expected)<2e-6,"actual D32 differs from analytic near surface projection");
	VisualNeed(resources.DestroyNativeObject(near.Value()) && resources.DestroyNativeObject(back.Value()) &&
		resources.DestroyNativeMaterial(paint.Value()) && resources.DestroyNativeMesh(geometry.Value()),"visual fixture resources did not retire");
	VisualNeed(front.Present(error),error); World3DVisualCapture empty; VisualNeed(resources.CaptureVisual(empty,error),error);
	VisualNeed(empty.ids.table.Keys().empty(),"retired GPU IDs persisted");
	const auto directory=std::filesystem::path(std::getenv("TMPDIR")).parent_path();
	const auto save=[&](const char *name,const auto &data) { std::ofstream file(directory/name,std::ios::binary);
		file.write(reinterpret_cast<const char *>(data.data()),data.size()*sizeof(data[0])); VisualNeed(bool(file),"visual raw capture write failed"); };
	save("menu.rgba",menu.colour); save("menu.ids",menu.ids.rgba); save("menu.depth.f32",menu.depth);
	std::printf("W38-002 actual_menu=%ux%u keys=%zu repeat_exact=1 real_D32=1 near_full_key=%u reverse_depth=%u stale_rejected=1 retired_ids=0 Classic=0\n",
		menu.ids.width,menu.ids.height,menu.ids.table.Keys().size(),selected->object.authoritative_id,unsigned(actual.reverse_depth));
	VisualNeed(bool(Frontend::ProcessRenderGuard().CheckNoClassicWork()),"visual capture executed Classic work");
}
}
TEST_CASE("native W38-002 actual menu and current Metal depth IDs restore the sole renderer", "[.world3d-native]")
{
	const char *scratch=std::getenv("TMPDIR"); REQUIRE(scratch);
	REQUIRE(setenv("OPENTTD_V2_VISUAL_CAPTURE","1",1)==0);
	struct Reset { ~Reset(){unsetenv("OPENTTD_V2_VISUAL_CAPTURE");} } reset;
	std::vector<std::string> values{[NSBundle.mainBundle.executablePath fileSystemRepresentation],"-x","-Q","-c",std::string(scratch)+"/visual.cfg",
		"-r","800x600","-v","cocoa:no_threads","-b","32bpp-simple","-s","null","-m","null"};
	std::vector<std::string_view> args; for(const auto &value:values) args.push_back(value);
	std::atomic<bool> done{false}; bool ran=false; std::string error;
	std::thread observer([&] {
		const auto until=std::chrono::steady_clock::now()+std::chrono::seconds(30);
		while(!done) {
			if(Frontend::ProcessRenderGuard().Trace().native_presents>=3 || std::chrono::steady_clock::now()>until) {
				VideoDriver::GetInstance()->QueueOnMainThread([&] { ran=true; try{ExerciseVisualCapture();}catch(const std::exception &e){error=e.what();} HandleExitGameRequest(); }); return;
			}
			std::this_thread::sleep_for(std::chrono::milliseconds(10));
		}
	});
	const int result=openttd_main(args); done=true; observer.join(); INFO(error);
	CHECK(result==0); REQUIRE(ran); REQUIRE(error.empty());
}
#endif
