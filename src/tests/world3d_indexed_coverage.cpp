/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../world3d/scene/indexed_coverage.h"
#include "../safeguards.h"
using namespace World3D;
using namespace World3D::Scene;

TEST_CASE("W44-008 indexed coverage owns all native alpha entries and immutable revisions")
{
	TextureDescriptor indices{256,1,TextureFormat::R8_UNorm,{}};
	IndexedPaletteLut lut;lut.source_epoch=19;
	for(unsigned i=0;i<256;++i){indices.bytes.push_back(uint8_t(i));lut.rgba[4*i+3]=uint8_t(i^0x5a);}
	lut.rgba[3]=255;lut.rgba[4*198+3]=0; // Source0 and an ordinary remap-to0 are independent holes.
	MaterialDescriptor material;
	const auto created=CreateIndexedCoverage(indices,lut,material);REQUIRE(created);const auto &coverage=created.Value();
	CHECK(coverage.lut.source_epoch==19);CHECK(coverage.lut.palette_revision==0);CHECK(coverage.lut.remap_revision==0);
	for(unsigned i=0;i<256;++i){CAPTURE(i);const auto alpha=SampleIndexedAlpha(coverage,{(i+.5f)/256,.5f});REQUIRE(alpha);CHECK(alpha.Value()==(i==0 || i==198?0:uint8_t(i^0x5a)));}
	indices.bytes[17]=0;lut.rgba[4*17+3]=0;lut.palette_revision=7;lut.remap_revision=11;
	const auto newer=CreateIndexedCoverage(indices,lut,material);REQUIRE(newer);
	CHECK(SampleIndexedAlpha(coverage,{17.5f/256,.5f}).Value()==uint8_t(17^0x5a));
	CHECK(SampleIndexedAlpha(newer.Value(),{17.5f/256,.5f}).Value()==0);
	CHECK(coverage.indices.bytes[17]==17);CHECK(coverage.lut.palette_revision==0);CHECK(coverage.lut.remap_revision==0);
	CHECK(newer.Value().lut.palette_revision==7);CHECK(newer.Value().lut.remap_revision==11);
}

TEST_CASE("W44-008 indexed coverage samples nearest clamped UV and rejects invalid owned inputs")
{
	TextureDescriptor indices{2,2,TextureFormat::R8_UNorm,{1,2,3,4}};
	IndexedPaletteLut lut;lut.source_epoch=42;lut.rgba[7]=11;lut.rgba[11]=22;lut.rgba[15]=33;lut.rgba[19]=44;
	MaterialDescriptor material;const auto created=CreateIndexedCoverage(indices,lut,material);REQUIRE(created);
	struct Sample {std::array<float,2> uv;uint8_t alpha;};
	for(const auto &s:std::array<Sample,10>{{{{0,0},11},{{.499f,.499f},11},{{.5f,0},22},{{1,0},22},{{0,.5f},33},{{.5f,.5f},44},{{1,1},44},{{-10,-3},11},{{9,-3},22},{{-3,9},33}}}){
		const auto alpha=SampleIndexedAlpha(created.Value(),s.uv);REQUIRE(alpha);CHECK(alpha.Value()==s.alpha);
	}
	for(const float invalid:{std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity(),-std::numeric_limits<float>::infinity()}){
		CHECK_FALSE(SampleIndexedAlpha(created.Value(),{invalid,.5f}));CHECK_FALSE(IndexedCoverageVisible(created.Value(),{.5f,invalid}));
	}
	SECTION("wrong format"){indices.format=TextureFormat::RGBA8_sRGB;indices.bytes.resize(16);}
	SECTION("zero width"){indices.width=0;indices.bytes.clear();}
	SECTION("short bytes"){indices.bytes.pop_back();}
	SECTION("extra bytes"){indices.bytes.push_back(0);}
	SECTION("overflow layout"){indices.width=UINT32_MAX;indices.height=UINT32_MAX;}
	SECTION("missing source epoch"){lut.source_epoch=0;}
	CHECK_FALSE(CreateIndexedCoverage(indices,lut,material));
}

TEST_CASE("W44-008 indexed coverage uses inclusive cutout and effective material opacity")
{
	TextureDescriptor indices{3,1,TextureFormat::R8_UNorm,{1,2,3}};IndexedPaletteLut lut;lut.source_epoch=1;
	lut.rgba[7]=255;lut.rgba[11]=128;lut.rgba[15]=127;
	MaterialDescriptor material;material.mode=MaterialMode::Cutout;material.base_colour[3]=.5f;material.alpha_cutoff=.5f;
	auto created=CreateIndexedCoverage(indices,lut,material);REQUIRE(created);CHECK(created.Value().opacity==.5f);CHECK(created.Value().alpha_cutoff==.5f);
	CHECK(IndexedCoverageVisible(created.Value(),{1.f/6,.5f}).Value());CHECK_FALSE(IndexedCoverageVisible(created.Value(),{.5f,.5f}).Value());
	material.alpha_cutoff=.25f;created=CreateIndexedCoverage(indices,lut,material);REQUIRE(created);
	CHECK(IndexedCoverageVisible(created.Value(),{.5f,.5f}).Value());CHECK_FALSE(IndexedCoverageVisible(created.Value(),{5.f/6,.5f}).Value());
	material.base_colour[3]=0;material.alpha_cutoff=0;created=CreateIndexedCoverage(indices,lut,material);REQUIRE(created);CHECK_FALSE(IndexedCoverageVisible(created.Value(),{1.f/6,.5f}).Value());material.base_colour[3]=.5f;
	for(const auto mode:{MaterialMode::Opaque,MaterialMode::Transparent,MaterialMode::Emissive}){
		material.mode=mode;material.alpha_cutoff=1;created=CreateIndexedCoverage(indices,lut,material);REQUIRE(created);CHECK(created.Value().alpha_cutoff==0);CHECK(IndexedCoverageVisible(created.Value(),{5.f/6,.5f}).Value());
		material.base_colour[3]=0;created=CreateIndexedCoverage(indices,lut,material);REQUIRE(created);CHECK_FALSE(IndexedCoverageVisible(created.Value(),{1.f/6,.5f}).Value());material.base_colour[3]=.5f;
	}
	for(const float invalid:{-.1f,1.1f,std::numeric_limits<float>::quiet_NaN(),std::numeric_limits<float>::infinity()}){
		material.mode=MaterialMode::Cutout;material.alpha_cutoff=.5f;material.base_colour[3]=invalid;CHECK_FALSE(CreateIndexedCoverage(indices,lut,material));material.base_colour[3]=1;material.alpha_cutoff=invalid;CHECK_FALSE(CreateIndexedCoverage(indices,lut,material));
	}
}
