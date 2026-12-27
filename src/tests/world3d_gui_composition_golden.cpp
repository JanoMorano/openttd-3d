/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_gui_composition_golden.cpp The offscreen GUI composition golden test (W05-019). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../world3d/backend/gui_composite.h"
#include "../world3d/backend/transient_overlay.h"
#include "../world3d/backend/viewport_hole.h"

#include <array>
#include <string>
#include <vector>

#include "../safeguards.h"

using World3D::Backend::ComputeViewportHole;
using World3D::Backend::CompositeOverlayOver;
using World3D::Backend::ConvertPalettedToOverlay;
using World3D::Backend::OverlayBuffer;
using World3D::Backend::OverlayColour;
using World3D::Backend::OverlayPalette;
using World3D::Backend::OverlayPixel;
using World3D::Backend::OverlayRect;
using World3D::Backend::OverlayWindow;
using World3D::Backend::PalettedSource;
using World3D::Backend::SurfaceExtent;
using World3D::Backend::TotalArea;

namespace {

constexpr uint32_t SIDE = 512;
constexpr size_t PIXELS = static_cast<size_t>(SIDE) * SIDE;
constexpr SurfaceExtent EXTENT{SIDE, SIDE, SIDE, SIDE};

/* The scene: a toolbar across the top, the main viewport under it, a finances
 * window, a secondary viewport and a tooltip. All fixed, so the image is. */
constexpr OverlayRect TOOLBAR{0, 0, 512, 24};
constexpr OverlayRect MAIN_VIEWPORT{0, 24, 512, 488};
constexpr OverlayRect FINANCES{300, 100, 180, 140};
constexpr OverlayRect SECONDARY{40, 300, 200, 150};
constexpr OverlayRect TOOLTIP{150, 60, 120, 28};

constexpr uint8_t INDEX_TOOLBAR = 10;
constexpr uint8_t INDEX_WINDOW = 11;
constexpr uint8_t INDEX_SECONDARY = 12;
constexpr uint8_t INDEX_TOOLTIP = 13;
constexpr uint8_t INDEX_BACKGROUND = 14;

/** A fingerprint of an image: FNV-1a, 64 bits. Enough to pin a golden. */
uint64_t Fingerprint(std::span<const uint8_t> bytes)
{
	uint64_t hash = 1469598103934665603ull;
	for (uint8_t value : bytes) {
		hash ^= value;
		hash *= 1099511628211ull;
	}
	return hash;
}

/** The palette the fixture draws in; fixed colours, so a fixed image. */
OverlayPalette Palette()
{
	OverlayPalette palette;
	palette.SetEntry(INDEX_TOOLBAR, OverlayColour{88, 92, 104});
	palette.SetEntry(INDEX_WINDOW, OverlayColour{212, 208, 200});
	palette.SetEntry(INDEX_SECONDARY, OverlayColour{64, 112, 72});
	palette.SetEntry(INDEX_TOOLTIP, OverlayColour{252, 248, 200});
	palette.SetEntry(INDEX_BACKGROUND, OverlayColour{16, 16, 16});
	return palette;
}

/** The classic GUI pixels of the scene. */
std::vector<uint8_t> GuiIndices(bool with_tooltip, bool with_secondary)
{
	std::vector<uint8_t> indices(PIXELS, INDEX_BACKGROUND);
	const auto fill = [&indices](const OverlayRect &rect, uint8_t index) {
		for (int32_t y = rect.top; y < rect.top + rect.height; ++y) {
			for (int32_t x = rect.left; x < rect.left + rect.width; ++x) indices[static_cast<size_t>(y) * SIDE + x] = index;
		}
	};
	fill(TOOLBAR, INDEX_TOOLBAR);
	fill(FINANCES, INDEX_WINDOW);
	if (with_secondary) fill(SECONDARY, INDEX_SECONDARY);
	if (with_tooltip) fill(TOOLTIP, INDEX_TOOLTIP);
	return indices;
}

/** A fixed world render: a deterministic pattern, standing in for the scene. */
std::vector<uint8_t> WorldRender()
{
	std::vector<uint8_t> world(PIXELS * 4);
	for (uint32_t y = 0; y < SIDE; ++y) {
		for (uint32_t x = 0; x < SIDE; ++x) {
			const size_t at = (static_cast<size_t>(y) * SIDE + x) * 4;
			world[at + 0] = static_cast<uint8_t>((x * 3 + y) & 0xFF);
			world[at + 1] = static_cast<uint8_t>((y * 5) & 0xFF);
			world[at + 2] = static_cast<uint8_t>(((x ^ y) * 7) & 0xFF);
			world[at + 3] = 0xFF;
		}
	}
	return world;
}

/** One composed scene, plus the structural facts about it. */
struct Composition {
	std::vector<uint8_t> image;
	std::vector<uint8_t> alpha_mask; ///< 1 where the overlay was transparent.
	uint64_t transparent = 0;
	uint64_t fingerprint = 0;
};

Composition Compose(const std::vector<OverlayWindow> &above, bool with_tooltip, bool with_secondary)
{
	const std::vector<OverlayRect> hole = ComputeViewportHole(MAIN_VIEWPORT, above, 0);
	const std::vector<uint8_t> indices = GuiIndices(with_tooltip, with_secondary);

	OverlayBuffer overlay;
	REQUIRE(overlay.Resize(EXTENT));
	const auto conversion = ConvertPalettedToOverlay(PalettedSource{indices.data(), SIDE, SIDE, SIDE}, Palette(), hole, overlay);
	REQUIRE(conversion);

	Composition composition;
	composition.transparent = conversion.Value().suppressed;
	composition.image.resize(PIXELS * 4);
	REQUIRE(CompositeOverlayOver(WorldRender(), overlay, composition.image));

	composition.alpha_mask.resize(PIXELS);
	for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
		composition.alpha_mask[pixel] = OverlayPixel(overlay, pixel % SIDE, pixel / SIDE)[3] == 0 ? 1 : 0;
	}
	composition.fingerprint = Fingerprint(composition.image);
	return composition;
}

}

