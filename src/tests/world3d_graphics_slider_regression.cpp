/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../stdafx.h"
#include "../3rdparty/catch2/catch.hpp"
#include "../blitter/factory.hpp"
#include "../core/backup_type.hpp"
#include "../gfx_func.h"
#include "../palette_func.h"
#include "../slider_func.h"
#include "../strings_func.h"
#include "../video/cocoa/world3d_gui_matte_observer.h"
#include "../window_gui.h"

TEST_CASE("Graphics slider triangular fill preserves a valid GUI matte", "[.world3d-raster]")
{
	/* Fresh-process CPU raster regression: the same single-top-vertex wedge
	 * emitted by DrawSliderWidget, without language, sprites or a Cocoa window. */
	auto *blitter = BlitterFactory::SelectBlitter("32bpp-simple");
	REQUIRE(blitter != nullptr);
	constexpr int width = 8, height = 8;
	std::vector<uint8_t> pixels(width * height * 4, 0);
	std::vector<uint8_t> black(pixels.size()), white(pixels.size());
	DrawPixelInfo surface{pixels.data(), 0, 0, width, height, width, ZoomLevel::Min};
	AutoRestoreBackup screen(_screen, surface);
	AutoRestoreBackup dpi(_cur_dpi, &surface);
	AutoRestoreBackup palette(_cur_palette);
	_cur_palette.palette[10] = Colour(20, 40, 60);

	World3DGuiMatteObserverScope observer({blitter, pixels.data(), width, height, width, 1,
		{0, 0, width, height}, black, white, true});
	REQUIRE(observer.IsActive());
	const std::array<Point, 3> wedge{{{1, 6}, {6, 1}, {6, 6}}};
	GfxFillPolygon(wedge, PixelColour{10});
	const auto result = observer.End();
	CHECK(result.valid);
	CHECK(result.rejected_operations == 0);
	CHECK(result.first_rejection == World3DGuiMatteObserverRejection::None);
	CHECK(result.mirrored_operations > 0);

	/* Hand-derived coverage: y=1 is empty; y=2..5 contain 1,2,3,4 pixels.
	 * This also prevents a fix that simply skips the whole polygon. */
	for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
		const bool filled = y >= 2 && y < 6 && x >= 7 - y && x < 6;
		const size_t offset = (y * width + x) * 4;
		CHECK(pixels[offset] == (filled ? 60 : 0));
		if (filled) {
			CHECK(black[offset] == 60);
			CHECK(white[offset] == 60);
		}
	}
}

TEST_CASE("Complete graphics slider preserves a valid GUI matte", "[.world3d-raster]")
{
	/* Fresh-process raster check of the real wedge, outline and framed handle. */
	auto *blitter = BlitterFactory::SelectBlitter("32bpp-simple");
	REQUIRE(blitter != nullptr);
	constexpr int width = 80, height = 32;
	std::vector<uint8_t> pixels(width * height * 4, 0);
	std::vector<uint8_t> black(pixels.size()), white(pixels.size());
	DrawPixelInfo surface{pixels.data(), 0, 0, width, height, width, ZoomLevel::Min};
	AutoRestoreBackup screen(_screen, surface);
	AutoRestoreBackup dpi(_cur_dpi, &surface);
	AutoRestoreBackup palette(_cur_palette);
	AutoRestoreBackup scale(_gui_scale, 100);
	AutoRestoreBackup direction(_current_text_dir, TD_LTR);
	/* Only bevel dimensions are read without labels; full GUI setup loads sprites. */
	AutoRestoreBackup bevel(WidgetDimensions::scaled.bevel, WidgetDimensions::unscaled.bevel);
	struct GradientRestore {
		std::array<Shade, 4> shades{Shade::Dark, Shade::Light, Shade::Lighter, Shade::Lightest};
		std::array<PixelColour, 4> previous{};
		GradientRestore()
		{
			for (size_t i = 0; i < this->shades.size(); ++i) {
				this->previous[i] = GetColourGradient(Colours::Grey, this->shades[i]);
				SetColourGradient(Colours::Grey, this->shades[i], PixelColour{uint8_t(10 + i)});
			}
		}
		~GradientRestore()
		{
			for (size_t i = 0; i < this->shades.size(); ++i) SetColourGradient(Colours::Grey, this->shades[i], this->previous[i]);
		}
	} gradient;
	for (unsigned i = 10; i < 14; ++i) _cur_palette.palette[i] = Colour(20 * i - 180, 20 * i - 180, 20 * i - 180);
	World3DGuiMatteObserverScope observer({blitter, pixels.data(), width, height, width, 1,
		{0, 0, width, height}, black, white, true});
	REQUIRE(observer.IsActive());
	DrawSliderWidget({2, 2, 77, 29}, Colours::Grey, Colours::Grey, TextColour::Black, 0, 100, 0, 50, nullptr);
	const auto result = observer.End();
	CHECK(result.valid);
	CHECK(result.rejected_operations == 0);
	CHECK(result.first_rejection == World3DGuiMatteObserverRejection::None);
	CHECK(result.mirrored_operations > 0);
}
