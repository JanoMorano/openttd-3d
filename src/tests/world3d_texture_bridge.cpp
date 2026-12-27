/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../video/cocoa/world3d_texture_bridge_codec.h"
#include "../video/cocoa/world3d_indexed_material_bridge_codec.h"
#include <cstddef>
#include <limits>
#include <type_traits>
#include "../safeguards.h"

using namespace World3D::Backend;
using namespace World3D::Scene;

/* C3a pure transport seam. ToWire borrows descriptor.bytes synchronously;
 * CopyFromWire returns owned TextureDescriptor bytes or InvalidData. These
 * tests pass only genuine live source storage, never bogus nonnull pointers.
 */
static_assert(sizeof(W3DBridgeApiV1) == 80);
static_assert(sizeof(W3DBridgeMaterialDescriptor) == 64);
static_assert(sizeof(W3DBridgeMaterialApiV1) == 24);
static_assert(sizeof(W3DBridgeTextureDescriptor) == 48 && alignof(W3DBridgeTextureDescriptor) == 8);
static_assert(sizeof(W3DBridgeTextureApiV1) == 40);
static_assert(std::is_standard_layout_v<W3DBridgeTextureDescriptor> && std::is_trivial_v<W3DBridgeTextureDescriptor>);
static_assert(offsetof(W3DBridgeTextureDescriptor, size) == 0 && offsetof(W3DBridgeTextureDescriptor, version) == 4);
static_assert(offsetof(W3DBridgeTextureDescriptor, generation) == 8 && offsetof(W3DBridgeTextureDescriptor, width) == 16);
static_assert(offsetof(W3DBridgeTextureDescriptor, height) == 20 && offsetof(W3DBridgeTextureDescriptor, format) == 24);
static_assert(offsetof(W3DBridgeTextureDescriptor, reserved) == 28 && offsetof(W3DBridgeTextureDescriptor, byte_count) == 32);
static_assert(offsetof(W3DBridgeTextureDescriptor, pixels) == 40);

TEST_CASE("W44-008 texture bridge codec preserves exact RGBA and R8 wire bytes")
{
	TextureDescriptor source;
	uint32_t expected_format = 0;
	SECTION("RGBA8 sRGB") { source = {2, 1, TextureFormat::RGBA8_sRGB, {1, 2, 3, 4, 5, 6, 7, 8}}; expected_format = 0; }
	SECTION("R8 UNorm") { source = {2, 2, TextureFormat::R8_UNorm, {0, 80, 198, 254}}; expected_format = 1; }
	const auto expected = source.bytes;
	const auto wire = World3DTextureToWire(source, 7);
	CHECK(wire.size == 48); CHECK(wire.version == 1); CHECK(wire.generation == 7);
	CHECK(wire.width == 2); CHECK(wire.height == source.height);
	CHECK(wire.format == expected_format); CHECK(wire.reserved == 0);
	CHECK(wire.byte_count == expected.size());
	CHECK(wire.pixels == static_cast<uint64_t>(reinterpret_cast<uintptr_t>(source.bytes.data())));
	auto copied = World3DCopyTextureFromWire(wire, 7); REQUIRE(copied);
	CHECK(copied.Value().width == 2); CHECK(copied.Value().height == source.height);
	CHECK(copied.Value().format == source.format); CHECK(copied.Value().bytes == expected);
	source.bytes.front() ^= 255;
	CHECK(copied.Value().bytes.front() == expected.front());
	copied.Value().bytes.back() ^= 255;
	CHECK(source.bytes.back() == expected.back());
}