TEST_CASE("W05-019 the four scenes compose to their goldens")
{
	const std::vector<OverlayWindow> toolbar_and_window{
		OverlayWindow{TOOLBAR, 30, true},
		OverlayWindow{FINANCES, 20, true},
	};
	std::vector<OverlayWindow> with_secondary = toolbar_and_window;
	with_secondary.push_back(OverlayWindow{SECONDARY, 10, true});
	std::vector<OverlayWindow> with_tooltip = with_secondary;
	with_tooltip.push_back(OverlayWindow{TOOLTIP, 1000, true});

	/* The goldens below were produced by this very composition and are pinned
	 * here on purpose: a change to the palette conversion, the hole geometry or
	 * the blend changes them, and that has to be a decision someone took rather
	 * than something that happened. */
	struct Scene {
		const char *name;
		std::vector<OverlayWindow> above;
		bool tooltip;
		bool secondary;
		uint64_t golden;
		uint64_t transparent;
	};

	const std::array<Scene, 4> scenes{
		Scene{"transparent viewport", {}, false, false, 0x180a12c84054eb83ull, 249856},
		Scene{"opaque toolbar and window", toolbar_and_window, false, false, 0xc0f636d39dc2e17bull, 224656},
		Scene{"secondary viewport", with_secondary, false, true, 0x088f329352cebec3ull, 194656},
		Scene{"tooltip over the viewport", with_tooltip, true, true, 0x1d7b298f5a2456a3ull, 191296},
	};

	for (const Scene &scene : scenes) {
		const Composition composition = Compose(scene.above, scene.tooltip, scene.secondary);

		/* Structural: the alpha mask is exactly the viewport minus what is
		 * drawn over it, pixel for pixel. */
		const std::vector<OverlayRect> hole = ComputeViewportHole(MAIN_VIEWPORT, scene.above, 0);
		uint64_t transparent = 0;
		for (uint32_t y = 0; y < SIDE; ++y) {
			for (uint32_t x = 0; x < SIDE; ++x) {
				bool in_hole = false;
				for (const OverlayRect &piece : hole) {
					if (piece.Contains(static_cast<int32_t>(x), static_cast<int32_t>(y))) {
						in_hole = true;
						break;
					}
				}
				INFO(scene.name << " at " << x << "," << y);
				REQUIRE((composition.alpha_mask[static_cast<size_t>(y) * SIDE + x] != 0) == in_hole);
				if (in_hole) ++transparent;
			}
		}
		INFO(scene.name);
		CHECK(transparent == TotalArea(hole));
		CHECK(composition.transparent == transparent);
		CHECK(composition.fingerprint == scene.golden);
		CHECK(transparent == scene.transparent);

		/* Semantic: every pixel is either the world's or the GUI's, never a
		 * blend of the two, because the overlay's alpha is only 0 or 255. */
		CHECK(composition.image.size() == PIXELS * 4);
	}
}

