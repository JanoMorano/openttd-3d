/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../video/cocoa/world3d_opengfx_atlas.h"
#include "../world3d/package_root.h"
#include "../world3d/frontend/object_presenter.h"
#include "../core/format.hpp"
#include <CommonCrypto/CommonDigest.h>
#include <cmath>
#include <fstream>
#include <random>
#include <span>
#include "../safeguards.h"

namespace {
namespace fs=std::filesystem;
using Json=nlohmann::json;
constexpr std::array<const char *,4> Names{"base.rgba8","base.coverage.r8","base.palette-index.r8","base.palette-class.r8"};
std::vector<uint8_t> ReadBytes(const fs::path &path)
{
	std::ifstream input(path,std::ios::binary);REQUIRE(input.is_open());return {std::istreambuf_iterator<char>(input),std::istreambuf_iterator<char>()};
}
void WriteBytes(const fs::path &path,std::span<const uint8_t> bytes)
{
	fs::create_directories(path.parent_path());std::ofstream output(path,std::ios::binary);REQUIRE(output.is_open());output.write(reinterpret_cast<const char *>(bytes.data()),bytes.size());REQUIRE(output.good());
}
std::string Hash(std::span<const uint8_t> bytes)
{
	std::array<unsigned char,CC_SHA256_DIGEST_LENGTH> digest{};CC_SHA256(bytes.data(),static_cast<CC_LONG>(bytes.size()),digest.data());std::string result;constexpr char hex[]="0123456789abcdef";
	for(const auto byte:digest){result.push_back(hex[byte>>4]);result.push_back(hex[byte&15]);}return result;
}
struct AtlasBytes {
	std::string manifest;std::array<std::vector<uint8_t>,4> planes;
	AtlasBytes(){const fs::path root=WORLD3D_OPENGFX_ATLAS_TEST_DIR;const auto bytes=ReadBytes(root/"source-manifest.json");this->manifest.assign(bytes.begin(),bytes.end());for(size_t i=0;i<4;++i)this->planes[i]=ReadBytes(root/Names[i]);}
	std::array<std::span<const uint8_t>,4> Views() const {return {std::span<const uint8_t>(this->planes[0]),std::span<const uint8_t>(this->planes[1]),std::span<const uint8_t>(this->planes[2]),std::span<const uint8_t>(this->planes[3])};}
	void Rehash(Json &manifest,size_t plane) const {manifest["atlas"]["planes"][plane]["sha256"]=Hash(this->planes[plane]);}
};
struct AtlasPackage {
	fs::path root,contents,textures;World3D::PackageRootResolver resolver;
	explicit AtlasPackage(const AtlasBytes &bytes){
		const char *tmp=std::getenv("TMPDIR");REQUIRE(tmp!=nullptr);const auto base=fs::canonical(tmp);const auto workspace=fs::canonical(fs::path(WORLD3D_OPENGFX_ATLAS_TEST_DIR).parent_path().parent_path().parent_path().parent_path());const auto relative=base.lexically_relative(workspace);REQUIRE_FALSE(relative.empty());REQUIRE_FALSE(relative.is_absolute());REQUIRE(*relative.begin()!="..");
		std::random_device random;this->root=base/fmt::format("w44-008-atlas-{}-{}",random(),random());REQUIRE(fs::create_directory(this->root));this->contents=this->root/"Atlas.app/Contents";this->textures=this->contents/"Resources/World3D/Textures";
		const std::array<uint8_t,1> marker{0};WriteBytes(this->contents/"MacOS/openttd",marker);WriteBytes(this->textures/"source-manifest.json",{reinterpret_cast<const uint8_t *>(bytes.manifest.data()),bytes.manifest.size()});for(size_t i=0;i<4;++i)WriteBytes(this->textures/Names[i],bytes.planes[i]);std::string error;REQUIRE(World3D::PackageRootResolver::FromExecutable((this->contents/"MacOS/openttd").string(),this->resolver,error));
	}
	/* Preserve this owned fixture below authorized TMPDIR for coordinator review. */
};
}