TEST_CASE("W44-008 texture bridge codec rejects malformed metadata before copying")
{
	const TextureDescriptor source{2, 1, TextureFormat::RGBA8_sRGB, {1, 2, 3, 4, 5, 6, 7, 8}};
	auto wire = World3DTextureToWire(source, 7);
	uint64_t current_generation = 7;
	SECTION("short descriptor") { --wire.size; }
	SECTION("oversized descriptor") { ++wire.size; }
	SECTION("zero version") { wire.version = 0; }
	SECTION("unknown version") { wire.version = 2; }
	SECTION("reserved bits") { wire.reserved = 1; }
	SECTION("unknown format") { wire.format = 3; }
	SECTION("truncated enum format") { wire.format = 255; }
	SECTION("zero width") { wire.width = 0; }
	SECTION("zero height") { wire.height = 0; }
	SECTION("short tight bytes") { --wire.byte_count; }
	SECTION("extra tight bytes") { ++wire.byte_count; }
	SECTION("null borrowed pointer") { wire.pixels = 0; }
	SECTION("zero source generation") { wire.generation = 0; }
	SECTION("zero current generation") { current_generation = 0; }
	SECTION("stale source generation") { wire.generation = 6; }
	SECTION("different current generation") { current_generation = 8; }
	SECTION("byte count overflow") { wire.byte_count = std::numeric_limits<uint64_t>::max(); }
	SECTION("RGBA dimension multiplication overflow") {
		wire.width = wire.height = std::numeric_limits<uint32_t>::max();
		// Wrapped low64 bits of (2^32-1)^2*4 must not become an accepted size.
		wire.byte_count = UINT64_C(18446744039349813252);
	}
	const auto copied = World3DCopyTextureFromWire(wire, current_generation);
	REQUIRE_FALSE(copied);
	CHECK(copied.GetError().Category() == ErrorCategory::InvalidData);
	CHECK((source.bytes == std::vector<uint8_t>{1, 2, 3, 4, 5, 6, 7, 8}));
}

static_assert(sizeof(W3DBridgeIndexedMaterialDescriptor)==88 && alignof(W3DBridgeIndexedMaterialDescriptor)==8);
static_assert(sizeof(W3DBridgeIndexedMaterialApiV1)==16);
static_assert(std::is_standard_layout_v<W3DBridgeIndexedMaterialDescriptor> && std::is_trivial_v<W3DBridgeIndexedMaterialDescriptor>);
static_assert(offsetof(W3DBridgeIndexedMaterialDescriptor,material)==0);
static_assert(offsetof(W3DBridgeIndexedMaterialDescriptor,palette_texture)==64);
static_assert(offsetof(W3DBridgeIndexedMaterialDescriptor,index_native_token)==72);
static_assert(offsetof(W3DBridgeIndexedMaterialDescriptor,palette_native_token)==80);
static_assert(offsetof(W3DBridgeIndexedMaterialApiV1,create_indexed_material)==8);

namespace {
MaterialDescriptor IndexedBridgeMaterial()
{
	MaterialDescriptor material;material.texture=TextureHandle::FromValue(UINT64_C(0x12345678fedcba98));material.palette_texture=TextureHandle::FromValue(UINT64_C(0x9abcdef001234567));
	material.base_colour={.1f,.2f,.3f,.4f};material.roughness=.7f;material.metalness=.6f;material.alpha_cutoff=.25f;return material;
}
}

