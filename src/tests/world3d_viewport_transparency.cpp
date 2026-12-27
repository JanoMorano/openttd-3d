/*
 * This file is part of OpenTTD-3D.
 * OpenTTD-3D is free software; you can redistribute it and/or modify it under the terms of the GNU General Public License as published by the Free Software Foundation, version 2.
 * OpenTTD-3D is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details. You should have received a copy of the GNU General Public License along with OpenTTD-3D. If not, see <https://www.gnu.org/licenses/old-licenses/gpl-2.0>.
 */

/** @file world3d_viewport_transparency.cpp Pixel test for the transparent main viewport (W05-003). */

#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"

#include "../blitter/32bpp_simple.hpp"
#include "../gfx_func.h"
#include "../video/cocoa/world3d_gui_alpha_overlay.h"
#include "../video/cocoa/world3d_gui_frame_capture.h"
#include "../video/cocoa/world3d_gui_matte_observer.h"
#include "../world3d/viewport_eligibility.h"
#include "../zoom_type.h"

#include <vector>

#include "../safeguards.h"

namespace {

/* A frame the size of a small window: a toolbar strip across the top and the
 * main viewport below it, which is what the composition actually looks like. */
constexpr int WIDTH = 32;
constexpr int HEIGHT = 24;
constexpr int PITCH = WIDTH;
constexpr int TOOLBAR_HEIGHT = 6;

constexpr PixelColour TOOLBAR_COLOUR{10};
constexpr PixelColour WINDOW_COLOUR{11};
constexpr PixelColour VIEWPORT_COLOUR{12};

/** Restores the globals this test writes. */
struct ScreenRestore {
	DrawPixelInfo screen = _screen;
	Palette palette = _cur_palette;
	~ScreenRestore()
	{
		_screen = this->screen;
		_cur_palette = this->palette;
	}
};

void SetScreen(std::vector<uint8_t> &pixels)
{
	_screen = {pixels.data(), 0, 0, WIDTH, HEIGHT, PITCH, ZoomLevel::Min};
}

/** Draws the toolbar, the viewport and one window overlapping the viewport. */
void DrawFrame(Blitter_32bppSimple &blitter, std::vector<uint8_t> &pixels, bool suppress_viewport)
{
	SetScreen(pixels);
	/* The toolbar, which is classic GUI and must be identical either way. */
	blitter.DrawRect(pixels.data(), WIDTH, TOOLBAR_HEIGHT, TOOLBAR_COLOUR);

	/* The main viewport. Suppressed, it draws to the screen exactly as before
	 * but leaves the mattes untouched, which is what makes the overlay
	 * transparent there; unsuppressed, it is ordinary GUI drawing. */
	const auto draw_viewport = [&] {
		blitter.DrawRect(pixels.data() + static_cast<size_t>(TOOLBAR_HEIGHT) * PITCH * 4, WIDTH, HEIGHT - TOOLBAR_HEIGHT, VIEWPORT_COLOUR);
	};
	if (suppress_viewport) {
		World3DGuiMatteObserverSuppressionScope suppress;
		draw_viewport();
	} else {
		draw_viewport();
	}

	/* A window sitting on top of the viewport: it stays classic in both. */
	blitter.DrawRect(pixels.data() + (static_cast<size_t>(TOOLBAR_HEIGHT + 4) * PITCH + 4) * 4, 10, 6, WINDOW_COLOUR);
}

/** Reconstructs the overlay for a frame drawn with the observer active. */
World3DGuiAlphaOverlay Compose(bool suppress_viewport)
{
	Blitter_32bppSimple blitter;
	std::vector<uint8_t> screen(static_cast<size_t>(PITCH) * HEIGHT * 4, 0);
	std::vector<uint8_t> black(screen.size(), 0);
	std::vector<uint8_t> white(screen.size(), 0);

	const World3DGuiCaptureRect dirty{0, 0, WIDTH, HEIGHT};
	REQUIRE(BeginWorld3DGuiMatteObserver({&blitter, screen.data(), WIDTH, HEIGHT, PITCH, 71, dirty, black, white, true}));
	DrawFrame(blitter, screen, suppress_viewport);
	const World3DGuiMatteObserverResult result = EndWorld3DGuiMatteObserver();
	REQUIRE(result.valid);

	World3DGuiFrameCapture black_capture;
	World3DGuiFrameCapture white_capture;
	REQUIRE(CaptureWorld3DGuiFrame({black.data(), WIDTH, HEIGHT, PITCH, 4, WIDTH, HEIGHT, WIDTH, HEIGHT, 71, dirty, true}, black_capture));
	REQUIRE(CaptureWorld3DGuiFrame({white.data(), WIDTH, HEIGHT, PITCH, 4, WIDTH, HEIGHT, WIDTH, HEIGHT, 71, dirty, true}, white_capture));
	World3DGuiAlphaOverlay overlay;
	REQUIRE(ReconstructWorld3DGuiAlphaOverlay(black_capture, white_capture, overlay));
	return overlay;
}

uint8_t AlphaAt(const World3DGuiAlphaOverlay &overlay, int x, int y)
{
	return overlay.premultiplied_rgba[(static_cast<size_t>(y) * overlay.pitch + x) * 4u + 3u];
}

}

