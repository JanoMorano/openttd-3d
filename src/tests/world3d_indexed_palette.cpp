/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file world3d_indexed_palette.cpp Pure C2 indexed lookup; no native capture evidence. */
#include "../world3d/scene/indexed_palette.h"
#include "../3rdparty/catch2/catch.hpp"
#include <array>
#include <cstdint>
#include <limits>

using World3D::Scene::IndexedPaletteLut;
using World3D::Scene::ResolveIndexedPalette;
using World3D::Snapshot::IndexedDrawMode;
using World3D::Snapshot::PaletteSample;
using World3D::Snapshot::PartPaletteContext;

namespace {
PaletteSample Sample()
{
	PaletteSample sample{};
	sample.source_epoch = 41;
	sample.palette_revision = (uint64_t{1} << 40) + 7;
	for (size_t i = 0; i < 256; ++i) {
		sample.rgba[i * 4] = static_cast<uint8_t>(i);
		sample.rgba[i * 4 + 1] = static_cast<uint8_t>(255 - i);
		sample.rgba[i * 4 + 2] = static_cast<uint8_t>((i * 17 + 3) & 255);
		sample.rgba[i * 4 + 3] = 255;
	}
	/* Deliberately visible source0: transparency must come from the indexed rule. */
	sample.rgba[0] = 13; sample.rgba[1] = 17; sample.rgba[2] = 19;
	sample.rgba[37 * 4 + 3] = 129; // Exact RGBA copy, not an alpha rewrite.
	return sample;
}
PartPaletteContext Context(IndexedDrawMode mode)
{
	PartPaletteContext context{};
	context.key = {World3D::RenderObjectCategory::Tile, 17, 5};
	context.part_ordinal = 3;
	context.palette_id = 775;
	context.draw_mode = mode;
	context.source_epoch = 41;
	context.remap_revision = (uint64_t{1} << 48) + 9;
	for (size_t i = 0; i < 256; ++i) context.remap[i] = static_cast<uint8_t>(i);
	return context;
}
std::array<uint8_t, 4> Entry(const IndexedPaletteLut &lut, size_t index)
{
	return {lut.rgba[index * 4], lut.rgba[index * 4 + 1], lut.rgba[index * 4 + 2], lut.rgba[index * 4 + 3]};
}
}

TEST_CASE("W44-008 indexed palette Normal copies all256 entries with indexed zero transparency")
{
	const auto sample = Sample();
	auto context = Context(IndexedDrawMode::Normal);
	context.remap.fill(0); // Normal must use identity, not this supplied remap.
	const auto result = ResolveIndexedPalette(sample, context);
	REQUIRE(result);
	CHECK((Entry(result.Value(), 0) == std::array<uint8_t, 4>{0, 0, 0, 0}));
	for (size_t i = 1; i < 256; ++i) {
		CAPTURE(i);
		CHECK((Entry(result.Value(), i) == std::array<uint8_t, 4>{sample.rgba[i * 4], sample.rgba[i * 4 + 1], sample.rgba[i * 4 + 2], sample.rgba[i * 4 + 3]}));
	}
	CHECK(result.Value().source_epoch == sample.source_epoch);
	CHECK(result.Value().palette_revision == sample.palette_revision);
	CHECK(result.Value().remap_revision == context.remap_revision);
}

