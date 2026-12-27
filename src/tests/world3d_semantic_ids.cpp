/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/scene/semantic_ids.h"
#include "../world3d/scene/indexed_coverage.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Scene;
TEST_CASE("W08-017 semantic palette preserves full IDs layers and exact RGB24 boundaries")
{
	const SemanticKey a{{RenderObjectCategory::Object,0,0x123456789abcdef0ULL},RenderLayer::Terrain},b{a.object,RenderLayer::Effects};
	const std::array keys{b,a,b}; const auto table=SemanticIdTable::Build(keys); REQUIRE(table); CHECK(table->Keys().size()==2);
	CHECK(table->Index(a)==1); CHECK(table->Index(b)==2); REQUIRE(table->Decode({1,0,0})); CHECK(*table->Decode({1,0,0})==a); CHECK(*table->Decode({2,0,0})==b);
	CHECK_FALSE(table->Decode({0,0,0})); CHECK_FALSE(table->Decode({3,0,0}));
	CHECK(EncodeSemanticIndex(0)==std::array<uint8_t,3>{0,0,0}); CHECK(EncodeSemanticIndex(0x123456)==std::array<uint8_t,3>{0x56,0x34,0x12}); CHECK(EncodeSemanticIndex(0xffffff)==std::array<uint8_t,3>{255,255,255}); CHECK_FALSE(EncodeSemanticIndex(0x1000000));
	SemanticKey bad=a; bad.object.generation=0; CHECK_FALSE(SemanticIdTable::Build({&bad,1})); bad=a; bad.layer=static_cast<RenderLayer>(255); CHECK_FALSE(SemanticIdTable::Build({&bad,1}));
}
TEST_CASE("W08-017 semantic mesh keeps transformed triangles and original alpha coverage")
{
	MeshDescriptor mesh; mesh.positions={{0,0,0},{1,0,0},{0,1,0}}; mesh.normals.assign(3,{0,0,1}); mesh.uv0.resize(3); mesh.colours.assign(3,{1,1,1,1}); mesh.company_mask.assign(3,1); mesh.indices={0,1,2}; mesh.bounds={{0,0,0},{1,1,0}};
	SemanticPrimitive input; input.mesh=std::make_shared<const MeshDescriptor>(mesh); input.instance.object_id={RenderObjectCategory::Object,4,5}; input.instance.transform={0,-1,0,2,1,0,0,3,0,0,1,4}; input.material.mode=MaterialMode::Cutout; input.material.base_colour[3]=.5f; input.instance.colour[3]=.5f; input.instance.company_colour[3]=.5f;
	const SemanticKey key{input.instance.object_id,input.layer}; const auto table=SemanticIdTable::Build({&key,1}); REQUIRE(table); const auto result=BuildSemanticMesh(input,*table); REQUIRE(result);
	CHECK(ValidateMeshDescriptor(*result)); CHECK(result->positions[0].x==2); CHECK(result->positions[0].y==3); CHECK(result->positions[0].z==4); CHECK(result->positions[1].y==4); CHECK(result->positions[2].x==1);
	CHECK(result->colours[0][0]==Approx(1.f/255)); CHECK(result->colours[0][1]==0); CHECK(result->colours[0][3]==.125f); CHECK(result->company_mask[0]==0);
	input.instance.transform[0]=std::numeric_limits<float>::infinity(); CHECK_FALSE(BuildSemanticMesh(input,*table));
}
TEST_CASE("W08-022 semantic alpha preserves finite raw mesh values before interpolation")
{
	MeshDescriptor mesh; mesh.positions={{-1,-.5f,0},{1,-.5f,0},{0,1,0}}; mesh.normals.assign(3,{0,0,1}); mesh.uv0.resize(3); mesh.colours={{1,1,1,-1},{1,1,1,1},{1,1,1,1}}; mesh.company_mask.resize(3); mesh.indices={0,1,2}; mesh.bounds={{-1,-.5f,0},{1,1,0}};
	REQUIRE(ValidateMeshDescriptor(mesh)); SemanticPrimitive input; input.mesh=std::make_shared<const MeshDescriptor>(mesh); input.instance.object_id={RenderObjectCategory::Object,22,1}; input.material.mode=MaterialMode::Cutout;
	const SemanticKey key{input.instance.object_id,input.layer}; const auto table=SemanticIdTable::Build({&key,1}); REQUIRE(table);
	const auto result=BuildSemanticMesh(input,*table); REQUIRE(result); CHECK(result->colours[0][3]==-1); CHECK(result->colours[1][3]==1); CHECK(result->colours[2][3]==1);
	CHECK((result->colours[0][3]+result->colours[1][3]+result->colours[2][3])/3<.5f);
}