TEST_CASE("W05-003 the eligible viewport is transparent and the GUI is not")
{
	ScreenRestore restore;
	_cur_palette.palette[10] = Colour(90, 90, 90);
	_cur_palette.palette[11] = Colour(200, 200, 200);
	_cur_palette.palette[12] = Colour(30, 140, 60);

	const World3DGuiAlphaOverlay suppressed = Compose(true);

	/* The toolbar is opaque GUI. */
	for (int y = 0; y < TOOLBAR_HEIGHT; ++y) {
		for (int x = 0; x < WIDTH; ++x) {
			INFO("toolbar " << x << "," << y);
			CHECK(AlphaAt(suppressed, x, y) == 255);
		}
	}

	/* The viewport is a transparent hole, except where the window covers it. */
	size_t transparent = 0;
	size_t opaque = 0;
	for (int y = TOOLBAR_HEIGHT; y < HEIGHT; ++y) {
		for (int x = 0; x < WIDTH; ++x) {
			const bool in_window = x >= 4 && x < 14 && y >= TOOLBAR_HEIGHT + 4 && y < TOOLBAR_HEIGHT + 10;
			const uint8_t alpha = AlphaAt(suppressed, x, y);
			INFO("viewport " << x << "," << y);
			if (in_window) {
				CHECK(alpha == 255);
				++opaque;
			} else {
				CHECK(alpha == 0);
				++transparent;
			}
		}
	}
	CHECK(transparent == static_cast<size_t>(WIDTH) * (HEIGHT - TOOLBAR_HEIGHT) - 60);
	CHECK(opaque == 60);
}

TEST_CASE("W05-003 the GUI pixels are identical to the classic baseline")
{
	ScreenRestore restore;
	_cur_palette.palette[10] = Colour(90, 90, 90);
	_cur_palette.palette[11] = Colour(200, 200, 200);
	_cur_palette.palette[12] = Colour(30, 140, 60);

	const World3DGuiAlphaOverlay suppressed = Compose(true);
	const World3DGuiAlphaOverlay classic = Compose(false);

	/* Everything outside the viewport hole is byte-for-byte what the classic
	 * composition produced: suppressing the viewport changes nothing else. */
	size_t compared = 0;
	for (int y = 0; y < HEIGHT; ++y) {
		for (int x = 0; x < WIDTH; ++x) {
			const bool in_viewport_hole = y >= TOOLBAR_HEIGHT && !(x >= 4 && x < 14 && y >= TOOLBAR_HEIGHT + 4 && y < TOOLBAR_HEIGHT + 10);
			if (in_viewport_hole) continue;
			const size_t offset = (static_cast<size_t>(y) * suppressed.pitch + x) * 4u;
			INFO("gui pixel " << x << "," << y);
			for (int channel = 0; channel < 4; ++channel) {
				CHECK(suppressed.premultiplied_rgba[offset + channel] == classic.premultiplied_rgba[offset + channel]);
			}
			++compared;
		}
	}
	CHECK(compared == static_cast<size_t>(WIDTH) * TOOLBAR_HEIGHT + 60);

	/* And the classic composition has no transparent viewport at all. */
	CHECK(AlphaAt(classic, WIDTH / 2, HEIGHT - 1) == 255);
	CHECK(AlphaAt(suppressed, WIDTH / 2, HEIGHT - 1) == 0);
}

TEST_CASE("W05-003 the predicate is what decides the hole")
{
	/* The draw path asks the W05-002 predicate; these are the states it can
	 * be in around the main viewport. */
	World3D::ViewportState state;
	state.kind = World3D::ViewportKind::MainWorld;
	state.is_principal_game_viewport = true;
	state.renderer_active = true;
	state.normal_game = true;
	CHECK(World3D::IsWorld3DViewport(state));

	state.renderer_active = false;
	CHECK_FALSE(World3D::IsWorld3DViewport(state));
	state.renderer_active = true;
	state.kind = World3D::ViewportKind::SecondaryViewport;
	state.is_principal_game_viewport = false;
	CHECK_FALSE(World3D::IsWorld3DViewport(state));
}