TEST_CASE("W44-008 OpenGFX atlas decodes current140 patches into independent owned values")
{
	AtlasBytes input;const auto original=input.planes;const auto manifest=input.manifest;auto decoded=World3D::DecodeOpenGfxAtlas(input.manifest,input.Views());REQUIRE(decoded);auto &atlas=decoded.Value();
	CHECK(atlas.manifest==manifest);CHECK(atlas.manifest_sha256.size()==64);REQUIRE(atlas.patches.size()==140);CHECK(atlas.rgba.width==1024);CHECK(atlas.rgba.height==32);CHECK(atlas.rgba.format==World3D::Scene::TextureFormat::RGBA8_sRGB);
	const std::array descriptors{&atlas.rgba,&atlas.coverage,&atlas.indices,&atlas.classes};for(size_t i=0;i<4;++i){CHECK(descriptors[i]->width==1024);CHECK(descriptors[i]->height==32);CHECK(descriptors[i]->bytes==original[i]);if(i)CHECK(descriptors[i]->format==World3D::Scene::TextureFormat::R8_UNorm);input.planes[i][0]^=255;CHECK(descriptors[i]->bytes==original[i]);}
	const auto &patch=atlas.patches.front();CHECK(patch.id=="airport-hangar-base");CHECK(patch.family=="hangar");CHECK(patch.material=="airport-hangar-base");CHECK(patch.state=="source-spr2655-variant-0-binding-unproved");CHECK(patch.surface=="roof");CHECK(patch.context=="native-hangar-part");CHECK(patch.climates==std::vector<uint8_t>{0,1,2,3});CHECK(patch.draw_mode==World3D::Snapshot::IndexedDrawMode::ColourRemap);CHECK_FALSE(patch.company2);CHECK(patch.source_rect==std::array<uint32_t,4>{406,25,12,6});CHECK(patch.atlas_rect==std::array<uint32_t,4>{1,1,12,6});CHECK(patch.uv_rect==std::array<float,4>{1.5f/1024,1.5f/32,12.5f/1024,6.5f/32});
	input.manifest.clear();CHECK(atlas.manifest==manifest);atlas.indices.bytes[1]^=255;CHECK(input.planes[2][1]==original[2][1]);
	AtlasBytes normal;auto json=Json::parse(normal.manifest);json["patches"][0]["remap"]["mode"]="Normal";json["patches"][0]["source_rect"][0]=0;json["patches"][0]["source_rect"][1]=0;const auto identity=World3D::DecodeOpenGfxAtlas(json.dump(),normal.Views());REQUIRE(identity);CHECK(identity.Value().patches.front().draw_mode==World3D::Snapshot::IndexedDrawMode::Normal);CHECK(identity.Value().patches.front().source_rect[0]==0);CHECK(identity.Value().patches.front().source_rect[1]==0);
}