TEST_CASE("W44-008 indexed palette ColourRemap applies every supplied entry including ordinary and animated indices")
{
	const auto sample = Sample();
	auto context = Context(IndexedDrawMode::ColourRemap);
	/* Odd multiplier permutes all256 destinations, including zero. */
	for (size_t i = 0; i < 256; ++i) context.remap[i] = static_cast<uint8_t>((i * 73 + 19) & 255);
	const auto result = ResolveIndexedPalette(sample, context);
	REQUIRE(result);
	for (size_t i = 0; i < 256; ++i) {
		CAPTURE(i);
		const size_t destination = (i * 73 + 19) & 255;
		if (i == 0 || destination == 0) {
			CHECK((Entry(result.Value(), i) == std::array<uint8_t, 4>{0, 0, 0, 0}));
		} else {
			CHECK((Entry(result.Value(), i) == std::array<uint8_t, 4>{sample.rgba[destination * 4], sample.rgba[destination * 4 + 1], sample.rgba[destination * 4 + 2], sample.rgba[destination * 4 + 3]}));
		}
	}
	context.remap[0] = 198;
	context.remap[17] = 0;
	context.remap[42] = 227; // Ordinary source into native animated range.
	context.remap[227] = 42; // Animated source into ordinary range.
	const auto moved = ResolveIndexedPalette(sample, context);
	REQUIRE(moved);
	CHECK((Entry(moved.Value(), 0) == std::array<uint8_t, 4>{0, 0, 0, 0}));
	CHECK((Entry(moved.Value(), 17) == std::array<uint8_t, 4>{0, 0, 0, 0}));
	CHECK((Entry(moved.Value(), 42) == std::array<uint8_t, 4>{227, 28, 22, 255}));
	CHECK((Entry(moved.Value(), 227) == std::array<uint8_t, 4>{42, 213, 205, 255}));
}

TEST_CASE("W44-008 indexed palette rejects unsupported unknown modes and invalid source epochs")
{
	auto sample = Sample();
	auto context = Context(IndexedDrawMode::ColourRemap);
	for (auto mode : {IndexedDrawMode::Unsupported, static_cast<IndexedDrawMode>(255)}) {
		CAPTURE(static_cast<unsigned>(mode));
		context.draw_mode = mode;
		CHECK_FALSE(ResolveIndexedPalette(sample, context));
	}
	for (auto mode : {IndexedDrawMode::Normal, IndexedDrawMode::ColourRemap}) {
		context.draw_mode = mode;
		for (const auto &epochs : std::array<std::array<uint64_t, 2>, 4>{{{0, 41}, {41, 0}, {0, 0}, {41, 42}}}) {
			CAPTURE(static_cast<unsigned>(mode), epochs[0], epochs[1]);
			sample.source_epoch = epochs[0]; context.source_epoch = epochs[1];
			CHECK_FALSE(ResolveIndexedPalette(sample, context));
		}
	}
}

TEST_CASE("W44-008 indexed palette owns input copies output bytes and exact revision metadata")
{
	auto sample = Sample();
	auto context = Context(IndexedDrawMode::ColourRemap);
	auto copied_sample = sample;
	auto copied_context = context;
	sample.rgba.fill(0); context.remap.fill(0);
	CHECK(copied_sample.rgba[37 * 4 + 3] == 129);
	CHECK(copied_context.remap[37] == 37);
	const auto before_palette = copied_sample.rgba;
	const auto before_remap = copied_context.remap;
	const auto result = ResolveIndexedPalette(copied_sample, copied_context);
	REQUIRE(result);
	CHECK(copied_sample.rgba == before_palette);
	CHECK(copied_context.remap == before_remap);
	const auto frozen = result.Value();
	copied_sample.rgba.fill(0); copied_context.remap.fill(0);
	for (size_t i = 0; i < 1024; ++i) CHECK(result.Value().rgba[i] == frozen.rgba[i]);
	auto independent = result.Value(); independent.rgba[5] ^= 255;
	CHECK(independent.rgba[5] != result.Value().rgba[5]);
	CHECK(result.Value().source_epoch == 41);
	CHECK(result.Value().palette_revision == (uint64_t{1} << 40) + 7);
	CHECK(result.Value().remap_revision == (uint64_t{1} << 48) + 9);
	copied_sample = Sample(); copied_context = Context(IndexedDrawMode::Normal);
	copied_sample.source_epoch = copied_context.source_epoch = std::numeric_limits<uint64_t>::max();
	copied_sample.palette_revision = copied_context.remap_revision = 0;
	const auto revisions_zero = ResolveIndexedPalette(copied_sample, copied_context);
	REQUIRE(revisions_zero);
	CHECK(revisions_zero.Value().source_epoch == std::numeric_limits<uint64_t>::max());
	CHECK(revisions_zero.Value().palette_revision == 0);
	CHECK(revisions_zero.Value().remap_revision == 0);
}
