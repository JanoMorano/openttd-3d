/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_backend_gui_composite.cpp Tests for the GUI composite pass (W05-007). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/gui_composite.h"

#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::BlendFactor;
using World3D::Backend::ColourPipeline;
using World3D::Backend::CompositedPixel;
using World3D::Backend::CompositeOver;
using World3D::Backend::CompositeOverlayOver;
using World3D::Backend::CompositePassState;
using World3D::Backend::ConvertPalettedToOverlay;
using World3D::Backend::ErrorCategory;
using World3D::Backend::FramePass;
using World3D::Backend::FramePlan;
using World3D::Backend::GUI_COMPOSITE_PASS;
using World3D::Backend::OverlayBuffer;
using World3D::Backend::OverlayColour;
using World3D::Backend::OverlayPalette;
using World3D::Backend::OverlayRect;
using World3D::Backend::PalettedSource;
using World3D::Backend::SamplerFilter;
using World3D::Backend::Status;
using World3D::Backend::SurfaceExtent;

namespace {

constexpr uint32_t SIDE = 32;
constexpr size_t PIXELS = static_cast<size_t>(SIDE) * SIDE;

constexpr OverlayColour GUI_COLOUR{200, 40, 60};
constexpr uint8_t WORLD_R = 20;
constexpr uint8_t WORLD_G = 180;
constexpr uint8_t WORLD_B = 90;

/** A world the GUI is composited over: one solid colour, opaque. */
std::vector<uint8_t> SolidWorld()
{
	std::vector<uint8_t> world(PIXELS * 4);
	for (size_t at = 0; at < world.size(); at += 4) {
		world[at + 0] = WORLD_R;
		world[at + 1] = WORLD_G;
		world[at + 2] = WORLD_B;
		world[at + 3] = 0xFF;
	}
	return world;
}

/** A palette in which index 1 is the GUI colour and index 0 is black. */
OverlayPalette GuiPalette()
{
	OverlayPalette palette;
	palette.SetEntry(1, GUI_COLOUR);
	return palette;
}

}

TEST_CASE("W05-007 a checkerboard edge composites without a halo")
{
	/* Every other pixel is GUI, every other one is the transparent viewport:
	 * the densest edge there is. */
	std::vector<uint8_t> indices(PIXELS, 1);
	std::vector<OverlayRect> suppressed;
	for (uint32_t y = 0; y < SIDE; ++y) {
		for (uint32_t x = 0; x < SIDE; ++x) {
			if (((x + y) & 1) == 1) suppressed.push_back(OverlayRect{static_cast<int32_t>(x), static_cast<int32_t>(y), 1, 1});
		}
	}

	OverlayBuffer overlay;
	REQUIRE(overlay.Resize(SurfaceExtent{SIDE, SIDE, SIDE, SIDE}));
	const auto conversion = ConvertPalettedToOverlay(PalettedSource{indices.data(), SIDE, SIDE, SIDE}, GuiPalette(), suppressed, overlay);
	REQUIRE(conversion);
	REQUIRE(conversion.Value().suppressed == PIXELS / 2);

	const std::vector<uint8_t> world = SolidWorld();
	std::vector<uint8_t> target(world.size());
	REQUIRE(CompositeOverlayOver(world, overlay, target));

	size_t gui_pixels = 0;
	size_t world_pixels = 0;
	for (uint32_t y = 0; y < SIDE; ++y) {
		for (uint32_t x = 0; x < SIDE; ++x) {
			const size_t at = (static_cast<size_t>(y) * SIDE + x) * 4;
			const bool is_gui = ((x + y) & 1) == 0;
			INFO("pixel " << x << "," << y);
			if (is_gui) {
				CHECK(target[at + 0] == GUI_COLOUR.r);
				CHECK(target[at + 1] == GUI_COLOUR.g);
				CHECK(target[at + 2] == GUI_COLOUR.b);
				++gui_pixels;
			} else {
				CHECK(target[at + 0] == WORLD_R);
				CHECK(target[at + 1] == WORLD_G);
				CHECK(target[at + 2] == WORLD_B);
				++world_pixels;
			}
			CHECK(target[at + 3] == 0xFF);
		}
	}
	CHECK(gui_pixels == PIXELS / 2);
	CHECK(world_pixels == PIXELS / 2);

	/* A halo is a value that is neither colour. There is not one anywhere. */
	size_t intermediate = 0;
	for (size_t at = 0; at < target.size(); at += 4) {
		const bool gui = target[at] == GUI_COLOUR.r && target[at + 1] == GUI_COLOUR.g && target[at + 2] == GUI_COLOUR.b;
		const bool behind = target[at] == WORLD_R && target[at + 1] == WORLD_G && target[at + 2] == WORLD_B;
		if (!gui && !behind) ++intermediate;
	}
	CHECK(intermediate == 0);
}