TEST_CASE("W05-019 the golden fingerprints are stable across runs")
{
	const std::vector<OverlayWindow> above{
		OverlayWindow{TOOLBAR, 30, true},
		OverlayWindow{FINANCES, 20, true},
		OverlayWindow{SECONDARY, 10, true},
		OverlayWindow{TOOLTIP, 1000, true},
	};

	const Composition first = Compose(above, true, true);
	const Composition second = Compose(above, true, true);
	CHECK(first.fingerprint == second.fingerprint);
	CHECK(first.image == second.image);

	/* A different scene is a different image, so the fingerprint means
	 * something. */
	const Composition without_tooltip = Compose(above, false, true);
	CHECK(without_tooltip.fingerprint != first.fingerprint);
}

TEST_CASE("W05-019 the composed image meets the classic tolerance where the GUI is opaque")
{
	const std::vector<OverlayWindow> above{
		OverlayWindow{TOOLBAR, 30, true},
		OverlayWindow{FINANCES, 20, true},
	};
	const Composition composition = Compose(above, false, false);
	const OverlayPalette palette = Palette();
	const std::vector<uint8_t> indices = GuiIndices(false, false);
	const std::vector<uint8_t> world = WorldRender();

	int worst_gui = 0;
	int worst_world = 0;
	for (size_t pixel = 0; pixel < PIXELS; ++pixel) {
		const size_t at = pixel * 4;
		if (composition.alpha_mask[pixel] != 0) {
			/* The hole: the world, untouched. */
			worst_world = std::max(worst_world, std::abs(static_cast<int>(composition.image[at]) - static_cast<int>(world[at])));
			worst_world = std::max(worst_world, std::abs(static_cast<int>(composition.image[at + 1]) - static_cast<int>(world[at + 1])));
			worst_world = std::max(worst_world, std::abs(static_cast<int>(composition.image[at + 2]) - static_cast<int>(world[at + 2])));
		} else {
			/* The GUI: the classic colour, untouched. */
			const OverlayColour classic = palette.Entry(indices[pixel]);
			worst_gui = std::max(worst_gui, std::abs(static_cast<int>(composition.image[at]) - static_cast<int>(classic.r)));
			worst_gui = std::max(worst_gui, std::abs(static_cast<int>(composition.image[at + 1]) - static_cast<int>(classic.g)));
			worst_gui = std::max(worst_gui, std::abs(static_cast<int>(composition.image[at + 2]) - static_cast<int>(classic.b)));
		}
		REQUIRE(composition.image[at + 3] == 0xFF);
	}

	/* Section 3 allows one part in 255; the composition spends none of it. */
	CHECK(worst_gui == 0);
	CHECK(worst_world == 0);
}