TEST_CASE("W44-008 indexed material bridge preserves Core handles native tokens and all material fields")
{
	constexpr uint64_t generation=UINT64_C(0x1122334455667788),index_token=UINT64_C(0x0102030405060708),palette_token=UINT64_C(0xfedcba9876543210);
	for(uint32_t mode=0;mode<4;++mode)for(uint32_t flags=0;flags<128;++flags){
		auto source=IndexedBridgeMaterial();source.mode=static_cast<MaterialMode>(mode);source.double_sided=(flags&1)!=0;source.cast_shadows=(flags&2)!=0;source.receive_shadows=(flags&4)!=0;source.own_light=(flags&8)!=0;source.sky_cloud=(flags&16)!=0;source.cloud_shadow=(flags&32)!=0;source.water_shine=(flags&64)!=0;
		auto wire=World3DIndexedMaterialToWire(source,generation,index_token,palette_token);
		CHECK(wire.material.size==88);CHECK(wire.material.version==1);CHECK(wire.material.generation==generation);CHECK(wire.material.reserved==0);CHECK(wire.material.mode==mode);CHECK(wire.material.flags==flags);
		CHECK(wire.material.texture==UINT64_C(0x12345678fedcba98));CHECK(wire.palette_texture==UINT64_C(0x9abcdef001234567));CHECK(wire.index_native_token==index_token);CHECK(wire.palette_native_token==palette_token);CHECK(wire.material.texture!=wire.index_native_token);CHECK(wire.palette_texture!=wire.palette_native_token);
		const auto decoded=World3DCopyIndexedMaterialFromWire(wire,generation);REQUIRE(decoded);const auto &value=decoded.Value();const auto &material=value.descriptor;
		CHECK(material.texture==source.texture);CHECK(material.palette_texture==source.palette_texture);CHECK(value.index_token==index_token);CHECK(value.palette_token==palette_token);CHECK(material.mode==source.mode);CHECK(material.base_colour==source.base_colour);CHECK(material.roughness==.7f);CHECK(material.metalness==.6f);CHECK(material.alpha_cutoff==.25f);CHECK(material.double_sided==source.double_sided);CHECK(material.cast_shadows==source.cast_shadows);CHECK(material.receive_shadows==source.receive_shadows);CHECK(material.sky_cloud==source.sky_cloud);CHECK(material.cloud_shadow==source.cloud_shadow);CHECK(material.water_shine==source.water_shine);
		for(unsigned channel=0;channel<4;++channel)CHECK(wire.material.base_colour[channel]==source.base_colour[channel]);CHECK(wire.material.roughness==source.roughness);CHECK(wire.material.metalness==source.metalness);CHECK(wire.material.alpha_cutoff==source.alpha_cutoff);
		wire.material.base_colour[0]=.9f;wire.material.texture=0;wire.palette_native_token=0;source.palette_texture={};CHECK(material.base_colour[0]==.1f);CHECK(material.texture.Value()==UINT64_C(0x12345678fedcba98));CHECK(material.palette_texture.Value()==UINT64_C(0x9abcdef001234567));CHECK(value.palette_token==palette_token);
	}
}

TEST_CASE("W44-008 indexed material bridge rejects malformed headers pair and token metadata")
{
	auto wire=World3DIndexedMaterialToWire(IndexedBridgeMaterial(),7,101,202);uint64_t generation=7;
	SECTION("legacy material size is not indexed size"){wire.material.size=64;}
	SECTION("short size"){wire.material.size=87;}
	SECTION("oversized"){wire.material.size=89;}
	SECTION("zero version"){wire.material.version=0;}
	SECTION("unknown version"){wire.material.version=2;}
	SECTION("zero wire generation"){wire.material.generation=0;}
	SECTION("zero current generation"){generation=0;}
	SECTION("stale wire generation"){wire.material.generation=6;}
	SECTION("wrong current generation"){generation=8;}
	SECTION("unknown mode"){wire.material.mode=4;}
	SECTION("wide mode must not narrow to Opaque"){wire.material.mode=256;}
	SECTION("unknown flags"){wire.material.flags=128;}
	SECTION("wide flags"){wire.material.flags=UINT32_MAX;}
	SECTION("reserved"){wire.material.reserved=1;}
	SECTION("missing Core index"){wire.material.texture=0;}
	SECTION("missing Core palette"){wire.palette_texture=0;}
	SECTION("zero native index"){wire.index_native_token=0;}
	SECTION("zero native palette"){wire.palette_native_token=0;}
	const auto decoded=World3DCopyIndexedMaterialFromWire(wire,generation);REQUIRE_FALSE(decoded);CHECK(decoded.GetError().Category()==ErrorCategory::InvalidData);
}

TEST_CASE("W44-008 indexed material bridge rejects nonfinite and unnormalized scalar channels")
{
	for(unsigned field=0;field<7;++field)for(const float invalid:{-.01f,1.01f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity()}){
		CAPTURE(field,invalid);auto wire=World3DIndexedMaterialToWire(IndexedBridgeMaterial(),7,101,202);
		const std::array<float *,7> fields{&wire.material.base_colour[0],&wire.material.base_colour[1],&wire.material.base_colour[2],&wire.material.base_colour[3],&wire.material.roughness,&wire.material.metalness,&wire.material.alpha_cutoff};*fields[field]=invalid;
		const auto decoded=World3DCopyIndexedMaterialFromWire(wire,7);REQUIRE_FALSE(decoded);CHECK(decoded.GetError().Category()==ErrorCategory::InvalidData);
	}
}