TEST_CASE("W05-007 an opaque GUI pixel arrives exactly as the classic one")
{
	OverlayPalette palette;
	for (size_t index = 0; index < 256; ++index) {
		palette.SetEntry(static_cast<uint8_t>(index), OverlayColour{static_cast<uint8_t>(index), static_cast<uint8_t>(255 - index), static_cast<uint8_t>((index * 7) % 256)});
	}

	std::vector<uint8_t> indices(PIXELS);
	for (size_t at = 0; at < indices.size(); ++at) indices[at] = static_cast<uint8_t>(at % 256);

	OverlayBuffer overlay;
	REQUIRE(overlay.Resize(SurfaceExtent{SIDE, SIDE, SIDE, SIDE}));
	REQUIRE(ConvertPalettedToOverlay(PalettedSource{indices.data(), SIDE, SIDE, SIDE}, palette, {}, overlay));

	const std::vector<uint8_t> world = SolidWorld();
	std::vector<uint8_t> target(world.size());
	REQUIRE(CompositeOverlayOver(world, overlay, target));

	int worst = 0;
	for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
		const OverlayColour classic = palette.Entry(indices[pixel]);
		const size_t at = pixel * 4;
		worst = std::max(worst, std::abs(static_cast<int>(target[at + 0]) - static_cast<int>(classic.r)));
		worst = std::max(worst, std::abs(static_cast<int>(target[at + 1]) - static_cast<int>(classic.g)));
		worst = std::max(worst, std::abs(static_cast<int>(target[at + 2]) - static_cast<int>(classic.b)));
		REQUIRE(target[at + 3] == 0xFF);
	}
	INFO("worst channel difference from the classic pixel");
	CHECK(worst == 0); ///< The tolerance is one part in 255; the composite spends none of it.
}

TEST_CASE("W05-007 the transparent viewport leaves the world untouched and opaque")
{
	std::vector<uint8_t> indices(PIXELS, 1);
	const std::vector<OverlayRect> suppressed{OverlayRect{8, 6, 16, 12}};

	OverlayBuffer overlay;
	REQUIRE(overlay.Resize(SurfaceExtent{SIDE, SIDE, SIDE, SIDE}));
	REQUIRE(ConvertPalettedToOverlay(PalettedSource{indices.data(), SIDE, SIDE, SIDE}, GuiPalette(), suppressed, overlay));

	/* A world with a gradient, so a copy is distinguishable from a fill. */
	std::vector<uint8_t> world(PIXELS * 4);
	for (uint32_t y = 0; y < SIDE; ++y) {
		for (uint32_t x = 0; x < SIDE; ++x) {
			const size_t at = (static_cast<size_t>(y) * SIDE + x) * 4;
			world[at + 0] = static_cast<uint8_t>(x * 8);
			world[at + 1] = static_cast<uint8_t>(y * 8);
			world[at + 2] = static_cast<uint8_t>((x + y) * 4);
			world[at + 3] = 0xFF;
		}
	}

	std::vector<uint8_t> target(world.size());
	REQUIRE(CompositeOverlayOver(world, overlay, target));

	for (uint32_t y = 0; y < SIDE; ++y) {
		for (uint32_t x = 0; x < SIDE; ++x) {
			const size_t at = (static_cast<size_t>(y) * SIDE + x) * 4;
			INFO("pixel " << x << "," << y);
			if (suppressed[0].Contains(static_cast<int32_t>(x), static_cast<int32_t>(y))) {
				CHECK(target[at + 0] == world[at + 0]);
				CHECK(target[at + 1] == world[at + 1]);
				CHECK(target[at + 2] == world[at + 2]);
			} else {
				CHECK(target[at + 0] == GUI_COLOUR.r);
			}
			/* Whatever the overlay's alpha was, what is presented is opaque:
			 * a window behind the game must not appear through the viewport. */
			CHECK(target[at + 3] == 0xFF);
		}
	}
}

TEST_CASE("W05-007 a partly transparent pixel blends premultiplied")
{
	const CompositedPixel world{100, 200, 40, 0xFF};

	/* Premultiplied: a source of half alpha carries half its colour. */
	const CompositedPixel half = CompositeOver(world, 100, 50, 25, 128);
	CHECK(half.r == static_cast<uint8_t>(100 + (127 * 100 + 127) / 255));
	CHECK(half.a == 0xFF);

	/* The ends of the range are exact copies, with no rounding either way. */
	CHECK(CompositeOver(world, 0, 0, 0, 0) == CompositedPixel{100, 200, 40, 0xFF});
	CHECK(CompositeOver(world, 11, 22, 33, 255) == CompositedPixel{11, 22, 33, 0xFF});

	/* And every alpha of a black source darkens the world monotonically. */
	uint8_t previous = 255;
	for (int alpha = 0; alpha <= 255; ++alpha) {
		const CompositedPixel result = CompositeOver(world, 0, 0, 0, static_cast<uint8_t>(alpha));
		REQUIRE(result.r <= previous);
		previous = result.r;
	}
	CHECK(previous == 0);
}