TEST_CASE("W44-008 OpenGFX atlas rejects malformed provenance layout UV and remap metadata")
{
	AtlasBytes input;auto json=Json::parse(input.manifest);
	SECTION("schema"){json["schema_version"]=2;}
	SECTION("missing field"){json.erase("source");}
	SECTION("source archive"){json["source"]["archive_sha256"]=std::string(64,'0');}
	SECTION("source commit"){json["source"]["commit"]=std::string(40,'0');}
	SECTION("source version"){json["source"]["version"]="7.1";}
	SECTION("normalization identity"){json["normalization"]["name"]="native-wrong-w2d";}
	SECTION("normalization hash"){json["normalization"]["sha256"]=std::string(64,'0');}
	SECTION("zero dimension"){json["atlas"]["width"]=0;}
	SECTION("dimension cap"){json["atlas"]["height"]=4097;}
	SECTION("fractional dimension"){json["atlas"]["width"]=1024.5;}
	SECTION("gutter"){json["atlas"]["gutter"]=0;}
	SECTION("missing plane"){json["atlas"]["planes"].erase(3);}
	SECTION("extra plane"){json["atlas"]["planes"].push_back(json["atlas"]["planes"][0]);}
	SECTION("plane traversal"){json["atlas"]["planes"][0]["file"]="../base.rgba8";}
	SECTION("plane absolute path"){json["atlas"]["planes"][0]["file"]="/base.rgba8";}
	SECTION("duplicate plane name"){json["atlas"]["planes"][1]["file"]="base.rgba8";}
	SECTION("wrong plane format"){json["atlas"]["planes"][2]["format"]="RGBA8_SRGB";}
	SECTION("plane byte count"){json["atlas"]["planes"][0]["bytes"]=131073;}
	SECTION("plane hash"){json["atlas"]["planes"][0]["sha256"]=std::string(64,'0');}
	SECTION("empty patch ID"){json["patches"][0]["id"]="";}
	SECTION("duplicate patch ID"){json["patches"][1]["id"]=json["patches"][0]["id"];}
	SECTION("climate range"){json["patches"][0]["target"]["climates"]={0,4};}
	SECTION("climate duplicates"){json["patches"][0]["target"]["climates"]={0,0};}
	SECTION("unsupported destination remap"){json["patches"][0]["remap"]["mode"]="TransparentRemap";}
	SECTION("missing native context"){json["patches"][0]["remap"]["context"]="";}
	SECTION("company2 type"){json["patches"][0]["remap"]["company2"]=1;}
	SECTION("negative source rect"){json["patches"][0]["source_rect"][0]=-1;}
	SECTION("zero source width"){json["patches"][0]["source_rect"][2]=0;}
	SECTION("source atlas dimensions differ"){json["patches"][0]["source_rect"][2]=13;}
	SECTION("atlas boundary"){json["patches"][0]["atlas_rect"][0]=1024;}
	SECTION("atlas gutter outside"){json["patches"][0]["atlas_rect"][0]=0;}
	SECTION("texel centre UV"){json["patches"][0]["uv_rect"][0]=0.001;}
	SECTION("adjacent float is not exact texel centre UV"){json["patches"][0]["uv_rect"][0]=std::nextafter(1.5f/1024,1.0f);}
	SECTION("raw overlap"){auto copy=json["patches"][0];copy["id"]="unique-overlap";json["patches"].push_back(copy);}
	SECTION("gutters overlap without raw overlap"){json["patches"][1]["atlas_rect"][0]=14;json["patches"][1]["uv_rect"][0]=14.5/1024;json["patches"][1]["uv_rect"][2]=19.5/1024;}
	const auto decoded=World3D::DecodeOpenGfxAtlas(json.dump(),input.Views());REQUIRE_FALSE(decoded);CHECK(decoded.GetError().Category()==World3D::Backend::ErrorCategory::InvalidData);
}

TEST_CASE("W44-009 pinned lighthouse atlas admits only complete opaque native identity patches")
{
	AtlasBytes input;auto decoded=World3D::DecodeOpenGfxAtlas(input.manifest,input.Views());REQUIRE(decoded);const auto &atlas=decoded.Value();
	CHECK(atlas.manifest_sha256==Hash({reinterpret_cast<const uint8_t *>(input.manifest.data()),input.manifest.size()}));
	const auto bytes=ReadBytes(fs::path(WORLD3D_OPENGFX_ATLAS_TEST_DIR).parent_path()/"structures/objects.vox.json");const auto art=World3D::Frontend::ReadObjectAppearance({reinterpret_cast<const char *>(bytes.data()),bytes.size()});REQUIRE(art);REQUIRE(art.Value().surfaces.size()==1);
	World3D::Scene::MaterialDescriptor material;material.texture=World3D::Backend::TextureHandle::FromValue(1);material.palette_texture=World3D::Backend::TextureHandle::FromValue(2);
	const auto admitted=World3D::AdmitFacilityAtlas(atlas,art.Value().surfaces,material);REQUIRE(admitted);CHECK(admitted.Value().patches.size()==5);
	for(const auto &[name,p]:admitted.Value().patches){CHECK(p.opaque);CHECK(p.source_sprite==2602);CHECK(p.climates==15);}
	for(unsigned failure=0;failure<9;++failure){auto changed=atlas;auto bindings=art.Value().surfaces;auto invalid=material;CAPTURE(failure);
		if(failure==0)changed.manifest_sha256=std::string(64,'0');
		if(failure==1)changed.patches.back().source_variant=1;
		if(failure==2)changed.coverage.bytes[0]^=255;
		if(failure==3)bindings[2602][4][0]="missing";
		if(failure==4)bindings[2602][4][0]="temperate-grass";
		if(failure==5)invalid.palette_texture={};
		if(failure==6){auto slots=bindings.at(2602);bindings.clear();bindings[2601]=slots;}
		if(failure==7)changed.indices.width/=2;
		if(failure==8)changed.indices.format=World3D::Scene::TextureFormat::RGBA8_sRGB;
		CHECK_FALSE(World3D::AdmitFacilityAtlas(changed,bindings,invalid));
	}
}