static_assert(sizeof(W3DBridgeIndexedCoverageDescriptor)==48 && alignof(W3DBridgeIndexedCoverageDescriptor)==8);
static_assert(sizeof(W3DBridgeIndexedCoverageApiV1)==16);
static_assert(std::is_standard_layout_v<W3DBridgeIndexedCoverageDescriptor> && std::is_trivial_v<W3DBridgeIndexedCoverageDescriptor>);
static_assert(offsetof(W3DBridgeIndexedCoverageDescriptor,size)==0 && offsetof(W3DBridgeIndexedCoverageDescriptor,version)==4);
static_assert(offsetof(W3DBridgeIndexedCoverageDescriptor,generation)==8 && offsetof(W3DBridgeIndexedCoverageDescriptor,material)==16);
static_assert(offsetof(W3DBridgeIndexedCoverageDescriptor,source_epoch)==24 && offsetof(W3DBridgeIndexedCoverageDescriptor,palette_revision)==32);
static_assert(offsetof(W3DBridgeIndexedCoverageDescriptor,remap_revision)==40);
static_assert(offsetof(W3DBridgeIndexedCoverageApiV1,publish_coverage)==8);

TEST_CASE("W44-008 indexed coverage bridge preserves independent lifetime and revision values")
{
	constexpr uint64_t generation=UINT64_C(0x123456789abcdef0),material=UINT64_C(0xfedcba9876543210),source_epoch=UINT64_C(0x8877665544332211);
	for(const auto revisions:{std::array<uint64_t,2>{0,0},std::array<uint64_t,2>{UINT64_C(0x1020304050607080),UINT64_C(0x9080706050403020)}}){
		auto wire=World3DIndexedCoverageToWire(generation,material,source_epoch,revisions[0],revisions[1]);
		CHECK(wire.size==48);CHECK(wire.version==1);CHECK(wire.generation==generation);CHECK(wire.material==material);
		CHECK(wire.source_epoch==source_epoch);CHECK(wire.source_epoch!=wire.generation);CHECK(wire.palette_revision==revisions[0]);CHECK(wire.remap_revision==revisions[1]);
		const auto decoded=World3DCopyIndexedCoverageFromWire(wire,generation);REQUIRE(decoded);
		const auto &value=decoded.Value();CHECK(value.material==material);CHECK(value.source_epoch==source_epoch);CHECK(value.palette_revision==revisions[0]);CHECK(value.remap_revision==revisions[1]);
		wire.material=0;wire.source_epoch=0;wire.palette_revision=1;wire.remap_revision=1;
		CHECK(value.material==material);CHECK(value.source_epoch==source_epoch);CHECK(value.palette_revision==revisions[0]);CHECK(value.remap_revision==revisions[1]);
	}
}

TEST_CASE("W44-008 indexed coverage bridge rejects malformed publication metadata")
{
	auto wire=World3DIndexedCoverageToWire(7,101,23,0,0);uint64_t generation=7;
	SECTION("short size"){--wire.size;}
	SECTION("oversized descriptor"){++wire.size;}
	SECTION("zero version"){wire.version=0;}
	SECTION("unknown version"){wire.version=2;}
	SECTION("zero wire generation"){wire.generation=0;}
	SECTION("zero current generation"){generation=0;}
	SECTION("stale wire generation"){wire.generation=6;}
	SECTION("different current generation"){generation=8;}
	SECTION("source epoch cannot substitute for backend generation"){generation=wire.source_epoch;}
	SECTION("missing native material"){wire.material=0;}
	SECTION("missing native source epoch"){wire.source_epoch=0;}
	const auto decoded=World3DCopyIndexedCoverageFromWire(wire,generation);REQUIRE_FALSE(decoded);CHECK(decoded.GetError().Category()==ErrorCategory::InvalidData);
}