TEST_CASE("W05-007 the composite state is the one the pass must run with")
{
	CHECK(GUI_COMPOSITE_PASS.Validate());

	const auto refused = [](CompositePassState state, std::string_view expected) {
		const Status status = state.Validate();
		INFO("expected the rule about: " << std::string(expected));
		REQUIRE_FALSE(status);
		CHECK(status.GetError().Category() == ErrorCategory::InvalidData);
		CHECK(status.GetError().Message().find(std::string(expected)) != std::string::npos);
	};

	CompositePassState state;

	state = GUI_COMPOSITE_PASS;
	state.depth_test = true;
	refused(state, "must not test depth");

	state = GUI_COMPOSITE_PASS;
	state.depth_write = true;
	refused(state, "must not write depth");

	state = GUI_COMPOSITE_PASS;
	state.blend_enabled = false;
	refused(state, "needs blending");

	state = GUI_COMPOSITE_PASS;
	state.source = BlendFactor::SourceAlpha;
	refused(state, "source factor of one");

	state = GUI_COMPOSITE_PASS;
	state.destination = BlendFactor::Zero;
	refused(state, "one-minus-source-alpha");

	state = GUI_COMPOSITE_PASS;
	state.filter = SamplerFilter::Bilinear;
	refused(state, "halo");

	state = GUI_COMPOSITE_PASS;
	state.after_tone_mapping = false;
	refused(state, "after tone mapping");

	state = GUI_COMPOSITE_PASS;
	state.writes_opaque_alpha = false;
	refused(state, "leave the target opaque");
}

TEST_CASE("W05-007 sRGB is converted once on the way in and once on the way out")
{
	size_t valid = 0;
	for (int combination = 0; combination < 16; ++combination) {
		ColourPipeline pipeline;
		pipeline.overlay_texture_is_srgb = (combination & 1) != 0;
		pipeline.shader_decodes_overlay = (combination & 2) != 0;
		pipeline.render_target_is_srgb = (combination & 4) != 0;
		pipeline.shader_encodes_output = (combination & 8) != 0;

		const bool balanced = pipeline.Decodes() <= 1 && pipeline.Encodes() <= 1 && pipeline.Decodes() == pipeline.Encodes();
		INFO("combination " << combination);
		CHECK(static_cast<bool>(pipeline.Validate()) == balanced);
		if (balanced) ++valid;
	}
	/* One combination converts nowhere, four convert once in each direction. */
	CHECK(valid == 5);

	ColourPipeline twice;
	twice.overlay_texture_is_srgb = true;
	twice.shader_decodes_overlay = true;
	const Status status = twice.Validate();
	REQUIRE_FALSE(status);
	CHECK(status.GetError().Message().find("darkens") != std::string::npos);
}

TEST_CASE("W05-007 the composite runs after the world and before the cursor")
{
	FramePlan plan;
	plan.Begin();
	REQUIRE(plan.Submit(FramePass::WorldOpaque));
	REQUIRE(plan.Submit(FramePass::WorldCutout));
	REQUIRE(plan.Submit(FramePass::TransparentEffects));
	REQUIRE(plan.Submit(FramePass::Selection));
	REQUIRE(plan.Submit(FramePass::GuiOverlay));
	REQUIRE(plan.Submit(FramePass::SystemCursor));
	REQUIRE(plan.Submit(FramePass::Present));
	REQUIRE(plan.Complete());

	/* A world pass after the GUI is not merely wrong, it is refused. */
	FramePlan late;
	late.Begin();
	REQUIRE(late.Submit(FramePass::WorldOpaque));
	REQUIRE(late.Submit(FramePass::GuiOverlay));
	CHECK_FALSE(late.Submit(FramePass::Selection));
	CHECK_FALSE(late.Submit(FramePass::TransparentEffects));
}

TEST_CASE("W05-007 the composite refuses what it cannot compose")
{
	OverlayBuffer overlay;
	std::vector<uint8_t> world(PIXELS * 4, 0);
	std::vector<uint8_t> target(PIXELS * 4, 0);

	SECTION("an overlay without storage")
	{
		const Status status = CompositeOverlayOver(world, overlay, target);
		REQUIRE_FALSE(status);
		CHECK(status.GetError().Category() == ErrorCategory::Internal);
	}

	REQUIRE(overlay.Resize(SurfaceExtent{SIDE, SIDE, SIDE, SIDE}));

	SECTION("a world of the wrong size")
	{
		std::vector<uint8_t> small(16 * 16 * 4, 0);
		const Status status = CompositeOverlayOver(small, overlay, target);
		REQUIRE_FALSE(status);
		CHECK(status.GetError().Category() == ErrorCategory::InvalidData);
	}

	SECTION("a target of the wrong size")
	{
		std::vector<uint8_t> small(16 * 16 * 4, 0);
		const Status status = CompositeOverlayOver(world, overlay, small);
		REQUIRE_FALSE(status);
		CHECK(status.GetError().Category() == ErrorCategory::InvalidData);
	}
}
