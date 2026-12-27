/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file gui_composite.h Compositing the GUI overlay over the world (W05-007). */

#ifndef WORLD3D_BACKEND_GUI_COMPOSITE_H
#define WORLD3D_BACKEND_GUI_COMPOSITE_H

#include "frame_plan.h"
#include "overlay_buffer.h"
#include "palette_overlay.h"
#include "result.h"

#include "../../core/format.hpp"

#include <cstdint>
#include <span>
#include <string_view>

namespace World3D::Backend {

/** The blend factors the composite pass may be configured with. */
enum class BlendFactor : uint8_t {
	Zero,
	One,
	SourceAlpha,
	OneMinusSourceAlpha,
};

/** Stable identifier of a factor. */
constexpr std::string_view BlendFactorName(BlendFactor factor)
{
	switch (factor) {
		case BlendFactor::Zero: return "zero";
		case BlendFactor::One: return "one";
		case BlendFactor::SourceAlpha: return "source-alpha";
		case BlendFactor::OneMinusSourceAlpha: return "one-minus-source-alpha";
	}
	return "zero";
}

/** How the overlay texture is sampled. */
enum class SamplerFilter : uint8_t {
	Point, ///< One texel per pixel, no interpolation.
	Bilinear, ///< Interpolated; forbidden here.
};

/**
 * How many sRGB conversions each path performs.
 *
 * The overlay carries bytes in the encoding OpenTTD's palette is written in.
 * If the render target holds linear light, the overlay has to be decoded on the
 * way in and the result encoded on the way out — exactly once each, whether the
 * hardware does it through an sRGB view or the shader does it by hand. Doing it
 * twice darkens the GUI; doing it once in only one direction shifts every
 * colour the player knows.
 */
struct ColourPipeline {
	bool overlay_texture_is_srgb = true; ///< The sampler decodes the overlay.
	bool shader_decodes_overlay = false; ///< The shader decodes it instead.
	bool render_target_is_srgb = true; ///< The target encodes on write.
	bool shader_encodes_output = false; ///< The shader encodes instead.

	/** How often the overlay is decoded, and the output encoded. */
	constexpr int Decodes() const { return (this->overlay_texture_is_srgb ? 1 : 0) + (this->shader_decodes_overlay ? 1 : 0); }
	constexpr int Encodes() const { return (this->render_target_is_srgb ? 1 : 0) + (this->shader_encodes_output ? 1 : 0); }

	/** Whether the conversions balance, which is what leaves a GUI byte alone. */
	Status Validate() const
	{
		if (this->Decodes() > 1) return Failure(ErrorCategory::InvalidData, "the overlay is decoded from sRGB twice, which darkens the GUI");
		if (this->Encodes() > 1) return Failure(ErrorCategory::InvalidData, "the output is encoded to sRGB twice, which washes the GUI out");
		if (this->Decodes() != this->Encodes()) {
			return Failure(ErrorCategory::InvalidData, fmt::format("{} decode(s) against {} encode(s) shifts every GUI colour", this->Decodes(), this->Encodes()));
		}
		return Status::Ok();
	}
};

/**
 * What the GUI composite pass must be configured as.
 *
 * The defaults are the correct configuration; the type exists so a backend's
 * actual state can be held against it and so each rule can say why it is a
 * rule.
 */
struct CompositePassState {
	bool depth_test = false; ///< The GUI is not in the world; depth would reject it.
	bool depth_write = false; ///< And it must not push the world's depth around.
	bool blend_enabled = true;
	BlendFactor source = BlendFactor::One; ///< Premultiplied: the colour is already scaled.
	BlendFactor destination = BlendFactor::OneMinusSourceAlpha;
	SamplerFilter filter = SamplerFilter::Point; ///< One texel per pixel, or the edges halo.
	bool after_tone_mapping = true; ///< Tone mapping must not touch GUI colours.
	bool writes_opaque_alpha = true; ///< What is presented is opaque, whatever the overlay's alpha was.
	ColourPipeline colour;

