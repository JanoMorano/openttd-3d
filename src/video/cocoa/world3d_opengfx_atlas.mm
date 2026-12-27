/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "world3d_opengfx_atlas.h"
#include "../../3rdparty/nlohmann/json.hpp"
#if defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <windows.h>
#include <bcrypt.h>
#endif
#include <cmath>
#include <fstream>
#include <set>
#include <stdexcept>

namespace World3D {
namespace {
constexpr std::array<const char *,4> PlaneNames{"base.rgba8","base.coverage.r8","base.palette-index.r8","base.palette-class.r8"};
constexpr std::string_view ManifestHash="602e307bcb5e023cbb39f446aedfa907705c7c78ab18b025088eea99b1d76b77";
using Json=nlohmann::json;
void Need(bool valid) { if (!valid) throw std::invalid_argument("invalid offline OpenGFX atlas"); }
uint32_t Unsigned(const Json &value)
{
	Need(value.is_number_integer());
	if (!value.is_number_unsigned()) Need(value.get<int64_t>()>=0);
	const auto number=value.get<uint64_t>(); Need(number<=UINT32_MAX); return uint32_t(number);
}
std::array<uint32_t,4> Rectangle(const Json &value)
{
	Need(value.is_array() && value.size()==4);
	return {Unsigned(value[0]),Unsigned(value[1]),Unsigned(value[2]),Unsigned(value[3])};
}
std::string Digest(std::span<const uint8_t> bytes)
{
	Need(bytes.size()<=64u*1024u*1024u);
#if defined(__APPLE__)
	std::array<unsigned char,CC_SHA256_DIGEST_LENGTH> hash{};
	CC_SHA256(bytes.data(),static_cast<CC_LONG>(bytes.size()),hash.data());
#else
	std::array<unsigned char,32> hash{};
	BCRYPT_ALG_HANDLE algorithm=nullptr;
	Need(BCryptOpenAlgorithmProvider(&algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0);
	BCRYPT_HASH_HANDLE running=nullptr;
	const bool hashed=BCryptCreateHash(algorithm,&running,nullptr,0,nullptr,0,0)>=0 &&
		BCryptHashData(running,const_cast<PUCHAR>(bytes.data()),static_cast<ULONG>(bytes.size()),0)>=0 &&
		BCryptFinishHash(running,hash.data(),static_cast<ULONG>(hash.size()),0)>=0;
	if (running!=nullptr) BCryptDestroyHash(running);
	BCryptCloseAlgorithmProvider(algorithm,0);
	Need(hashed);
#endif
	std::string result; constexpr char hex[]="0123456789abcdef";
	for (const auto byte:hash) {result.push_back(hex[byte>>4]);result.push_back(hex[byte&15]);}
	return result;
}
std::vector<uint8_t> Read(const PackageRootResolver &package,const char *name,size_t limit)
{
	std::filesystem::path path; std::string error;
	if (!package.Resolve(std::string("Resources/World3D/Textures/")+name,path,error)) throw std::invalid_argument(error);
	const auto size=std::filesystem::file_size(path); Need(size && size<=limit);
	std::vector<uint8_t> bytes(static_cast<size_t>(size)); std::ifstream file(path,std::ios::binary);
	Need(bool(file.read(reinterpret_cast<char *>(bytes.data()),static_cast<std::streamsize>(bytes.size()))));
	return bytes;
}
}

Backend::Result<OpenGfxAtlas> DecodeOpenGfxAtlas(std::string_view manifest,const std::array<std::span<const uint8_t>,4> &planes)
{
	try {
		Need(!manifest.empty() && manifest.size()<=2u*1024u*1024u);
		const auto json=Json::parse(manifest); Need(Unsigned(json.at("schema_version"))==1);
		const auto &source=json.at("source");
		Need(source.at("version")=="8.0" && source.at("commit")=="e68bd9b7cb60305aa98c687b6836e0e0b08e2847" &&
			source.at("archive_sha256")=="8dec4a30629464edc81c974f19d00c3c5b1943877d732414758c904634f76f46");
		const auto &normalization=json.at("normalization");
		Need(normalization.at("name")=="NML0.7.6.translate_w2d" && normalization.at("sha256")=="6ebe583a469753a4d7583316f678102f50fdc7e28f88c8fba44e1d2ccf624625");
		const auto &atlas=json.at("atlas"); const auto width=Unsigned(atlas.at("width")),height=Unsigned(atlas.at("height"));
		Need(width && height && width<=4096 && height<=4096 && Unsigned(atlas.at("gutter"))==1);
		const auto &records=atlas.at("planes"); Need(records.is_array() && records.size()==4);
		OpenGfxAtlas output; output.manifest=std::string(manifest);output.manifest_sha256=Digest({reinterpret_cast<const uint8_t *>(manifest.data()),manifest.size()});
		const std::array descriptors{&output.rgba,&output.coverage,&output.indices,&output.classes};
		for (size_t i=0;i<4;++i) {
			const size_t count=size_t(width)*height*(i?1:4); const auto &record=records[i];
			Need(record.at("file")==PlaneNames[i] && record.at("format")== (i?"R8_UNORM":"RGBA8_SRGB") &&
				Unsigned(record.at("bytes"))==count && planes[i].size()==count && record.at("sha256").get<std::string>()==Digest(planes[i]));
			*descriptors[i]={width,height,i?Scene::TextureFormat::R8_UNorm:Scene::TextureFormat::RGBA8_sRGB,{planes[i].begin(),planes[i].end()}};
		}
		for (size_t i=0;i<planes[2].size();++i) {
			const auto coverage=planes[1][i];
			Need((coverage==0 || coverage==255) && planes[0][4*i+3]==coverage && planes[3][i]<=2 &&
				(planes[2][i]!=0 || (coverage==0 && planes[3][i]==0)));
		}
		const auto &patches=json.at("patches"); Need(patches.is_array() && !patches.empty());
		std::set<std::string> ids; std::vector<std::array<uint32_t,4>> padded;
		for (const auto &input:patches) {
			OpenGfxAtlasPatch patch; patch.id=input.at("id").get<std::string>(); Need(!patch.id.empty() && ids.insert(patch.id).second);
			const auto &source_sprite=input.at("source_sprite"),&entry=source_sprite.at("entry_id");
			if(entry.is_number_integer())patch.source_sprite=Unsigned(entry);else Need(entry.is_string() && !entry.get<std::string>().empty());
			patch.source_variant=Unsigned(source_sprite.at("variant"));patch.source_namespace=source_sprite.at("namespace").get<std::string>();Need(!patch.source_namespace.empty());
			const auto &target=input.at("target");
			patch.family=target.at("family").get<std::string>(); patch.material=target.at("material").get<std::string>();
			patch.state=target.at("state").get<std::string>(); patch.surface=target.at("surface").get<std::string>();
			Need(!patch.family.empty() && !patch.material.empty() && !patch.state.empty() && !patch.surface.empty());
			const auto &climates=target.at("climates"); Need(climates.is_array() && !climates.empty() && climates.size()<=4);
			uint32_t seen=0;
			for (const auto &value:climates) {const auto climate=Unsigned(value); Need(climate<4 && !(seen&(1u<<climate)));seen|=1u<<climate;patch.climates.push_back(uint8_t(climate));}
			const auto &remap=input.at("remap"); const auto mode=remap.at("mode").get<std::string>();
			Need(mode=="Normal" || mode=="ColourRemap"); patch.draw_mode=mode=="Normal"?Snapshot::IndexedDrawMode::Normal:Snapshot::IndexedDrawMode::ColourRemap;
			patch.context=remap.at("context").get<std::string>(); Need(!patch.context.empty() && remap.at("company2").is_boolean()); patch.company2=remap.at("company2").get<bool>();
			patch.source_rect=Rectangle(input.at("source_rect")); patch.atlas_rect=Rectangle(input.at("atlas_rect"));
			const auto &r=patch.atlas_rect;
			Need(patch.source_rect[2] && patch.source_rect[3] && patch.source_rect[2]==r[2] && patch.source_rect[3]==r[3] && r[0] && r[1] &&
				uint64_t(r[0])+r[2]<width && uint64_t(r[1])+r[3]<height);
			const std::array<uint32_t,4> bounds{r[0]-1,r[1]-1,r[0]+r[2]+1,r[1]+r[3]+1};
			for (const auto &old:padded) Need(bounds[2]<=old[0] || old[2]<=bounds[0] || bounds[3]<=old[1] || old[3]<=bounds[1]);
			padded.push_back(bounds);
			const std::array<float,4> expected{(r[0]+.5f)/width,(r[1]+.5f)/height,(r[0]+r[2]-.5f)/width,(r[1]+r[3]-.5f)/height};
			const auto &uv=input.at("uv_rect"); Need(uv.is_array() && uv.size()==4);
			for (size_t i=0;i<4;++i) {patch.uv_rect[i]=uv[i].get<float>();Need(std::isfinite(patch.uv_rect[i]) && patch.uv_rect[i]==expected[i]);}
			output.patches.push_back(std::move(patch));
		}
		return output;
	} catch (const std::exception &error) {return Backend::Error(Backend::ErrorCategory::InvalidData,std::string("OpenGFX atlas: ")+error.what());}
}
Backend::Result<OpenGfxAtlas> LoadOpenGfxAtlas(const PackageRootResolver &package)
{
	try {
		const auto manifest=Read(package,"source-manifest.json",2u*1024u*1024u); Need(Digest(manifest)==ManifestHash);
		std::array<std::vector<uint8_t>,4> bytes; std::array<std::span<const uint8_t>,4> planes;
		for (size_t i=0;i<4;++i) {bytes[i]=Read(package,PlaneNames[i],64u*1024u*1024u);planes[i]=std::span<const uint8_t>(bytes[i]);}
		return DecodeOpenGfxAtlas({reinterpret_cast<const char *>(manifest.data()),manifest.size()},planes);
	} catch (const std::exception &error) {return Backend::Error(Backend::ErrorCategory::InvalidData,std::string("OpenGFX atlas load: ")+error.what());}
}
Backend::Result<Frontend::FacilitySurfaceAtlas> AdmitFacilityAtlas(const OpenGfxAtlas &atlas,const Frontend::FacilitySurfaceBindings &bindings,const Scene::MaterialDescriptor &material)
{
	try {
		Need(Scene::ValidateMaterialDescriptor(material) && material.texture && material.palette_texture && material.mode==Scene::MaterialMode::Opaque);
		Need(atlas.manifest_sha256==ManifestHash && Digest({reinterpret_cast<const uint8_t *>(atlas.manifest.data()),atlas.manifest.size()})==ManifestHash);
		const auto decoded=DecodeOpenGfxAtlas(atlas.manifest,{atlas.rgba.bytes,atlas.coverage.bytes,atlas.indices.bytes,atlas.classes.bytes});if(!decoded)return decoded.GetError();
		const auto &verified=decoded.Value();Need(atlas.patches==verified.patches);
		const std::array<const Scene::TextureDescriptor *,4> planes{&atlas.rgba,&atlas.coverage,&atlas.indices,&atlas.classes},expected{&verified.rgba,&verified.coverage,&verified.indices,&verified.classes};
		for(size_t i=0;i<planes.size();++i)Need(planes[i]->width==expected[i]->width && planes[i]->height==expected[i]->height && planes[i]->format==expected[i]->format);
		Frontend::FacilitySurfaceAtlas out;out.material=material;out.manifest_sha256=verified.manifest_sha256;
		for(const auto &[sprite,slots]:bindings)for(const auto &[slot,faces]:slots)for(const auto &name:faces) {
			const auto patch=std::ranges::find(verified.patches,name,&OpenGfxAtlasPatch::id);Need(patch!=verified.patches.end());
			Need(patch->source_namespace=="base_graphics" && patch->source_sprite==sprite && patch->source_variant==0 && patch->draw_mode==Snapshot::IndexedDrawMode::Normal && patch->context=="identity" && !patch->company2);
			const auto &r=patch->atlas_rect;
			for(uint32_t y=r[1];y<r[1]+r[3];++y)for(uint32_t x=r[0];x<r[0]+r[2];++x)Need(verified.coverage.bytes[size_t(y)*verified.coverage.width+x]==255);
			uint8_t climates=0;for(auto climate:patch->climates)climates|=1u<<climate;
			out.patches.emplace(name,Frontend::FacilitySurfacePatch{patch->uv_rect,sprite,climates,true});
		}
		return out;
	} catch(const std::exception &error){return Backend::Error(Backend::ErrorCategory::InvalidData,std::string("native facility atlas admission: ")+error.what());}
}
Backend::Result<OpenGfxAtlasPatch> AdmitGrassAtlas(const OpenGfxAtlas &atlas, const Snapshot::GrassSpriteSource &source, uint64_t expected_source_epoch)
{
	try {
		// Full-file pins from opengfx-8.0.lock.json; names alone never admit a source.
		struct Pin { const char *patch; uint32_t local_id, bytes; const char *sha256; };
		static constexpr std::array<Pin, 4> pins{{
			{"temperate-grass", 3981, 2693610, "f8201e87c7210493aaf525993013dc94dd4b7a801c4bb27df47544786bf8eaa9"},
			{"arctic-grass", 38, 287331, "17cf3be5a9410d6807347a13b5655cf534f3b10f19d1bb7a43080f7c226817ce"},
			{"tropical-grass", 38, 472020, "b9aa39877daccd417ee1b248010bc8891648accf1680d1443f58a8589189238c"},
			{"toyland-grass", 57, 622079, "d01320fdcfc94cf4ef637ec72e892314dc5dc682b949e6957c3fb72cb9385986"},
		}};
		Need(expected_source_epoch && source.source_epoch == expected_source_epoch && source.graphics_epoch && source.climate < pins.size());
		const auto &pin = pins[source.climate];
		Need(source.image == 3981 && source.local_id == pin.local_id && source.palette_id == 0 &&
			source.draw_mode == Snapshot::IndexedDrawMode::Normal && !source.palette_remap && !source.origin_file.empty() &&
			source.origin_bytes && source.origin_bytes->size() == pin.bytes && Digest(*source.origin_bytes) == pin.sha256);
		Need(Digest({reinterpret_cast<const uint8_t *>(atlas.manifest.data()), atlas.manifest.size()}) == ManifestHash);
		const std::array<const Scene::TextureDescriptor *, 4> planes{&atlas.rgba, &atlas.coverage, &atlas.indices, &atlas.classes};
		const auto decoded = DecodeOpenGfxAtlas(atlas.manifest, {planes[0]->bytes, planes[1]->bytes, planes[2]->bytes, planes[3]->bytes});
		if (!decoded) return decoded.GetError();
		const auto &verified = decoded.Value();
		const std::array<const Scene::TextureDescriptor *, 4> expected{&verified.rgba, &verified.coverage, &verified.indices, &verified.classes};
		for (size_t i = 0; i < planes.size(); ++i) Need(planes[i]->width == expected[i]->width && planes[i]->height == expected[i]->height && planes[i]->format == expected[i]->format);
		Need(atlas.patches == verified.patches);
		const auto patch = std::ranges::find(verified.patches, pin.patch, &OpenGfxAtlasPatch::id);
		Need(patch != verified.patches.end() && patch->climates == std::vector<uint8_t>{source.climate} &&
			patch->source_rect == std::array<uint32_t, 4>{25, 11, 16, 8} && patch->surface == "top" &&
			patch->state == "source-full-grass-flat" && patch->draw_mode == Snapshot::IndexedDrawMode::Normal &&
			patch->context == "identity" && !patch->company2);
		return *patch;
	} catch (const std::exception &error) {
		return Backend::Error(Backend::ErrorCategory::InvalidData, std::string("native grass atlas admission: ") + error.what());
	}
}
}