TEST_CASE("W44-008 OpenGFX atlas checks raw hashes lengths and deep coverage alpha class rules")
{
	AtlasBytes input;auto json=Json::parse(input.manifest);constexpr size_t pixel=1025;REQUIRE(input.planes[2][pixel]!=0);
	SECTION("truncated plane"){input.planes[0].pop_back();}
	SECTION("extra plane byte"){input.planes[2].push_back(0);}
	SECTION("corrupt unrehash plane"){input.planes[0][4*pixel]^=1;}
	SECTION("nonbinary coverage"){input.planes[1][pixel]=1;input.planes[0][4*pixel+3]=1;input.Rehash(json,0);input.Rehash(json,1);}
	SECTION("alpha differs coverage"){input.planes[0][4*pixel+3]=0;input.Rehash(json,0);}
	SECTION("class outside0to2"){input.planes[3][pixel]=3;input.Rehash(json,3);}
	SECTION("zero index cannot retain coverage"){input.planes[2][pixel]=0;input.Rehash(json,2);}
	SECTION("zero index cannot retain class"){const auto zero=std::find(input.planes[2].begin(),input.planes[2].end(),uint8_t(0));REQUIRE(zero!=input.planes[2].end());input.planes[3][size_t(zero-input.planes[2].begin())]=1;input.Rehash(json,3);}
	const auto decoded=World3D::DecodeOpenGfxAtlas(json.dump(),input.Views());REQUIRE_FALSE(decoded);CHECK(decoded.GetError().Category()==World3D::Backend::ErrorCategory::InvalidData);
}

TEST_CASE("W44-008 OpenGFX atlas loads pinned current140 bundle offline")
{
	AtlasBytes input;AtlasPackage package(input);INFO("preserved atlas fixture: "<<package.root.string());const auto loaded=World3D::LoadOpenGfxAtlas(package.resolver);REQUIRE(loaded);CHECK(loaded.Value().manifest==input.manifest);CHECK(loaded.Value().patches.size()==140);CHECK(loaded.Value().rgba.bytes==input.planes[0]);CHECK(loaded.Value().coverage.bytes==input.planes[1]);CHECK(loaded.Value().indices.bytes==input.planes[2]);CHECK(loaded.Value().classes.bytes==input.planes[3]);
	auto changed=input.planes[0];changed[0]^=1;WriteBytes(package.textures/Names[0],changed);CHECK(loaded.Value().rgba.bytes==input.planes[0]);
}

TEST_CASE("W44-008 OpenGFX atlas rejects missing symlink hash and bounded bundle files")
{
	AtlasBytes input;AtlasPackage package(input);INFO("preserved atlas fixture: "<<package.root.string());const auto manifest=package.textures/"source-manifest.json";
	SECTION("missing manifest"){fs::remove(manifest);}
	SECTION("missing plane"){fs::remove(package.textures/Names[2]);}
	SECTION("manifest hash pin"){const auto altered=input.manifest+"\n";WriteBytes(manifest,{reinterpret_cast<const uint8_t *>(altered.data()),altered.size()});}
	SECTION("plane hash"){input.planes[0][0]^=1;WriteBytes(package.textures/Names[0],input.planes[0]);}
	SECTION("manifest too large"){fs::resize_file(manifest,2*1024*1024+1);}
	SECTION("plane too large"){fs::resize_file(package.textures/Names[0],64*1024*1024+1);}
	SECTION("plane symlink"){const auto held=package.root/"held-plane";fs::rename(package.textures/Names[0],held);fs::create_symlink(held,package.textures/Names[0]);}
	SECTION("manifest symlink"){const auto held=package.root/"held-manifest";fs::rename(manifest,held);fs::create_symlink(held,manifest);}
	CHECK_FALSE(World3D::LoadOpenGfxAtlas(package.resolver));
}