TEST_CASE("W44-008 indexed semantic mesh preserves exact IDs transformed UV and material opacity")
{
	MeshDescriptor mesh;mesh.positions={{0,0,0},{1,0,0},{0,1,0}};mesh.normals.assign(3,{0,0,1});mesh.uv0={{{.25f,.75f}},{{.75f,.75f}},{{.25f,.25f}}};mesh.colours.assign(3,{.03f,.9f,.2f,-1});mesh.company_mask.assign(3,1);mesh.indices={0,1,2};mesh.bounds={{0,0,0},{1,1,0}};
	SemanticPrimitive input;input.mesh=std::make_shared<const MeshDescriptor>(mesh);input.instance.object_id={RenderObjectCategory::Object,4,5};input.instance.transform={0,-1,0,2,1,0,0,3,0,0,1,4};input.instance.colour={.2f,.3f,.4f,.1f};input.instance.company_colour={1,0,1,0};
	input.material.texture=Backend::TextureHandle::FromValue(1);input.material.palette_texture=Backend::TextureHandle::FromValue(2);input.material.mode=MaterialMode::Cutout;input.material.base_colour={.1f,.9f,.2f,.6f};input.material.alpha_cutoff=.25f;
	TextureDescriptor indices{2,1,TextureFormat::R8_UNorm,{0,17}};IndexedPaletteLut lut;lut.source_epoch=77;lut.rgba[4*17+3]=255;
	const auto coverage=CreateIndexedCoverage(indices,lut,input.material);REQUIRE(coverage);input.coverage=std::make_shared<const IndexedCoverage>(coverage.Value());
	const SemanticKey key{input.instance.object_id,input.layer};const auto table=SemanticIdTable::Build({&key,1});REQUIRE(table);
	const auto result=BuildSemanticMesh(input,*table);REQUIRE(result);CHECK(ValidateMeshDescriptor(*result));
	CHECK(result->positions[0].x==2);CHECK(result->positions[0].y==3);CHECK(result->positions[0].z==4);CHECK(result->positions[1].y==4);CHECK(result->positions[2].x==1);
	CHECK(result->uv0==mesh.uv0);CHECK(result->indices==std::vector<uint32_t>{0,1,2});
	for(const auto &colour:result->colours){CHECK(colour[0]==1.f/255);CHECK(colour[1]==0);CHECK(colour[2]==0);CHECK(colour[3]==.6f);}
	CHECK(result->company_mask==std::vector<float>{0,0,0});
	SECTION("no owned coverage"){input.coverage.reset();}
	SECTION("plain RGBA binding"){input.material.palette_texture={};}
	SECTION("LUT without index binding"){input.material.texture={};}
	SECTION("mismatched opacity"){input.material.base_colour[3]=.7f;}
	SECTION("mismatched cutout"){input.material.alpha_cutoff=.5f;}
	SECTION("invalid coverage layout"){auto invalid=coverage.Value();invalid.indices.bytes.clear();input.coverage=std::make_shared<const IndexedCoverage>(std::move(invalid));}
	SECTION("invalid coverage source"){auto invalid=coverage.Value();invalid.lut.source_epoch=0;input.coverage=std::make_shared<const IndexedCoverage>(std::move(invalid));}
	CHECK_FALSE(BuildSemanticMesh(input,*table));
}