	/** Whether this state composites the GUI correctly, and why it does not. */
	Status Validate() const
	{
		if (this->depth_test) return Failure(ErrorCategory::InvalidData, "the GUI composite must not test depth: the overlay is not in the world's depth range and would be rejected");
		if (this->depth_write) return Failure(ErrorCategory::InvalidData, "the GUI composite must not write depth: a later pass would be occluded by the GUI");
		if (!this->blend_enabled) return Failure(ErrorCategory::InvalidData, "the GUI composite needs blending: without it the transparent viewport would overwrite the world");
		if (this->source != BlendFactor::One) {
			return Failure(ErrorCategory::InvalidData, fmt::format("premultiplied alpha needs a source factor of one, not {}", BlendFactorName(this->source)));
		}
		if (this->destination != BlendFactor::OneMinusSourceAlpha) {
			return Failure(ErrorCategory::InvalidData, fmt::format("premultiplied alpha needs a destination factor of one-minus-source-alpha, not {}", BlendFactorName(this->destination)));
		}
		if (this->filter != SamplerFilter::Point) {
			return Failure(ErrorCategory::InvalidData, "the overlay is sampled one texel per pixel; interpolating it draws a halo along every GUI edge");
		}
		if (!this->after_tone_mapping) return Failure(ErrorCategory::InvalidData, "the GUI is composited after tone mapping, or tone mapping would change colours the player chose");
		if (!this->writes_opaque_alpha) {
			return Failure(ErrorCategory::InvalidData, "the composite must leave the target opaque, or what is behind the window shows through the transparent viewport");
		}
		return this->colour.Validate();
	}
};

/** The state a correct GUI composite pass runs with. */
inline constexpr CompositePassState GUI_COMPOSITE_PASS{};

/* Where the composite sits in the frame: after everything the world draws,
 * before the cursor and the present. FramePlan already refuses a frame whose
 * passes arrive out of order; these assertions are what tie this pass to that
 * enum, so reordering it there fails to compile here. */
static_assert(static_cast<int>(FramePass::GuiOverlay) > static_cast<int>(FramePass::TransparentEffects));
static_assert(static_cast<int>(FramePass::GuiOverlay) > static_cast<int>(FramePass::Selection));
static_assert(static_cast<int>(FramePass::GuiOverlay) < static_cast<int>(FramePass::SystemCursor));
static_assert(static_cast<int>(FramePass::GuiOverlay) < static_cast<int>(FramePass::Present));

/** One pixel's worth of the composite, in bytes, for a fixture or a test. */
struct CompositedPixel {
	uint8_t r = 0;
	uint8_t g = 0;
	uint8_t b = 0;
	uint8_t a = 0xFF;

	constexpr bool operator==(const CompositedPixel &) const = default;
};

/**
 * The premultiplied "over" operator: destination = source + destination * (1 -
 * source alpha), with the alpha of the result forced opaque.
 *
 * Opaque overlay pixels therefore arrive byte for byte, and pixels of the
 * transparent viewport leave the world exactly as it was — no rounding, no
 * fringe, because the arithmetic degenerates to a copy at both ends of the
 * alpha range.
 *
 * The result is opaque even where the overlay was not. What is composited is
 * what the display shows; a window behind the game must not appear through the
 * viewport, and that is precisely the defect a target left non-opaque produced.
 */
constexpr CompositedPixel CompositeOver(CompositedPixel world, uint8_t r, uint8_t g, uint8_t b, uint8_t a)
{
	const auto blend = [a](uint8_t source, uint8_t destination) -> uint8_t {
		/* (255 - a) * destination / 255, rounded to nearest, added to source.
		 * The clamp only matters for data that is not premultiplied, where the
		 * sum can leave the range; valid data cannot reach it. */
		const uint32_t scaled = static_cast<uint32_t>(255 - a) * destination + 128;
		const uint32_t behind = (scaled + (scaled >> 8)) >> 8;
		const uint32_t sum = static_cast<uint32_t>(source) + behind;
		return static_cast<uint8_t>(sum > 255 ? 255 : sum);
	};
	return CompositedPixel{blend(r, world.r), blend(g, world.g), blend(b, world.b), 0xFF};
}

/**
 * Composites @p overlay over @p world into @p target, all three the same size
 * in pixels, RGBA8.
 *
 * This is the reference the fixtures are held against: the shader must produce
 * what this produces, and where it cannot, the difference is what the tolerance
 * in section 3 is spent on.
 */
inline Status CompositeOverlayOver(std::span<const uint8_t> world, const OverlayBuffer &overlay, std::span<uint8_t> target)
{
	if (!overlay.IsAllocated()) return Failure(ErrorCategory::Internal, "there is no overlay to composite");
	const size_t bytes = overlay.Size();
	if (world.size() != bytes || target.size() != bytes) {
		return Failure(ErrorCategory::InvalidData, fmt::format("the world ({} bytes) and the target ({} bytes) must both be the overlay's {}", world.size(), target.size(), bytes));
	}

	const std::span<const uint8_t> pixels = overlay.Pixels();
	for (size_t at = 0; at < bytes; at += OVERLAY_BYTES_PER_PIXEL) {
		const CompositedPixel behind{world[at], world[at + 1], world[at + 2], 0xFF};
		const CompositedPixel result = CompositeOver(behind, pixels[at], pixels[at + 1], pixels[at + 2], pixels[at + 3]);
		target[at] = result.r;
		target[at + 1] = result.g;
		target[at + 2] = result.b;
		target[at + 3] = result.a;
	}
	return Status::Ok();
}

}

#endif /* WORLD3D_BACKEND_GUI_COMPOSITE_H */
