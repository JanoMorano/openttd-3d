/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../3rdparty/nlohmann/json.hpp"
#include "../video/cocoa/world3d_opengfx_atlas.h"
#include "../world3d/snapshot/openttd_world_source.h"
#include "../world3d/picking/inspection_proxy_scene.h"
#include "../world3d/backend/null_backend.h"
#include "../palette_func.h"
#include "../core/random_func.hpp"
#include "../spritecache.h"
#include "../spriteloader/sprite_file_type.hpp"
#include "../gfxinit.h"
#include "../table/sprites.h"
#include "world3d_v2_info_fixture.h"
#include <CommonCrypto/CommonDigest.h>
#include <filesystem>
#include <fstream>
#include "../safeguards.h"

extern std::string _config_file;
using namespace World3D;
using namespace World3D::Snapshot;
namespace {
std::vector<uint8_t> GrassBytes(const std::filesystem::path &path)
{
	std::ifstream file(path,std::ios::binary);REQUIRE(file.is_open());return {std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
}
std::string GrassHash(std::span<const uint8_t> bytes)
{
	REQUIRE(bytes.size()<=16u*1024u*1024u);std::array<unsigned char,CC_SHA256_DIGEST_LENGTH> digest{};
	CC_SHA256(bytes.data(),static_cast<CC_LONG>(bytes.size()),digest.data());std::string hash;constexpr char hex[]="0123456789abcdef";
	for(const auto byte:digest){hash.push_back(hex[byte>>4]);hash.push_back(hex[byte&15]);}return hash;
}
class GrassPixelEncoder final : public SpriteEncoder {
public:
	uint16_t width=0,height=0;
	std::vector<uint8_t> indices,alpha;
	bool Is32BppSupported() override {return false;}
	Sprite *Encode(SpriteType type,const SpriteLoader::SpriteCollection &collection,SpriteAllocator &allocator) override
	{
		REQUIRE(type==SpriteType::Normal);const auto &source=collection[ZoomLevel::Normal];
		REQUIRE(source.colours==SpriteComponent::Palette);
		this->width=source.width;this->height=source.height;const size_t count=size_t(source.width)*source.height;
		REQUIRE(source.data);REQUIRE(count<=4u*1024u*1024u);
		auto *result=allocator.Allocate<Sprite>(sizeof(Sprite)+count);result->width=source.width;result->height=source.height;result->x_offs=source.x_offs;result->y_offs=source.y_offs;
		for(size_t i=0;i<count;++i){this->indices.push_back(source.data[i].m);this->alpha.push_back(source.data[i].a);result->data[i]=std::byte(source.data[i].m);}return result;
	}
};
}
TEST_CASE("W44-009 lighthouse atlas crops match actual native spr2602 pixels read-only", "[.native-lighthouse-pixels]")
{
	namespace fs=std::filesystem;const auto workspace=fs::canonical(fs::path(__FILE__).parent_path().parent_path().parent_path());
	const char *temporary=std::getenv("TMPDIR");REQUIRE(temporary);const auto config=fs::path(temporary)/"lighthouse-pixels-missing.cfg";REQUIRE_FALSE(fs::exists(config));AutoRestoreBackup config_restore(_config_file,config.string());
	const auto textures=workspace/"assets/world3d/v2/textures";const auto manifest=GrassBytes(textures/"source-manifest.json");std::array<std::vector<uint8_t>,4> planes;const std::array names{"base.rgba8","base.coverage.r8","base.palette-index.r8","base.palette-class.r8"};for(size_t i=0;i<4;++i)planes[i]=GrassBytes(textures/names[i]);
	const auto decoded=DecodeOpenGfxAtlas({reinterpret_cast<const char *>(manifest.data()),manifest.size()},{planes[0],planes[1],planes[2],planes[3]});REQUIRE(decoded);const auto &atlas=decoded.Value();
	REQUIRE(atlas.manifest_sha256=="602e307bcb5e023cbb39f446aedfa907705c7c78ab18b025088eea99b1d76b77");
	InfoFixture fixture;REQUIRE(VideoDriver::GetInstance()->GetName()=="null");REQUIRE(_valid_searchpaths==std::vector<Searchpath>{Searchpath::BinaryDir});const auto before=InfoMapBytes();
	const auto *origin=GetOriginFile(2602);REQUIRE(origin);CHECK_FALSE(origin->NeedsPaletteRemap());const auto fullpath=FioFindFullPath(Subdirectory::Baseset,origin->GetFilename());REQUIRE_FALSE(fullpath.empty());
	const auto lock=nlohmann::json::parse(GrassBytes(workspace/"tools/world3d/opengfx-8.0.lock.json"));const auto &files=lock.at("files");const auto pin=std::find_if(files.begin(),files.end(),[](const auto &p){return p.at("path")=="ogfx1_base.grf";});REQUIRE(pin!=files.end());const auto native=GrassBytes(fullpath);CHECK(native.size()==pin->at("bytes").get<size_t>());CHECK(GrassHash(native)==pin->at("sha256").get<std::string>());
	GrassPixelEncoder encoder;UniquePtrSpriteAllocator allocator;REQUIRE(GetRawSprite(2602,SpriteType::Normal,&allocator,&encoder)!=nullptr);REQUIRE(encoder.width==41);REQUIRE(encoder.height==61);
	unsigned patches=0,pixels=0;for(const auto &patch:atlas.patches)if(patch.id.starts_with("object-shared-lighthouse-")) {
		CAPTURE(patch.id);REQUIRE(patch.source_sprite==2602);REQUIRE(patch.source_variant==0);REQUIRE(patch.source_rect[0]>=706);REQUIRE(patch.source_rect[1]>=3976);const auto &r=patch.source_rect;const auto x0=r[0]-706,y0=r[1]-3976;REQUIRE(x0+r[2]<=encoder.width);REQUIRE(y0+r[3]<=encoder.height);
		for(size_t y=0;y<r[3];++y)for(size_t x=0;x<r[2];++x){const auto source=(y0+y)*encoder.width+x0+x,packed=(patch.atlas_rect[1]+y)*atlas.indices.width+patch.atlas_rect[0]+x;CHECK(encoder.indices[source]==atlas.indices.bytes[packed]);CHECK(encoder.alpha[source]==atlas.coverage.bytes[packed]);++pixels;}++patches;
	}
	CHECK(patches==5);CHECK(pixels==161);CHECK(InfoMapBytes()==before);
	if(const char *export_path=std::getenv("WORLD3D_LIGHTHOUSE_EXPORT")) {
		const std::array random_before{_random.state[0],_random.state[1],_interactive_random.state[0],_interactive_random.state[1]};
		const fs::path output(export_path);REQUIRE(output.is_absolute());REQUIRE(fs::canonical(output.parent_path()).string().starts_with((workspace/"build/v2").string()+"/"));REQUIRE_FALSE(fs::exists(output));
		Snapshot::WorldSnapshot root;root.world_epoch=root.revision=1;root.width=root.height=16;root.presentation=std::make_shared<const Snapshot::PresentationState>();
		Snapshot::StructureRecord object{{RenderObjectCategory::Object,7,1},8,8,Snapshot::StructureClass::Object,1,0,1,1};object.owner=16;
		Snapshot::TerrainRecord tile{{RenderObjectCategory::Tile,136,1},8,8};tile.tile_class=Snapshot::TileClass::Object;
		auto chunks=std::make_shared<Snapshot::ChunkDomainsMap>();auto &chunk=(*chunks)[{0,0}];chunk.terrain=std::make_shared<const std::vector<Snapshot::TerrainRecord>>(std::vector{tile});chunk.structures=std::make_shared<const std::vector<Snapshot::StructureRecord>>(std::vector{object});root.chunks=chunks;
		const auto bytes=GrassBytes(workspace/"assets/world3d/v2/structures/objects.vox.json");const auto art=Frontend::ReadObjectAppearance({reinterpret_cast<const char *>(bytes.data()),bytes.size()});REQUIRE(art);
		Frontend::ObjectPalette companies;companies.fill({1,1,1,1});Backend::NullRenderBackend backend;REQUIRE(backend.Initialize({64,64,64,64}));
		const auto indices=backend.Textures()->Create(atlas.indices,false);REQUIRE(indices);
		Scene::TextureDescriptor palette{256,1,Scene::TextureFormat::RGBA8_sRGB,std::vector<uint8_t>(1024)};
		for(size_t i=0;i<256;++i){const auto &c=_cur_palette.palette[i];palette.bytes[4*i]=c.r;palette.bytes[4*i+1]=c.g;palette.bytes[4*i+2]=c.b;palette.bytes[4*i+3]=i?255:0;}
		const auto lut=backend.Textures()->Create(palette,true);REQUIRE(lut);Scene::MaterialDescriptor descriptor;descriptor.texture=indices.Value();descriptor.palette_texture=lut.Value();descriptor.roughness=1;
		const auto carrier=AdmitFacilityAtlas(atlas,art.Value().surfaces,descriptor);REQUIRE(carrier);
		Picking::InspectionProxyScene scene(backend,false,{},{},{},{},{},art.Value(),{},std::make_shared<const Frontend::FacilitySurfaceAtlas>(carrier.Value()));
		REQUIRE(scene.Update(std::make_shared<const Snapshot::WorldSnapshot>(root),false,{},&companies));const auto views=scene.View();const auto body=std::ranges::find_if(views,[&](const auto &v){return v.actor.key==object.key;});REQUIRE(body!=views.end());REQUIRE(body->actor.geometry);
		const auto instance=backend.Objects()->Info(body->object);REQUIRE(instance);const auto material=backend.Materials()->Info(instance.Value().material);REQUIRE(material);CHECK(material.Value().descriptor.texture==indices.Value());CHECK(material.Value().descriptor.palette_texture==lut.Value());
		const auto &mesh=*body->actor.geometry;REQUIRE(Scene::ValidateMeshDescriptor(mesh));const auto generated=Frontend::BuildVoxelObjects(root,art.Value(),companies);REQUIRE(generated);const auto upper=std::ranges::find(*generated,object.key,&Frontend::FacilityModel::key);REQUIRE(upper!=generated->end());
		const auto bound=Frontend::BindFacilitySurfaces(*upper,art.Value().surfaces.at(2602),carrier.Value(),0);REQUIRE(bound);CHECK(mesh.indices==bound->indices);CHECK(mesh.uv0==bound->uv0);CHECK(mesh.colours==bound->colours);REQUIRE(mesh.positions.size()==bound->positions.size());for(size_t i=0;i<mesh.positions.size();++i){CHECK(mesh.positions[i].x==bound->positions[i].x);CHECK(mesh.positions[i].y==bound->positions[i].y);CHECK(mesh.positions[i].z==bound->positions[i].z);}
		using Json=nlohmann::json;Json positions=Json::array(),normals=Json::array();for(const auto p:mesh.positions)positions.push_back({p.x,p.y,p.z});for(const auto n:mesh.normals)normals.push_back({n.x,n.y,n.z});
		Json exported{{"version",1},{"scope","Production scene output in a synthetic known-state fixture; native spr2602 pixels verified separately in this same process"},{"manifest_sha256",atlas.manifest_sha256},{"key",{uint8_t(object.key.category),object.key.authoritative_id,object.key.generation}},{"positions",positions},{"normals",normals},{"uv0",mesh.uv0},{"colours",mesh.colours},{"company_mask",mesh.company_mask},{"indices",mesh.indices},{"bounds",{{mesh.bounds.min.x,mesh.bounds.min.y,mesh.bounds.min.z},{mesh.bounds.max.x,mesh.bounds.max.y,mesh.bounds.max.z}}},{"atlas_width",atlas.indices.width},{"atlas_height",atlas.indices.height},{"indices_sha256",GrassHash(atlas.indices.bytes)},{"palette",palette.bytes}};
		exported["source_sprite"]=2602;exported["tangents"]=mesh.tangents;
		REQUIRE_FALSE(fs::exists(output.parent_path()/"indices.r8"));std::ofstream index_file(output.parent_path()/"indices.r8",std::ios::binary);REQUIRE(index_file);index_file.write(reinterpret_cast<const char *>(atlas.indices.bytes.data()),atlas.indices.bytes.size());REQUIRE(index_file.good());index_file.close();std::ofstream report(output);REQUIRE(report);report<<exported.dump()<<'\n';REQUIRE(report.good());
		REQUIRE(scene.Clear());REQUIRE(backend.Textures()->Destroy(indices.Value()));REQUIRE(backend.Textures()->Destroy(lut.Value()));REQUIRE(backend.Shutdown());CHECK(InfoMapBytes()==before);
		CHECK((std::array{_random.state[0],_random.state[1],_interactive_random.state[0],_interactive_random.state[1]}==random_before));
	}
}
TEST_CASE("W44-008 native grass pixels match pinned packaged atlas in four climates", "[.native-grass-pixels]")
{
	namespace fs=std::filesystem;
	const auto workspace=fs::canonical(fs::path(__FILE__).parent_path().parent_path().parent_path());
	const char *temporary=std::getenv("TMPDIR"),*binary=std::getenv("WORLD3D_INSPECTION_BINARY_DIR"),*save=std::getenv("WORLD3D_INSPECTION_SAVE");
	REQUIRE(temporary);REQUIRE(binary);REQUIRE(save);
	const auto inside=[](const fs::path &parent,const fs::path &child){const auto relative=child.lexically_relative(parent);return !relative.empty() && !relative.is_absolute() && *relative.begin()!="..";};
	const auto scratch=fs::canonical(temporary),resources=fs::canonical(binary);
	REQUIRE(inside(workspace/"build/v2",scratch));REQUIRE(inside(workspace,resources));REQUIRE(inside(workspace,fs::canonical(save)));
	REQUIRE(resources.filename()=="Resources");PackageRootResolver package;std::string error;
	REQUIRE(PackageRootResolver::FromExecutable((resources.parent_path()/"MacOS/openttd").string(),package,error));
	const auto lock_bytes=GrassBytes(workspace/"tools/world3d/opengfx-8.0.lock.json");const auto lock=nlohmann::json::parse(lock_bytes);
	REQUIRE(lock.at("version")=="8.0");REQUIRE(lock.at("descriptor_version")==9499);
	const std::array<const char *,4> names{"ogfx1_base.grf","ogfxc_arctic.grf","ogfxh_tropical.grf","ogfxt_toyland.grf"};
	const std::array<const char *,4> patches{"temperate-grass","arctic-grass","tropical-grass","toyland-grass"};
	const std::array<uint32_t,4> local_ids{3981,38,38,57};std::array<fs::path,4> grfs;
	for(size_t climate=0;climate<4;++climate) {
		CAPTURE(climate);const auto &pins=lock.at("files");const auto pin=std::find_if(pins.begin(),pins.end(),[&](const auto &p){return p.at("path")==names[climate];});REQUIRE(pin!=pins.end());
		REQUIRE(package.Resolve(std::string("Resources/baseset/")+names[climate],grfs[climate],error));const auto bytes=GrassBytes(grfs[climate]);
		REQUIRE(bytes.size()==pin->at("bytes").get<size_t>());REQUIRE(GrassHash(bytes)==pin->at("sha256").get<std::string>());
	}
	const auto loaded=LoadOpenGfxAtlas(package);REQUIRE(loaded);const auto &atlas=loaded.Value();
	const auto config=scratch/"native-grass-pixels-missing.cfg";REQUIRE_FALSE(fs::exists(config));
	AutoRestoreBackup config_restore(_config_file,config.string());AutoRestoreBackup game_restore(_settings_game);AutoRestoreBackup newgame_restore(_settings_newgame);
	InfoFixture fixture;REQUIRE(VideoDriver::GetInstance()->GetName()=="null");REQUIRE(_valid_searchpaths==std::vector<Searchpath>{Searchpath::BinaryDir});
	const auto root=LatestTickSnapshot();REQUIRE(root);REQUIRE(root->chunks);SourceCaptureContext context;context.revision=root->source_revision;RenderObjectKey grass;
	for(const auto &[address,chunk]:*root->chunks)for(const auto &tile:*chunk.terrain)if(tile.tile_class==TileClass::Clear && tile.ground==GroundClass::Grass && tile.density==3 && !tile.snow && !tile.slope)grass=tile.key;
	REQUIRE(grass.IsValid());context.generations[{grass.category,grass.authoritative_id}]=grass.generation;const auto before=InfoMapBytes();
	// Sole package search and resolved origin prove this fixture, not general runtime atlas admission.
	for(uint8_t climate=0;climate<4;++climate) {
		CAPTURE(climate);_settings_game.game_creation.landscape=static_cast<LandscapeType>(climate);GfxLoadSprites();
		context.indexed_source_stamp=CurrentIndexedSourceStamp();REQUIRE(context.indexed_source_stamp.graphics_ready);REQUIRE(context.indexed_source_stamp.source_epoch==0);context.indexed_source_epoch=UINT64_MAX;
		const auto captured=OpenTTDWorldSource(context).CaptureFlatGrassSource(grass);REQUIRE(captured);const auto &source=captured.Value();
		REQUIRE(source.image==SPR_FLAT_GRASS_TILE);REQUIRE(source.local_id==local_ids[climate]);REQUIRE(source.climate==climate);REQUIRE_FALSE(source.palette_remap);
		REQUIRE(source.palette.draw_mode==IndexedDrawMode::Normal);REQUIRE(source.palette.palette_id==PAL_NONE);
		const auto origin=FioFindFullPath(Subdirectory::Baseset,source.origin_file);REQUIRE_FALSE(origin.empty());REQUIRE(fs::canonical(origin)==fs::canonical(grfs[climate]));
		const auto patch=std::find_if(atlas.patches.begin(),atlas.patches.end(),[&](const auto &p){return p.id==patches[climate];});REQUIRE(patch!=atlas.patches.end());
		REQUIRE(patch->climates==std::vector<uint8_t>{climate});REQUIRE(patch->surface=="top");REQUIRE(patch->state=="source-full-grass-flat");REQUIRE(patch->draw_mode==IndexedDrawMode::Normal);
		REQUIRE(patch->source_rect==std::array<uint32_t,4>{25,11,16,8});REQUIRE(patch->atlas_rect[2]==16);REQUIRE(patch->atlas_rect[3]==8);
		GrassPixelEncoder encoder;UniquePtrSpriteAllocator allocator;
		REQUIRE(GetRawSprite(SPR_FLAT_GRASS_TILE,SpriteType::Normal,&allocator,&encoder)!=nullptr);
		REQUIRE(encoder.width==64);REQUIRE(encoder.height==31);REQUIRE(encoder.indices.size()==64*31);REQUIRE(encoder.alpha.size()==64*31);
		// PNG crop25,11 minus the declared sprite origin1,1 is native offset24,10.
		for(size_t y=0;y<8;++y)for(size_t x=0;x<16;++x) {
			CAPTURE(x,y);const size_t native=(10+y)*64+24+x,packed=(patch->atlas_rect[1]+y)*atlas.indices.width+patch->atlas_rect[0]+x;
			CHECK(encoder.indices[native]==atlas.indices.bytes.at(packed));CHECK(encoder.alpha[native]==atlas.coverage.bytes.at(packed));
		}
		CHECK(CurrentIndexedSourceStamp()==context.indexed_source_stamp);
		const auto position = GetOriginFile(SPR_FLAT_GRASS_TILE)->GetPos();
		const auto shared = OpenTTDWorldSource(context).ReadGrassSpriteSource(); REQUIRE(shared); REQUIRE(shared->origin_bytes);
		CHECK(GetOriginFile(SPR_FLAT_GRASS_TILE)->GetPos() == position);
		CHECK(*shared->origin_bytes == GrassBytes(grfs[climate]));
		const auto admitted = AdmitGrassAtlas(atlas, *shared, UINT64_MAX); REQUIRE(admitted);
		CHECK(admitted.Value().id == patches[climate]); CHECK(admitted.Value().uv_rect == patch->uv_rect);
		CHECK_FALSE(AdmitGrassAtlas(atlas, *shared, UINT64_MAX - 1));
		auto bad = *shared; bad.local_id++; CHECK_FALSE(AdmitGrassAtlas(atlas, bad, UINT64_MAX));
		bad = *shared; bad.image++; CHECK_FALSE(AdmitGrassAtlas(atlas, bad, UINT64_MAX));
		bad = *shared; bad.climate = (climate + 1) % 4; CHECK_FALSE(AdmitGrassAtlas(atlas, bad, UINT64_MAX));
		bad = *shared; bad.palette_remap = true; CHECK_FALSE(AdmitGrassAtlas(atlas, bad, UINT64_MAX));
		bad = *shared; bad.palette_id = 1; CHECK_FALSE(AdmitGrassAtlas(atlas, bad, UINT64_MAX));
		bad = *shared; bad.draw_mode = IndexedDrawMode::ColourRemap; CHECK_FALSE(AdmitGrassAtlas(atlas, bad, UINT64_MAX));
		bad = *shared; bad.origin_bytes.reset(); CHECK_FALSE(AdmitGrassAtlas(atlas, bad, UINT64_MAX));
		auto corrupt = *shared->origin_bytes; corrupt.back() ^= 1;
		bad.origin_bytes = std::make_shared<const std::vector<uint8_t>>(std::move(corrupt));
		CHECK_FALSE(AdmitGrassAtlas(atlas, bad, UINT64_MAX));
		auto changed_atlas = atlas;
		const auto changed_patch = std::ranges::find(changed_atlas.patches, patches[climate], &OpenGfxAtlasPatch::id);
		changed_patch->source_rect[0]++; CHECK_FALSE(AdmitGrassAtlas(changed_atlas, *shared, UINT64_MAX));
		changed_atlas = atlas; changed_atlas.indices.bytes[0] ^= 1;
		CHECK_FALSE(AdmitGrassAtlas(changed_atlas, *shared, UINT64_MAX));
	}
	CHECK(InfoMapBytes()==before);
}
