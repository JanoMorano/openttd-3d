/* Tests for the platform-neutral W02-011 GUI capture seam. */
#include "../stdafx.h"

#include "../3rdparty/catch2/catch.hpp"
#include "../video/cocoa/world3d_gui_frame_capture.h"
#include "../video/cocoa/world3d_gui_cursor_probe.h"
#include "../video/cocoa/world3d_gui_live_fixture.h"
#include "../video/cocoa/world3d_gui_alpha_overlay.h"
#include "../video/cocoa/world3d_gui_matte_observer.h"
#include "../video/cocoa/world3d_gui_matte_fixture.h"
#include "../video/cocoa/world3d_gui_runtime_overlay.h"
#include "../video/cocoa/world3d_gui_upload_cache.h"
#include "../world3d/viewport_eligibility.h"
#include "../blitter/32bpp_simple.hpp"
#include "../blitter/32bpp_anim.hpp"
#include "../spritecache.h"
#include "../palette_func.h"
#include "../table/sprites.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

struct World3DGuiRuntimeOverlayCollectorTestAccess {
	static const uint8_t *Black(const World3DGuiRuntimeOverlayCollector &collector) { return collector.black_bgra.data(); }
	static const uint8_t *White(const World3DGuiRuntimeOverlayCollector &collector) { return collector.white_bgra.data(); }
	static size_t StorageBytes(const World3DGuiRuntimeOverlayCollector &collector) { return collector.black_bgra.capacity() + collector.white_bgra.capacity() + collector.recycled_rgba.capacity() + sizeof(uint16_t) * (collector.black_animation.capacity() + collector.white_animation.capacity()); }
};

namespace {

World3DGuiFrameCaptureInput InputFor(std::vector<uint8_t> &pixels, World3DGuiCaptureRect dirty = {1, 0, 3, 2}, bool full_frame = false)
{
	return {pixels.data(), 3, 2, 5, 4, 3, 2, 6, 4, 7, dirty, full_frame};
}

World3DGuiFrameCaptureInput MakeInput(std::vector<uint8_t> &pixels, World3DGuiCaptureRect dirty = {1, 0, 3, 2}, bool full_frame = false)
{
	for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = static_cast<uint8_t>(i);
	CHECK(StampWorld3DGuiFramePaddingSentinel(pixels.data(), 3, 2, 5, 4));
	return InputFor(pixels, dirty, full_frame);
}

World3DGuiLiveFixture MakeLiveFixture()
{
	std::vector<uint8_t> pixels(5 * 2 * 4);
	World3DGuiFrameCapture baseline, update;
	REQUIRE(CaptureWorld3DGuiFrame(MakeInput(pixels, {0, 0, 3, 2}, true), baseline));
	pixels[(0 * 5 + 1) * 4] ^= 0x7F;
	REQUIRE(CaptureWorld3DGuiFrame(InputFor(pixels), update));
	World3DGuiLiveFixtureProbe probe;
	REQUIRE(probe.BeginBaselineStabilization());
	REQUIRE(probe.ArmBaselineCapture());
	REQUIRE(probe.CaptureBaseline(baseline, 0x1234, 1));
	REQUIRE(probe.BeginBaselineQuiescence());
	REQUIRE(probe.ArmGuiUpdate(3, 4));
	REQUIRE(probe.CaptureUpdate(update, 0x1234, 1));
	return probe.GetFixture();
}

void CaptureStabilizedBaseline(World3DGuiLiveFixtureProbe &probe, const World3DGuiFrameCapture &baseline)
{
	REQUIRE(probe.BeginBaselineStabilization());
	REQUIRE(probe.ArmBaselineCapture());
	REQUIRE(probe.CaptureBaseline(baseline, 0x1234, 1));
}

uint8_t CursorAlpha(uint32_t x, uint32_t y)
{
	static constexpr std::array<const char *, 16> rows{{
		"1000000000000000", "1F20000000000000", "1FF3000000000000", "1FFF300000000000",
		"1FFFF30000000000", "1FFFFF3000000000", "1FFFFFF300000000", "1FFFFFFF30000000",
		"1FFFFFFFF3000000", "100F000000000000", "000F000000000000", "000F000000000000",
		"000F000000000000", "000F000000000000", "0000000000000000", "0000000000000000",
	}};
	switch (rows[y][x]) { case '1': return 64; case '2': return 128; case '3': return 192; case 'F': return 255; default: return 0; }
}

uint8_t ComposeCursor(uint8_t source, uint8_t destination, uint8_t alpha)
{
	if (alpha == 0) return destination;
	if (alpha == 255) return source;
	return static_cast<uint8_t>((static_cast<int>(source - destination) * alpha) / 256 + destination);
}

World3DGuiCursorProbeFixture MakeCursorFixture()
{
	constexpr uint32_t width = 32;
	constexpr uint32_t height = 32;
	constexpr uint32_t pitch = 36;
	std::vector<uint8_t> before(static_cast<size_t>(pitch) * height * 4u, 0);
	for (uint32_t y = 0; y < height; ++y) for (uint32_t x = 0; x < pitch; ++x) {
		const size_t offset = (static_cast<size_t>(y) * pitch + x) * 4u;
		before[offset] = 20;
		before[offset + 1] = 30;
		before[offset + 2] = 40;
		before[offset + 3] = 255;
	}
	auto after = before;
	for (uint32_t y = 0; y < 16; ++y) for (uint32_t x = 0; x < 16; ++x) {
		const size_t offset = (static_cast<size_t>(y + 4) * pitch + x + 4) * 4u;
		const uint8_t alpha = CursorAlpha(x, y);
		after[offset] = ComposeCursor(0, before[offset], alpha);
		after[offset + 1] = ComposeCursor(206, before[offset + 1], alpha);
		after[offset + 2] = ComposeCursor(255, before[offset + 2], alpha);
		if (alpha != 0) after[offset + 3] = 255;
	}
	World3DGuiCursorProbe probe;
	const std::array<uint8_t, 4> grfid{{0x57, 0x32, 0x30, 0x31}};
	const std::array<uint8_t, 16> production_data_section_md5{{0xbe, 0x1f, 0x88, 0x87, 0x9a, 0x9f, 0x96, 0xea, 0xb9, 0x36, 0x4b, 0xf9, 0xf0, 0x90, 0x73, 0x4d}};
	REQUIRE(probe.CaptureBefore(before.data(), width, height, pitch, {4, 4, 20, 20}, false, 0xfeed, 7, 0x1234, "w02-011-cursor-alpha.grf", grfid, production_data_section_md5));
	REQUIRE(probe.CaptureAfter(after.data(), width, height, pitch, {4, 4, 20, 20}, true, 0xfeed, 7, 0x1234));
	REQUIRE(probe.Finalize(0xfeed, 0x1234, 7, 1, 32, 32, 64, 64));
	return probe.GetFixture();
}

struct SimplePixel {
	uint8_t r, g, b, a, m, v;
};

class WrongMatteBlitter : public Blitter_32bppSimple {
public:
	std::string_view GetName() override { return "32bpp-wrong"; }
};

struct MatteBuffers {
	std::vector<uint8_t> screen;
	std::vector<uint8_t> black;
	std::vector<uint8_t> white;
};

struct DrawingStateRestore {
	DrawPixelInfo screen = _screen;
	Palette palette = _cur_palette;
	~DrawingStateRestore()
	{
		_screen = this->screen;
		_cur_palette = this->palette;
	}
};

void SetTestScreen(std::vector<uint8_t> &pixels, int width, int height, int pitch)
{
	/* The GUI surface is drawn 1:1, exactly as openttd.cpp sets it up. */
	_screen = {pixels.data(), 0, 0, width, height, pitch, ZoomLevel::Min};
}

void InitialiseMatteOracle(std::vector<uint8_t> &pixels, bool white)
{
	for (int y = 0; y < 2; ++y) for (int x = 0; x < 3; ++x) {
		const size_t offset = (y * 5 + x) * 4u;
		std::fill_n(pixels.data() + offset, 3, white ? 255 : 0);
		pixels[offset + 3] = 255;
	}
}

void DrawObserverFixture(Blitter_32bppSimple &blitter, std::vector<uint8_t> &pixels)
{
	const int pitch = 5;
	SetTestScreen(pixels, 3, 2, pitch);
	blitter.SetPixel(pixels.data(), 0, 0, PixelColour{10});
	blitter.DrawRect(pixels.data() + 4, 2, 1, PixelColour{11});
	blitter.DrawLine(pixels.data(), 2, 0, 2, 0, 3, 2, PixelColour{12}, 1, 0);

	/* Blitter::Draw reads sprite_width * ScaleByZoom(1, zoom) source pixels per
	 * destination row and strides ScaleByZoom(1, zoom) of them per destination
	 * pixel, so bp.width must stay within UnScaleByZoom(sprite_width, zoom).
	 * These GUI sprites are stored 1:1, hence ZoomLevel::Min (stride 1) - any
	 * zoomed-out level would read past the arrays below. */
	const std::array<SimplePixel, 3> normal = {{{90, 60, 30, 0, 0, 0}, {120, 80, 40, 128, 0, 0}, {30, 140, 220, 255, 0, 0}}};
	std::array<uint8_t, 256> remap{};
	remap[1] = 13;
	Blitter::BlitterParams params{normal.data(), remap.data(), 0, 0, 3, 1, 3, 1, 0, 1, pixels.data(), pitch};
	blitter.Draw(&params, BlitterMode::Normal, ZoomLevel::Min);

	const std::array<SimplePixel, 1> mapped = {{{0, 0, 0, 128, 1, DEFAULT_BRIGHTNESS}}};
	params = {mapped.data(), remap.data(), 0, 0, 1, 1, 1, 1, 0, 0, pixels.data(), pitch};
	blitter.Draw(&params, BlitterMode::ColourRemap, ZoomLevel::Min);
	blitter.DrawColourMappingRect(pixels.data(), 1, 1, PALETTE_TO_TRANSPARENT);
}

World3DGuiMatteObserverConfig MatteConfig(Blitter_32bppSimple &blitter, MatteBuffers &buffers, World3DGuiCaptureRect dirty = {0, 0, 3, 2})
{
	return {&blitter, buffers.screen.data(), 3, 2, 5, 71, dirty, buffers.black, buffers.white, true};
}

World3DGuiRuntimeOverlayBeginInput RuntimeOverlayInput(Blitter_32bppSimple &blitter, std::vector<uint8_t> &screen)
{
	return {&blitter, screen.data(), 3, 2, 5, 3, 2, 3, 2, 71, {0, 0, 3, 2}, true};
}

std::string ReadSourceFile(const std::filesystem::path &path)
{
	std::ifstream stream(path);
	return {std::istreambuf_iterator<char>(stream), {}};
}

size_t CountSuppressionScopes(const std::string &source)
{
	const std::string scope = "World3DGuiMatteObserverSuppressionScope suppress;";
	size_t count = 0;
	for (size_t at = source.find(scope); at != std::string::npos; at = source.find(scope, at + scope.size())) ++count;
	return count;
}

/* Each production suppression must wrap exactly its own unmirrorable screen
 * operation: the scope declaration plus that one call and nothing else. */
bool HasBoundedBaselineRestoreScope(const std::string &source, const std::string &function, const std::string &indent, const std::string &operation)
{
	const std::string scope = "World3DGuiMatteObserverSuppressionScope suppress;";
	const size_t function_at = source.find(function);
	if (function_at == std::string::npos) return false;
	const size_t scope_at = source.find(scope, function_at);
	if (scope_at == std::string::npos) return false;
	const size_t begin = source.rfind(indent + "{\n", scope_at);
	const size_t end = source.find(indent + "}\n", scope_at);
	if (begin == std::string::npos || begin < function_at || end == std::string::npos) return false;
	const std::string body = source.substr(begin, end - begin);
	return body.find(scope) != std::string::npos && body.find(operation) != std::string::npos && body.find("MakeDirty") == std::string::npos && body.find("_cursor.visible") == std::string::npos && body.find("_chatmessage_visible") == std::string::npos && std::count(body.begin(), body.end(), ';') == 2;
}

} // namespace

TEST_CASE("W09-044 Classic viewport resumes when actual GUI collection is canceled")
{
	DrawingStateRestore restore;
	Blitter_32bppSimple blitter;
	std::vector<uint8_t> screen(3 * 2 * 4, 0);
	World3DGuiRuntimeOverlayCollector collector;
	const World3D::ViewportState viewport{World3D::ViewportKind::MainWorld, true, true, true, false, false};
	CHECK(World3D::ShouldDrawClassicViewport(viewport, collector.IsCollecting()));
	REQUIRE(collector.Begin({&blitter, screen.data(), 3, 2, 3, 3, 2, 3, 2, 71, {0, 0, 3, 2}, true}).error == World3DGuiRuntimeOverlayError::None);
	CHECK_FALSE(World3D::ShouldDrawClassicViewport(viewport, collector.IsCollecting()));
	REQUIRE(collector.Cancel(true).error == World3DGuiRuntimeOverlayError::None);
	CHECK(World3D::ShouldDrawClassicViewport(viewport, collector.IsCollecting()));
}

TEST_CASE("W09-043 actual collector preserves moving and erased GUI pixels")
{
	DrawingStateRestore restore;
	Blitter_32bppSimple blitter;
	_cur_palette.palette[10] = Colour(3, 5, 7);
	for (uint32_t scale : {1u, 2u}) {
		std::vector<uint8_t> screen(133 * 4 * 4, 0);
		World3DGuiRuntimeOverlayCollector collector;
		for (uint32_t frame = 0; frame < 3; ++frame) {
			REQUIRE(collector.Begin({&blitter, screen.data(), 130, 4, 133, 130 / scale, 4 / scale,
				130, 4, 71, {0, 0, 130, 4}, true}).error == World3DGuiRuntimeOverlayError::None);
			SetTestScreen(screen, 130, 4, 133);
			blitter.SetPixel(screen.data(), 129, 0, PixelColour{10});
			if (frame < 2) blitter.DrawRect(screen.data() + frame * 64 * 4, 64, 1, PixelColour{10});
			if (frame < 2) blitter.SetPixel(screen.data(), 63 + frame, 1, PixelColour{10});
			const std::array<SimplePixel, 1> translucent{{{120, 80, 40, 128, 0, 0}}};
			std::array<uint8_t, 256> remap{};
			Blitter::BlitterParams sprite{translucent.data(), remap.data(), 0, 0, 1, 1, 1, 1, 0, 2, screen.data(), 133};
			if (frame < 2) blitter.Draw(&sprite, BlitterMode::Normal, ZoomLevel::Min);
			REQUIRE(collector.End({130 / scale, 4 / scale, 130, 4, 71, true}).error == World3DGuiRuntimeOverlayError::None);
			World3DGuiRuntimeOverlayError error;
			auto publication = collector.Consume(true, error);
			REQUIRE(publication);
			for (size_t x : {0u, 63u, 64u, 127u}) {
				const std::vector<uint8_t> want = (frame == 0 && x < 64) || (frame == 1 && x >= 64) ?
					std::vector<uint8_t>{3, 5, 7, 255} : std::vector<uint8_t>{0, 0, 0, 0};
				CHECK(std::vector<uint8_t>(publication->overlay.premultiplied_rgba.begin() + x * 4,
					publication->overlay.premultiplied_rgba.begin() + x * 4 + 4) == want);
			}
			const size_t partial = 133 * 2 * 4;
			const std::vector<uint8_t> want_partial = frame < 2 ? std::vector<uint8_t>{60, 40, 20, 128} : std::vector<uint8_t>{0, 0, 0, 0};
			CHECK(std::vector<uint8_t>(publication->overlay.premultiplied_rgba.begin() + partial,
				publication->overlay.premultiplied_rgba.begin() + partial + 4) == want_partial);
			for (uint32_t x : {0u, 63u, 64u, 65u, 129u}) {
				const size_t p = (133 + x) * 4u;
				const std::vector<uint8_t> want = frame < 2 && x == 63 + frame ?
					std::vector<uint8_t>{3, 5, 7, 255} : std::vector<uint8_t>{0, 0, 0, 0};
				CHECK(std::vector<uint8_t>(publication->overlay.premultiplied_rgba.begin() + p,
					publication->overlay.premultiplied_rgba.begin() + p + 4) == want);
			}
			CHECK(ValidateWorld3DGuiAlphaOverlay(publication->overlay));
			CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
			REQUIRE(collector.Recycle(std::move(*publication), true));
		}
	}
}

TEST_CASE("W09-043 owned matte reconstruction rejects malformed metadata and padding")
{
	for (uint32_t fault = 0; fault < 6; ++fault) {
		std::vector<uint8_t> black(3 * 2 * 4, 0), white(3 * 2 * 4, 255);
		REQUIRE(StampWorld3DGuiFramePaddingSentinel(black.data(), 2, 2, 3, 4));
		REQUIRE(StampWorld3DGuiFramePaddingSentinel(white.data(), 2, 2, 3, 4));
		World3DGuiFrameCaptureInput input{black.data(), 2, 2, 3, 4, 2, 2, 2, 2, 71, {0, 0, 2, 2}, true};
		if (fault == 0) black[8] ^= 1;
		if (fault == 1) white.pop_back();
		if (fault == 2) input.view_generation = 0;
		if (fault == 3) input.dirty.right = 3;
		if (fault == 4) input.bgra = white.data();
		if (fault == 5) {black[0] = 255;white[0] = 0;}
		World3DGuiAlphaOverlay overlay;
		overlay.generation = 99;
		CHECK_FALSE(ReconstructWorld3DGuiAlphaOverlay(input, std::move(black), std::move(white), overlay));
		CHECK(overlay.generation == 99);
	}
}

TEST_CASE("W09-043 owned matte reconstruction rejects aliased input ownership")
{
	std::vector<uint8_t> pixels(4, 255);
	World3DGuiFrameCaptureInput input{pixels.data(), 1, 1, 1, 4, 1, 1, 1, 1, 71, {0, 0, 1, 1}, true};
	World3DGuiAlphaOverlay overlay;
	CHECK_FALSE(ReconstructWorld3DGuiAlphaOverlay(input, std::move(pixels), std::move(pixels), overlay));
	CHECK(pixels == std::vector<uint8_t>{255, 255, 255, 255});
	CHECK(overlay.premultiplied_rgba.empty());
}

TEST_CASE("W09-043 recycled RGBA input cannot alias either owned matte")
{
	for (bool use_white : {false, true}) {
		std::vector<uint8_t> black(4, 0), white(4, 255);
		World3DGuiFrameCaptureInput input{black.data(), 1, 1, 1, 4, 1, 1, 1, 1, 71, {0, 0, 1, 1}, true};
		World3DGuiAlphaOverlay overlay;
		auto &scratch = use_white ? white : black;
		CHECK_FALSE(ReconstructWorld3DGuiAlphaOverlay(input, std::move(black), std::move(white), overlay, std::move(scratch)));
		CHECK(black == std::vector<uint8_t>{0, 0, 0, 0});
		CHECK(white == std::vector<uint8_t>{255, 255, 255, 255});
		CHECK(overlay.premultiplied_rgba.empty());
	}
}

TEST_CASE("W09-043 recycled scratch cannot corrupt a previous destination overlay")
{
	for (unsigned plane = 0; plane < 3; ++plane) {
		World3DGuiAlphaOverlay overlay{1, 1, 1, {0, 0, 1, 1}, 89,
			{3, 5, 7, 255}, {3, 5, 7, 255}, {7, 5, 3, 255}, 0, {}};
		overlay.alpha_histogram[255] = 1;
		REQUIRE(ValidateWorld3DGuiAlphaOverlay(overlay));
		const auto previous = overlay;
		std::vector<uint8_t> black{255, 0, 0, 255}, white{0, 255, 255, 255};
		World3DGuiFrameCaptureInput input{black.data(), 1, 1, 1, 4, 1, 1, 1, 1, 71, {0, 0, 1, 1}, true};
		auto &scratch = plane == 0 ? overlay.black_bgra : plane == 1 ? overlay.white_bgra : overlay.premultiplied_rgba;
		CHECK_FALSE(ReconstructWorld3DGuiAlphaOverlay(input, std::move(black), std::move(white), overlay, std::move(scratch)));
		CHECK(overlay.width == previous.width);
		CHECK(overlay.height == previous.height);
		CHECK(overlay.pitch == previous.pitch);
		CHECK(overlay.dirty.left == previous.dirty.left);
		CHECK(overlay.dirty.top == previous.dirty.top);
		CHECK(overlay.dirty.right == previous.dirty.right);
		CHECK(overlay.dirty.bottom == previous.dirty.bottom);
		CHECK(overlay.generation == previous.generation);
		CHECK(overlay.black_bgra == previous.black_bgra);
		CHECK(overlay.white_bgra == previous.white_bgra);
		CHECK(overlay.premultiplied_rgba == previous.premultiplied_rgba);
		CHECK(overlay.max_matte_residual == previous.max_matte_residual);
		CHECK(overlay.alpha_histogram == previous.alpha_histogram);
	}
}

TEST_CASE("W09-043 recycled storage stays within three planes when resized")
{
	DrawingStateRestore restore;
	Blitter_32bppSimple blitter;
	World3DGuiRuntimeOverlayCollector collector;
	for (uint32_t width : {8u, 9u, 7u}) {
		const size_t bytes = size_t(width) * 4 * 4;
		std::vector<uint8_t> screen(bytes, 0);
		REQUIRE(collector.Begin({&blitter, screen.data(), width, 4, width, width, 4, width, 4,
			71, {0, 0, int(width), 4}, true}).error == World3DGuiRuntimeOverlayError::None);
		CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::StorageBytes(collector) <= bytes * 3);
		SetTestScreen(screen, width, 4, width);
		blitter.SetPixel(screen.data(), width - 1, 0, PixelColour{0});
		REQUIRE(collector.End({width, 4, width, 4, 71, true}).error == World3DGuiRuntimeOverlayError::None);
		World3DGuiRuntimeOverlayError error;
		auto publication = collector.Consume(true, error);
		REQUIRE(publication);
		REQUIRE(collector.Recycle(std::move(*publication), true));
		CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::StorageBytes(collector) <= bytes * 3);
	}
}

TEST_CASE("W09-043 recycled matte storage remains owned and observer-safe")
{
	DrawingStateRestore restore;
	Blitter_32bppSimple blitter;
	std::vector<uint8_t> screen(5 * 2 * 4, 0);
	World3DGuiRuntimeOverlayCollector collector;
	REQUIRE(collector.Begin({&blitter, screen.data(), 3, 2, 5, 3, 2, 3, 2, 71, {0, 0, 3, 2}, true}).error == World3DGuiRuntimeOverlayError::None);
	const auto *black = World3DGuiRuntimeOverlayCollectorTestAccess::Black(collector);
	SetTestScreen(screen, 3, 2, 5);
	blitter.SetPixel(screen.data(), 1, 1, PixelColour{0});
	REQUIRE(collector.End({3, 2, 3, 2, 71, true}).error == World3DGuiRuntimeOverlayError::None);
	World3DGuiRuntimeOverlayError error;
	auto publication = collector.Consume(true, error);
	REQUIRE(publication);
	const auto *rgba = publication->overlay.premultiplied_rgba.data();
	CHECK_FALSE(collector.Recycle(std::move(*publication), false));
	REQUIRE(collector.Recycle(std::move(*publication), true));
	CHECK_FALSE(collector.Recycle(std::move(*publication), true));
	REQUIRE(collector.Begin({&blitter, screen.data(), 3, 2, 5, 3, 2, 3, 2, 71, {0, 0, 3, 2}, true}).error == World3DGuiRuntimeOverlayError::None);
	CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::Black(collector) == black);
	CHECK_FALSE(collector.Recycle(std::move(*publication), true));
	blitter.SetPixel(screen.data(), 2, 1, PixelColour{0});
	REQUIRE(collector.End({3, 2, 3, 2, 71, true}).error == World3DGuiRuntimeOverlayError::None);
	publication = collector.Consume(true, error);
	REQUIRE(publication);
	CHECK(publication->overlay.premultiplied_rgba.data() == rgba);
	const size_t erased = (5 + 1) * 4;
	CHECK(std::vector<uint8_t>(publication->overlay.premultiplied_rgba.begin() + erased,
		publication->overlay.premultiplied_rgba.begin() + erased + 4) == std::vector<uint8_t>{0, 0, 0, 0});
}

TEST_CASE("W09-043 logical canvas clears recycled content before physical expansion")
{
	DrawingStateRestore restore;
	Blitter_32bppSimple blitter;
	_cur_palette.palette[10] = Colour(3, 5, 7);
	std::vector<uint8_t> screen(5 * 2 * 4, 0);
	World3DGuiRuntimeOverlayCollector collector;
	for (uint32_t frame = 0; frame < 2; ++frame) {
		REQUIRE(collector.Begin({&blitter, screen.data(), 3, 2, 5, 3, 2, 6, 4, 71, {0, 0, 3, 2}, true}).error == World3DGuiRuntimeOverlayError::None);
		SetTestScreen(screen, 3, 2, 5);
		blitter.SetPixel(screen.data(), frame, 0, PixelColour{10});
		REQUIRE(collector.End({3, 2, 6, 4, 71, true}).error == World3DGuiRuntimeOverlayError::None);
		World3DGuiRuntimeOverlayError error;
		auto publication = collector.Consume(true, error);
		REQUIRE(publication);
		for (size_t x : {0u, 1u, 2u, 3u}) {
			const std::vector<uint8_t> want = x / 2 == frame ? std::vector<uint8_t>{3, 5, 7, 255} : std::vector<uint8_t>{0, 0, 0, 0};
			const auto &rgba = publication->overlay.premultiplied_rgba;
			CHECK(std::vector<uint8_t>(rgba.begin() + x * 4, rgba.begin() + x * 4 + 4) == want);
		}
		REQUIRE(collector.Recycle(std::move(*publication), true));
	}
}

TEST_CASE("W09-043 wide opaque rows erase exactly after RGBA storage reuse")
{
	DrawingStateRestore restore;
	Blitter_32bppSimple blitter;
	_cur_palette.palette[10] = Colour(3, 5, 7);
	for (uint32_t scale : {1u, 2u}) {
		std::vector<uint8_t> screen(1031 * 2 * 4, 0);
		World3DGuiRuntimeOverlayCollector collector;
		for (uint32_t frame = 0; frame < 2; ++frame) {
			REQUIRE(collector.Begin({&blitter, screen.data(), 1026, 2, 1031, 1026 / scale, 2 / scale,
				1026, 2, 71, {0, 0, 1026, 2}, true}).error == World3DGuiRuntimeOverlayError::None);
			SetTestScreen(screen, 1026, 2, 1031);
			if (frame == 0) blitter.DrawRect(screen.data(), 1026, 1, PixelColour{10});
			else blitter.SetPixel(screen.data(), 1000, 1, PixelColour{10});
			REQUIRE(collector.End({1026 / scale, 2 / scale, 1026, 2, 71, true}).error == World3DGuiRuntimeOverlayError::None);
			World3DGuiRuntimeOverlayError error;
			auto publication = collector.Consume(true, error);
			REQUIRE(publication);
			for (size_t x : {0u, 63u, 64u, 255u, 256u, 511u, 1023u, 1025u}) {
				const auto &rgba = publication->overlay.premultiplied_rgba;
				const std::vector<uint8_t> want = frame == 0 ? std::vector<uint8_t>{3, 5, 7, 255} : std::vector<uint8_t>{0, 0, 0, 0};
				CHECK(std::vector<uint8_t>(rgba.begin() + x * 4, rgba.begin() + x * 4 + 4) == want);
			}
			REQUIRE(collector.Recycle(std::move(*publication), true));
		}
	}
}

TEST_CASE("W09-043 mixed GUI rows classify each block once and preserve exact pixels")
{
	DrawingStateRestore restore;Blitter_32bppSimple blitter;_cur_palette.palette[10]=Colour(3,5,7);
	for(uint32_t width:{2u,1024u,2050u})for(uint32_t scale:{1u,2u}) {
		const uint32_t pitch=width+3,height=2;std::vector<uint8_t> screen(size_t(pitch)*height*4);
		World3DGuiRuntimeOverlayCollector collector;
		REQUIRE(collector.Begin({&blitter,screen.data(),width,height,pitch,width/scale,height/scale,width,height,71,{0,0,int(width),int(height)},true}).error==World3DGuiRuntimeOverlayError::None);
		SetTestScreen(screen,width,height,pitch);
		for(uint32_t y=0;y<height;++y)for(uint32_t x=1;x<width;x+=17)blitter.SetPixel(screen.data(),x,y,PixelColour{10});
		REQUIRE(collector.End({width/scale,height/scale,width,height,71,true}).error==World3DGuiRuntimeOverlayError::None);
		World3DGuiRuntimeOverlayError error;auto publication=collector.Consume(true,error);REQUIRE(publication);
		const auto &overlay=publication->overlay;std::vector<uint8_t> expected(screen.size(),0);
		for(uint32_t y=0;y<height;++y)for(uint32_t x=1;x<width;x+=17) {
			const size_t p=(size_t(y)*pitch+x)*4;expected[p]=3;expected[p+1]=5;expected[p+2]=7;expected[p+3]=255;
		}
		REQUIRE(StampWorld3DGuiFramePaddingSentinel(expected.data(),width,height,pitch,4));
		CHECK(overlay.premultiplied_rgba==expected);
		CHECK(overlay.block_probes<=uint64_t(height)*((width+1023)/1024));
	}
}

TEST_CASE("W09-043 TARGET_A actual collector CPU characterization", "[.benchmark]")
{
	DrawingStateRestore restore;
	Blitter_32bppSimple blitter;
	_cur_palette.palette[10] = Colour(3, 5, 7);
	constexpr uint32_t width = 3840, height = 2160, pitch = 3844;
	std::vector<uint8_t> screen(size_t(pitch) * height * 4, 0);
	World3DGuiRuntimeOverlayCollector collector;
	std::vector<double> milliseconds;
	for (uint32_t frame = 0; frame < 7; ++frame) {
		const auto start = std::chrono::steady_clock::now();
		REQUIRE(collector.Begin({&blitter, screen.data(), width, height, pitch, 1920, 1080,
			width, height, 71, {0, 0, width, height}, true}).error == World3DGuiRuntimeOverlayError::None);
		const auto begun = std::chrono::steady_clock::now();
		SetTestScreen(screen, width, height, pitch);
		blitter.DrawRect(screen.data(), width, 100, PixelColour{10});
		const auto drawn = std::chrono::steady_clock::now();
		REQUIRE(collector.End({1920, 1080, width, height, 71, true}).error == World3DGuiRuntimeOverlayError::None);
		const auto ended = std::chrono::steady_clock::now();
		World3DGuiRuntimeOverlayError error;
		auto publication = collector.Consume(true, error);
		REQUIRE(publication);
		const double ms = std::chrono::duration<double, std::milli>(ended - start).count();
		fmt::print("W09-043 sample={} begin_ms={} draw_ms={} end_ms={} total_ms={}\n", frame,
			std::chrono::duration<double, std::milli>(begun - start).count(),
			std::chrono::duration<double, std::milli>(drawn - begun).count(),
			std::chrono::duration<double, std::milli>(ended - drawn).count(), ms);
		if (frame > 1) milliseconds.push_back(ms);
		CHECK(publication->overlay.alpha_histogram[255] == width * 100);
		CHECK(publication->overlay.alpha_histogram[0] == width * (height - 100));
		REQUIRE(collector.Recycle(std::move(*publication), true));
	}
	std::sort(milliseconds.begin(), milliseconds.end());
	INFO("Actual CPU collector wall-time characterization, not native GPU/soak acceptance");
	CHECK(milliseconds.back() <= 4.0);
}

TEST_CASE("W09-040 logical GUI mattes expand to the physical drawable before publication")
{
	DrawingStateRestore restore;
	Blitter_32bppSimple blitter;
	_cur_palette.palette[10] = Colour(3, 5, 7);
	for (const auto dirty : {World3DGuiCaptureRect{0, 0, 3, 2}, World3DGuiCaptureRect{1, 1, 2, 2}}) {
		std::vector<uint8_t> screen(5 * 2 * 4, 0);
		World3DGuiRuntimeOverlayCollector collector;
		REQUIRE(collector.Begin({&blitter, screen.data(), 3, 2, 5, 3, 2, 6, 4, 71, dirty, true}).error == World3DGuiRuntimeOverlayError::None);
		SetTestScreen(screen, 3, 2, 5);
		blitter.SetPixel(screen.data(), 1, 1, PixelColour{10});
		REQUIRE(collector.End({3, 2, 6, 4, 71, true}).error == World3DGuiRuntimeOverlayError::None);
		World3DGuiRuntimeOverlayError error;
		auto publication = collector.Consume(true, error);
		REQUIRE(publication);
		const auto &overlay = publication->overlay;
		CHECK(overlay.width == 6);
		CHECK(overlay.height == 4);
		CHECK(overlay.pitch == 6);
		/* W09-046: only finalRGBA expands; source mattes retain their padded canvas. */
		CHECK(overlay.black_bgra.empty());
		CHECK(overlay.white_bgra.size() == 5 * 2 * 4);
		CHECK(overlay.dirty.left == dirty.left * 2);
		CHECK(overlay.dirty.top == dirty.top * 2);
		CHECK(overlay.dirty.right == dirty.right * 2);
		CHECK(overlay.dirty.bottom == dirty.bottom * 2);
		for (size_t y = 0; y < 4; ++y) for (size_t x = 0; x < 6; ++x) {
			const size_t p = (y * 6 + x) * 4;
			const std::vector<uint8_t> want = x >= 2 && x < 4 && y >= 2 ?
				std::vector<uint8_t>{3, 5, 7, 255} : std::vector<uint8_t>{0, 0, 0, 0};
			CHECK(std::vector<uint8_t>(overlay.premultiplied_rgba.begin() + p, overlay.premultiplied_rgba.begin() + p + 4) == want);
		}
		CHECK(ValidateWorld3DGuiAlphaOverlay(overlay));
		CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
	}
}

TEST_CASE("W09-046 source mattes retain padding while exact RGBA scales and recycles")
{
	DrawingStateRestore restore;Blitter_32bppSimple blitter;
	_cur_palette.palette[10]=Colour(3,5,7);
	for(const auto [w,h]:std::array<std::pair<uint32_t,uint32_t>,2>{{{6,4},{4,3}}}) {
		std::vector<uint8_t> screen(5*2*4,0);World3DGuiRuntimeOverlayCollector collector;
		for(uint32_t frame=0;frame<3;++frame) {
			REQUIRE(collector.Begin({&blitter,screen.data(),3,2,5,3,2,w,h,71,{0,0,3,2},true}).error==World3DGuiRuntimeOverlayError::None);
			SetTestScreen(screen,3,2,5);blitter.SetPixel(screen.data(),1,0,PixelColour{10});
			const std::array<SimplePixel,1> translucent{{{120,80,40,128,0,0}}};std::array<uint8_t,256> remap{};
			Blitter::BlitterParams sprite{translucent.data(),remap.data(),0,0,1,1,1,1,0,0,screen.data(),5};
			if(frame<2) {blitter.Draw(&sprite,BlitterMode::Normal,ZoomLevel::Min);blitter.SetPixel(screen.data(),frame,1,PixelColour{10});}
			REQUIRE(collector.End({3,2,w,h,71,true}).error==World3DGuiRuntimeOverlayError::None);
			World3DGuiRuntimeOverlayError error;auto publication=collector.Consume(true,error);REQUIRE(publication);
			const auto &overlay=publication->overlay;
			CHECK(overlay.black_bgra.empty());CHECK(overlay.white_bgra.size()==40);CHECK(overlay.premultiplied_rgba.size()==size_t(w)*h*4);
			CHECK(overlay.matte_width==3);CHECK(overlay.matte_height==2);CHECK(overlay.matte_pitch==5);
			for(uint32_t y=0;y<h;++y)for(uint32_t x=0;x<w;++x) {
				const uint32_t sx=x*3/w,sy=y*2/h;
				const std::array<uint8_t,4> expected=(sy==0 && sx==1) || (frame<2 && sy==1 && sx==frame)?std::array<uint8_t,4>{3,5,7,255}:
					(frame<2 && sx==0 && sy==0?std::array<uint8_t,4>{60,40,20,128}:std::array<uint8_t,4>{0,0,0,0});
				CHECK(std::equal(expected.begin(),expected.end(),overlay.premultiplied_rgba.begin()+(size_t(y)*w+x)*4));
			}
			CHECK(ValidateWorld3DGuiAlphaOverlay(overlay));
			auto invalid=overlay;invalid.white_bgra.pop_back();CHECK_FALSE(ValidateWorld3DGuiAlphaOverlay(invalid));
			invalid=overlay;invalid.matte_pitch=2;CHECK_FALSE(ValidateWorld3DGuiAlphaOverlay(invalid));
			REQUIRE(collector.Recycle(std::move(*publication),true));
		}
		REQUIRE(collector.Reset(true).error==World3DGuiRuntimeOverlayError::None);
		CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::StorageBytes(collector)==0);
	}
}

TEST_CASE("W09-040 expansion rejects corrupt source matte padding before discarding it")
{
	DrawingStateRestore restore;
	Blitter_32bppSimple blitter;
	std::vector<uint8_t> screen(5 * 2 * 4, 0);
	World3DGuiRuntimeOverlayCollector collector;
	REQUIRE(collector.Begin({&blitter, screen.data(), 3, 2, 5, 3, 2, 6, 4, 71, {0, 0, 3, 2}, true}).error == World3DGuiRuntimeOverlayError::None);
	SetTestScreen(screen, 3, 2, 5);
	blitter.SetPixel(screen.data(), 1, 1, PixelColour{10});
	const_cast<uint8_t *>(World3DGuiRuntimeOverlayCollectorTestAccess::Black(collector))[12] ^= 1;
	CHECK(collector.End({3, 2, 6, 4, 71, true}).error == World3DGuiRuntimeOverlayError::CaptureFailed);
	World3DGuiRuntimeOverlayError error;
	CHECK_FALSE(collector.Consume(true, error));
	CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
}

TEST_CASE("W09-040 nonHiDPI admission bounds the expanded physical plane before reading input")
{
	Blitter_32bppSimple blitter;
	std::array<uint32_t, 1> screen{};
	World3DGuiRuntimeOverlayCollector collector;
	CHECK(collector.Begin({&blitter, reinterpret_cast<uint8_t *>(screen.data()), 4097, 2048,
		4097, 4097, 2048, 8194, 4096, 71, {0, 0, 4097, 2048}, true}).error == World3DGuiRuntimeOverlayError::AllocationTooLarge);
	CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
}

TEST_CASE("W09-039 runtime publication transfers the two actual matte allocations")
{
	DrawingStateRestore restore;
	Blitter_32bppSimple blitter;
	_cur_palette.palette[10] = Colour(3, 5, 7);
	for (uint32_t scale : {1u, 2u}) {
		std::vector<uint8_t> screen(8 * 4 * 4, 0);
		World3DGuiRuntimeOverlayCollector collector;
		REQUIRE(collector.Begin({&blitter, screen.data(), 6, 4, 8, 6 / scale, 4 / scale,
			6, 4, 71, {0, 0, 6, 4}, true}).error == World3DGuiRuntimeOverlayError::None);
		const auto *black = World3DGuiRuntimeOverlayCollectorTestAccess::Black(collector);
		const auto *white = World3DGuiRuntimeOverlayCollectorTestAccess::White(collector);
		SetTestScreen(screen, 6, 4, 8);
		blitter.SetPixel(screen.data(), 1, 1, PixelColour{10});
		REQUIRE(collector.End({6 / scale, 4 / scale, 6, 4, 71, true}).error == World3DGuiRuntimeOverlayError::None);
		World3DGuiRuntimeOverlayError error;
		auto publication = collector.Consume(true, error);
		REQUIRE(publication);
		CHECK(publication->overlay.premultiplied_rgba.data() == black);
		CHECK(publication->overlay.white_bgra.data() == white);
		const auto &rgba = publication->overlay.premultiplied_rgba;
		CHECK(std::vector<uint8_t>(rgba.begin() + 36, rgba.begin() + 40) == std::vector<uint8_t>{3, 5, 7, 255});
		CHECK(std::vector<uint8_t>(rgba.begin(), rgba.begin() + 4) == std::vector<uint8_t>{0, 0, 0, 0});
		CHECK(ValidateWorld3DGuiAlphaOverlay(publication->overlay));
		CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
	}
}

TEST_CASE("W09-039 GUI staging cache compares exact pitched pixels and commits only successful uploads")
{
	constexpr uint32_t width = 2051, height = 1029, pitch = 2055;
	World3DGuiUploadCache cache;
	REQUIRE(cache.Reset(width, height));
	std::vector<uint8_t> pixels(size_t(pitch) * height * 4u, 0xEA);
	std::vector<uint8_t> destination(size_t(width) * height * 4u, 0xCD);
	std::vector<uint8_t> covered(size_t(width) * height, 0);
	for (uint32_t y = 0; y < height; ++y) for (uint32_t x = 0; x < width; ++x)
		for (uint32_t c = 0; c < 4; ++c) pixels[(size_t(y) * pitch + x) * 4u + c] = uint8_t(x + y * 3 + c);
	const auto upload = [&](World3DGuiCaptureRect rect) {
		CHECK(uint64_t(rect.right - rect.left) * (rect.bottom - rect.top) * 4u <= 4194304u);
		for (int y = rect.top; y < rect.bottom; ++y) for (int x = rect.left; x < rect.right; ++x) {
			++covered[size_t(y) * width + x];
			std::copy_n(pixels.data() + (size_t(y) * pitch + x) * 4u, 4u,
				destination.data() + (size_t(y) * width + x) * 4u);
		}
		return true;
	};
	const World3DGuiCaptureRect full{0, 0, width, height};
	REQUIRE(cache.Update(pixels, pitch, full, upload));
	CHECK(cache.Last().bytes == 8441916u);
	CHECK(cache.Last().regions == 6);
	CHECK(std::all_of(covered.begin(), covered.end(), [](auto n) { return n == 1; }));
	REQUIRE(cache.Update(pixels, pitch, full, upload));
	CHECK(cache.Last().bytes == 0);
	CHECK(cache.Last().regions == 0);
	pixels[(size_t(1024) * pitch + 1024) * 4u] ^= 1;
	REQUIRE(cache.Update(pixels, pitch, full, upload));
	CHECK(cache.Last().bytes == 4);
	CHECK(cache.Last().regions == 1);
	/* Erase an old pixel and change the opposite border, as when a cursor moves. */
	std::fill_n(pixels.data() + (size_t(1024) * pitch + 1024) * 4u, 4u, 0);
	std::fill_n(pixels.data() + (size_t(height - 1) * pitch + width - 1) * 4u, 4u, 255);
	REQUIRE(cache.Update(pixels, pitch, full, upload));
	pixels[0] ^= 1;
	REQUIRE_FALSE(cache.Update(pixels, pitch, full, [](auto) { return false; }));
	REQUIRE(cache.Update(pixels, pitch, full, upload));
	CHECK(cache.Last().bytes == 4);
	for (uint32_t y = 0; y < height; ++y)
		CHECK(std::equal(destination.data() + size_t(y) * width * 4u,
			destination.data() + size_t(y + 1) * width * 4u, pixels.data() + size_t(y) * pitch * 4u));
	CHECK_FALSE(cache.Update(std::span<const uint8_t>(pixels.data(), 4), pitch, full, upload));
	CHECK_FALSE(cache.Update(pixels, width - 1, full, upload));
	CHECK_FALSE(cache.Update(pixels, pitch, {-1, 0, 1, 1}, upload));
	CHECK(cache.StorageBytes() <= 8441922u);
	CHECK_FALSE(cache.Reset(8193, 4096));
	CHECK_FALSE(cache.Reset(0, 1));
}

TEST_CASE("W09-039 partial GUI uploads do not validate unknown pixels or touch outside their dirty area")
{
	World3DGuiUploadCache cache;
	REQUIRE(cache.Reset(8, 4));
	std::vector<uint8_t> pixels(10 * 4 * 4, 0), destination(8 * 4 * 4, 0xCD);
	const auto upload = [&](auto rect) {
		for (int y = rect.top; y < rect.bottom; ++y)
			std::copy_n(pixels.data() + (y * 10 + rect.left) * 4u, (rect.right - rect.left) * 4u,
				destination.data() + (y * 8 + rect.left) * 4u);
		return true;
	};
	REQUIRE(cache.Update(pixels, 10, {1, 1, 2, 2}, upload));
	CHECK(cache.Last().bytes == 4);
	CHECK(destination[0] == 0xCD);
	REQUIRE(cache.Update(pixels, 10, {0, 0, 8, 4}, upload));
	CHECK(cache.Last().bytes == 128);
	CHECK(std::all_of(destination.begin(), destination.end(), [](auto n) { return n == 0; }));
	pixels[0] = 1;
	pixels[(2 * 10 + 2) * 4u] = 2;
	REQUIRE(cache.Update(pixels, 10, {2, 2, 3, 3}, upload));
	CHECK(cache.Last().bytes == 4);
	CHECK(destination[0] == 0);
	CHECK(destination[(2 * 8 + 2) * 4u] == 2);
	REQUIRE(cache.Update(pixels, 10, {0, 0, 8, 4}, upload));
	CHECK(cache.Last().bytes == 4);
	CHECK(destination[0] == 1);
}

TEST_CASE("W09-039 fullscreen GUI staging splits full initialization without omissions")
{
	World3DGuiUploadCache cache;
	REQUIRE(cache.Reset(6720, 3780));
	std::vector<uint8_t> pixels(101606400u, 0);
	std::vector<World3DGuiCaptureRect> regions;
	REQUIRE(cache.Update(pixels, 6720, {0, 0, 6720, 3780}, [&](auto rect) { regions.push_back(rect); return true; }));
	CHECK(cache.Last().bytes == 101606400u);
	CHECK(cache.Last().regions == 28);
	CHECK(cache.Last().largest_region_bytes == 4194304u);
	uint64_t area = 0;
	for (size_t i = 0; i < regions.size(); ++i) {
		const auto a = regions[i];
		CHECK(a.left >= 0); CHECK(a.top >= 0); CHECK(a.right <= 6720); CHECK(a.bottom <= 3780);
		area += uint64_t(a.right - a.left) * (a.bottom - a.top);
		for (size_t j = 0; j < i; ++j) {
			const auto b = regions[j];
			CHECK_FALSE((a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom));
		}
	}
	CHECK(area == 25401600u);
	REQUIRE(cache.Update(pixels, 6720, {0, 0, 6720, 3780}, [](auto) { FAIL("unchanged GUI uploaded"); return true; }));
	CHECK(cache.Last().bytes == 0);
}

TEST_CASE("W09-038 fullscreen GUI collector admits physical pixels through the matte limit")
{
	/* Reinstating the old64MiBcollector cap rejects the actual fullscreen;
	 * exceeding128MiBmust still fail before touching any screen bytes. */
	for (const auto [width, height, scale] : std::array<std::array<uint32_t, 3>, 3>{{
		{6720, 3780, 1}, {6720, 3780, 2}, {8192, 4096, 2},
	}}) {
		CAPTURE(width, height, scale);
		Blitter_32bppSimple blitter;
		std::vector<uint8_t> screen(size_t(width) * height * 4u, 0);
		World3DGuiRuntimeOverlayCollector collector;
		const auto status = collector.Begin({&blitter, screen.data(), width, height, width,
			width / scale, height / scale, width, height, 71,
			{0, 0, int(width), int(height)}, true});
		REQUIRE(status.error == World3DGuiRuntimeOverlayError::None);
		CHECK(collector.IsCollecting());
		CHECK(IsWorld3DGuiMatteObserverActive());
		CHECK(collector.Cancel(true).error == World3DGuiRuntimeOverlayError::None);
		CHECK_FALSE(collector.IsCollecting());
		CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
		CHECK(collector.PublicationSerial() == 0);
	}
}

TEST_CASE("W09-038 fullscreen GUI collector rejects excess including padded pitch")
{
	Blitter_32bppSimple blitter;
	std::array<uint32_t, 1> screen{};
	World3DGuiRuntimeOverlayCollector collector;
	for (const auto [width, height, pitch] : std::array<std::array<uint32_t, 3>, 3>{{
		{8193, 4096, 8193}, {8192, 4097, 8192}, {8192, 4096, 8193},
	}}) {
		CAPTURE(width, height, pitch);
		CHECK(collector.Begin({&blitter, reinterpret_cast<uint8_t *>(screen.data()), width,
			height, pitch, width, height, width, height, 71,
			{0, 0, int(width), int(height)}, true}).error == World3DGuiRuntimeOverlayError::AllocationTooLarge);
		CHECK_FALSE(collector.IsCollecting());
		CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
	}
	auto malformed = World3DGuiRuntimeOverlayBeginInput{&blitter,
		reinterpret_cast<uint8_t *>(screen.data()), 6720, 3780, 6720,
		3360, 1890, 6720, 3780, 71, {0, 0, 6720, 3780}, true};
	malformed.pitch = 6719;
	CHECK(collector.Begin(malformed).error == World3DGuiRuntimeOverlayError::InvalidInput);
	malformed.pitch = 6720;
	malformed.drawable_width = 3360;
	CHECK(collector.Begin(malformed).error == World3DGuiRuntimeOverlayError::InvalidInput);
	malformed.drawable_width = 6720;
	malformed.caller_is_main_thread = false;
	CHECK(collector.Begin(malformed).error == World3DGuiRuntimeOverlayError::NotMainThread);
	CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
}

TEST_CASE("World3D runtime overlay end status retains its fail-closed leaf")
{
	DrawingStateRestore restore;
	Blitter_32bppSimple blitter;
	std::vector<uint8_t> screen(5 * 2 * 4, 0);
	World3DGuiRuntimeOverlayCollector collector;
	REQUIRE(collector.Begin(RuntimeOverlayInput(blitter, screen)).error == World3DGuiRuntimeOverlayError::None);
	const auto status = collector.End({3, 2, 3, 2, 71, true});
	CHECK(status.error == World3DGuiRuntimeOverlayError::NoMirroredOperations);
	CHECK(status.mirrored_operations == 0);
	CHECK(status.rejected_operations == 0);
	CHECK(status.collection_active_at_end);
	CHECK(status.observer_owned_at_end);
	CHECK(status.observer_active_before_close);
	CHECK_FALSE(status.observer_active_after_close);
	CHECK(status.end_on_main_thread);
	CHECK(status.generation_matches_begin);
	CHECK(status.extent_matches_begin);
	CHECK(status.first_rejection == World3DGuiMatteObserverRejection::None);
	CHECK(DescribeWorld3DGuiRuntimeOverlayStatus(status) == "error=NoMirroredOperations mirrored_operations=0 rejected_operations=0 first_rejection=None end={collection_active=1 observer_owned=1 observer_active_before_close=1 observer_active_after_close=0 main_thread=1 generation_matches_begin=1 extent_matches_begin=1}");
	CHECK_FALSE(collector.IsCollecting());
}

TEST_CASE("World3D runtime overlay status names every terminal leaf")
{
	const std::array<std::pair<World3DGuiRuntimeOverlayError, const char *>, 14> names{{
		{World3DGuiRuntimeOverlayError::None, "None"}, {World3DGuiRuntimeOverlayError::NotMainThread, "NotMainThread"},
		{World3DGuiRuntimeOverlayError::AlreadyCollecting, "AlreadyCollecting"}, {World3DGuiRuntimeOverlayError::ExternalObserverActive, "ExternalObserverActive"},
		{World3DGuiRuntimeOverlayError::InvalidInput, "InvalidInput"}, {World3DGuiRuntimeOverlayError::AllocationTooLarge, "AllocationTooLarge"},
		{World3DGuiRuntimeOverlayError::AllocationFailed, "AllocationFailed"}, {World3DGuiRuntimeOverlayError::ObserverBeginFailed, "ObserverBeginFailed"},
		{World3DGuiRuntimeOverlayError::GenerationChanged, "GenerationChanged"}, {World3DGuiRuntimeOverlayError::ExtentChanged, "ExtentChanged"},
		{World3DGuiRuntimeOverlayError::ObserverRejected, "ObserverRejected"}, {World3DGuiRuntimeOverlayError::NoMirroredOperations, "NoMirroredOperations"},
		{World3DGuiRuntimeOverlayError::CaptureFailed, "CaptureFailed"}, {World3DGuiRuntimeOverlayError::ReconstructionFailed, "ReconstructionFailed"},
	}};
	for (const auto &[error, name] : names) CHECK(std::string(World3DGuiRuntimeOverlayErrorName(error)) == name);
	World3DGuiRuntimeOverlayStatus observer_rejected{World3DGuiRuntimeOverlayError::ObserverRejected, 7, 3, World3DGuiMatteObserverRejection::CopyFromBuffer, true, true, true, false, true, true, true};
	CHECK(DescribeWorld3DGuiRuntimeOverlayStatus(observer_rejected) == "error=ObserverRejected mirrored_operations=7 rejected_operations=3 first_rejection=CopyFromBuffer end={collection_active=1 observer_owned=1 observer_active_before_close=1 observer_active_after_close=0 main_thread=1 generation_matches_begin=1 extent_matches_begin=1}");
	for (const auto &[rejection, name] : std::array<std::pair<World3DGuiMatteObserverRejection, const char *>, 4>{{
		{World3DGuiMatteObserverRejection::CopyFromBuffer, "CopyFromBuffer"}, {World3DGuiMatteObserverRejection::ScrollBuffer, "ScrollBuffer"},
		{World3DGuiMatteObserverRejection::MapDestination, "MapDestination"}, {World3DGuiMatteObserverRejection::GenerationChanged, "GenerationChanged"},
	}}) {
		observer_rejected.first_rejection = rejection;
		CHECK(std::string(World3DGuiMatteObserverRejectionName(rejection)) == name);
		CHECK(DescribeWorld3DGuiRuntimeOverlayStatus(observer_rejected).find("first_rejection=" + std::string(name)) != std::string::npos);
	}
}

TEST_CASE("World3D matte observer mirrors simple blitter drawing without replay")
{
	DrawingStateRestore restore;
	_cur_palette.palette[10] = Colour(3, 5, 7);
	_cur_palette.palette[11] = Colour(11, 13, 17);
	_cur_palette.palette[12] = Colour(19, 23, 29);
	_cur_palette.palette[13] = Colour(100, 170, 220);

	MatteBuffers observed{std::vector<uint8_t>(5 * 2 * 4, 41), std::vector<uint8_t>(5 * 2 * 4, 73), std::vector<uint8_t>(5 * 2 * 4, 101)};
	MatteBuffers oracle{observed.screen, observed.black, observed.white};
	REQUIRE(StampWorld3DGuiFramePaddingSentinel(observed.black.data(), 3, 2, 5, 4));
	REQUIRE(StampWorld3DGuiFramePaddingSentinel(observed.white.data(), 3, 2, 5, 4));
	oracle.black = observed.black;
	oracle.white = observed.white;
	InitialiseMatteOracle(oracle.black, false);
	InitialiseMatteOracle(oracle.white, true);
	Blitter_32bppSimple blitter;
	REQUIRE(BeginWorld3DGuiMatteObserver(MatteConfig(blitter, observed)));
	DrawObserverFixture(blitter, observed.screen);
	const auto result = EndWorld3DGuiMatteObserver();
	CHECK(result.valid);
	CHECK(result.mirrored_operations >= 6);

	DrawObserverFixture(blitter, oracle.screen);
	DrawObserverFixture(blitter, oracle.black);
	DrawObserverFixture(blitter, oracle.white);
	CHECK(observed.screen == oracle.screen);
	CHECK(observed.black == oracle.black);
	CHECK(observed.white == oracle.white);

	World3DGuiFrameCapture black, white;
	REQUIRE(CaptureWorld3DGuiFrame({observed.black.data(), 3, 2, 5, 4, 3, 2, 3, 2, 71, {0, 0, 3, 2}, true}, black));
	REQUIRE(CaptureWorld3DGuiFrame({observed.white.data(), 3, 2, 5, 4, 3, 2, 3, 2, 71, {0, 0, 3, 2}, true}, white));
	World3DGuiAlphaOverlay overlay;
	REQUIRE(ReconstructWorld3DGuiAlphaOverlay(black, white, overlay));
	CHECK(overlay.max_matte_residual <= 1);
	CHECK(overlay.alpha_histogram[0] > 0);
	uint32_t partial_alpha_count = 0;
	for (size_t alpha = 1; alpha < 255; ++alpha) partial_alpha_count += overlay.alpha_histogram[alpha];
	CHECK(partial_alpha_count > 0);
	CHECK(overlay.alpha_histogram[255] > 0);
}

TEST_CASE("World3D matte observer fails closed and preserves partial padding")
{
	DrawingStateRestore restore;
	MatteBuffers buffers{std::vector<uint8_t>(5 * 2 * 4, 31), std::vector<uint8_t>(5 * 2 * 4, 61), std::vector<uint8_t>(5 * 2 * 4, 91)};
	REQUIRE(StampWorld3DGuiFramePaddingSentinel(buffers.black.data(), 3, 2, 5, 4));
	REQUIRE(StampWorld3DGuiFramePaddingSentinel(buffers.white.data(), 3, 2, 5, 4));
	const auto black_before = buffers.black;
	const auto white_before = buffers.white;
	Blitter_32bppSimple blitter;
	auto partial = MatteConfig(blitter, buffers, {1, 0, 2, 1});
	REQUIRE(BeginWorld3DGuiMatteObserver(partial));
	CHECK(buffers.black[(0 * 5 + 1) * 4] == 0);
	CHECK(buffers.white[(0 * 5 + 1) * 4] == 255);
	CHECK(buffers.black[(0 * 5 + 0) * 4] == black_before[(0 * 5 + 0) * 4]);
	CHECK(buffers.white[(1 * 5 + 0) * 4] == white_before[(1 * 5 + 0) * 4]);
	CHECK(buffers.black[(0 * 5 + 3) * 4] == black_before[(0 * 5 + 3) * 4]);
	CHECK(buffers.white[(1 * 5 + 4) * 4] == white_before[(1 * 5 + 4) * 4]);
	SetTestScreen(buffers.screen, 3, 2, 5);
	blitter.SetPixel(buffers.screen.data(), 0, 0, PixelColour{0});
	auto result = EndWorld3DGuiMatteObserver();
	CHECK_FALSE(result.valid);
	CHECK(result.rejected_operations == 1);
	CHECK(result.first_rejection == World3DGuiMatteObserverRejection::MapDestination);

	auto config = MatteConfig(blitter, buffers);
	config.caller_is_main_thread = false;
	CHECK_FALSE(BeginWorld3DGuiMatteObserver(config));
	WrongMatteBlitter wrong_blitter;
	config = MatteConfig(wrong_blitter, buffers);
	CHECK_FALSE(BeginWorld3DGuiMatteObserver(config));
	config.caller_is_main_thread = true;
	config = MatteConfig(blitter, buffers);
	REQUIRE(BeginWorld3DGuiMatteObserver(config));
	CHECK_FALSE(BeginWorld3DGuiMatteObserver(config));
	CHECK(EndWorld3DGuiMatteObserver().valid);
	config.pitch = 256u * 1024u * 1024u / 8u + 1u;
	config.width = 1;
	config.height = 1;
	CHECK_FALSE(BeginWorld3DGuiMatteObserver(config));

	REQUIRE(BeginWorld3DGuiMatteObserver(MatteConfig(blitter, buffers)));
	void *black = nullptr, *white = nullptr;
	CHECK_FALSE(MapWorld3DGuiMatteObserverDestination(buffers.screen.data(), 3, 0, 1, 1, 5, black, white));
	result = EndWorld3DGuiMatteObserver();
	CHECK_FALSE(result.valid);
	CHECK(result.mirrored_operations == 0);
	CHECK(result.first_rejection == World3DGuiMatteObserverRejection::MapDestination);

	REQUIRE(BeginWorld3DGuiMatteObserver(MatteConfig(blitter, buffers)));
	NotifyWorld3DGuiMatteObserverGeneration(72);
	result = EndWorld3DGuiMatteObserver();
	CHECK_FALSE(result.valid);
	CHECK(result.first_rejection == World3DGuiMatteObserverRejection::GenerationChanged);

	REQUIRE(BeginWorld3DGuiMatteObserver(MatteConfig(blitter, buffers)));
	SetTestScreen(buffers.screen, 3, 2, 5);
	const uint32_t source = 0;
	blitter.CopyFromBuffer(buffers.screen.data(), &source, 1, 1);
	result = EndWorld3DGuiMatteObserver();
	CHECK_FALSE(result.valid);
	CHECK(result.rejected_operations == 1);
	CHECK(result.mirrored_operations == 0);
	CHECK(result.first_rejection == World3DGuiMatteObserverRejection::CopyFromBuffer);

	REQUIRE(BeginWorld3DGuiMatteObserver(MatteConfig(blitter, buffers)));
	{
		World3DGuiMatteObserverSuppressionScope suppress;
		blitter.CopyFromBuffer(buffers.screen.data(), &source, 1, 1);
	}
	result = EndWorld3DGuiMatteObserver();
	CHECK(result.valid);
	CHECK(result.rejected_operations == 0);
	CHECK(result.mirrored_operations == 0);
	CHECK(result.first_rejection == World3DGuiMatteObserverRejection::None);

	REQUIRE(BeginWorld3DGuiMatteObserver(MatteConfig(blitter, buffers)));
	{
		World3DGuiMatteObserverSuppressionScope suppress;
		blitter.CopyFromBuffer(buffers.screen.data(), &source, 1, 1);
	}
	blitter.DrawRect(buffers.screen.data(), 3, 2, PixelColour{0});
	result = EndWorld3DGuiMatteObserver();
	CHECK(result.valid);
	CHECK(result.rejected_operations == 0);
	CHECK(result.mirrored_operations == 1);
	CHECK(buffers.black[0] == 0);
	CHECK(buffers.white[0] == 0);

	REQUIRE(BeginWorld3DGuiMatteObserver(MatteConfig(blitter, buffers)));
	int left = 0, top = 0, width = 2, height = 1;
	blitter.ScrollBuffer(buffers.screen.data(), left, top, width, height, 1, 0);
	result = EndWorld3DGuiMatteObserver();
	CHECK_FALSE(result.valid);
	CHECK(result.rejected_operations == 1);
	CHECK(result.first_rejection == World3DGuiMatteObserverRejection::ScrollBuffer);

	REQUIRE(BeginWorld3DGuiMatteObserver(MatteConfig(blitter, buffers)));
	SetTestScreen(buffers.screen, 3, 2, 5);
	int scrolled_left = 0, scrolled_top = 0, scrolled_width = 2, scrolled_height = 1;
	{
		World3DGuiMatteObserverSuppressionScope suppress;
		blitter.ScrollBuffer(buffers.screen.data(), scrolled_left, scrolled_top, scrolled_width, scrolled_height, 1, 0);
	}
	blitter.DrawRect(buffers.screen.data(), 3, 2, PixelColour{0});
	result = EndWorld3DGuiMatteObserver();
	CHECK(result.valid);
	CHECK(result.rejected_operations == 0);
	CHECK(result.mirrored_operations == 1);
	CHECK(result.first_rejection == World3DGuiMatteObserverRejection::None);

	REQUIRE(BeginWorld3DGuiMatteObserver(MatteConfig(blitter, buffers)));
	blitter.CopyFromBuffer(buffers.screen.data(), &source, 1, 1);
	int second_left = 0, second_top = 0, second_width = 2, second_height = 1;
	blitter.ScrollBuffer(buffers.screen.data(), second_left, second_top, second_width, second_height, 1, 0);
	result = EndWorld3DGuiMatteObserver();
	CHECK_FALSE(result.valid);
	CHECK(result.rejected_operations == 2);
	CHECK(result.first_rejection == World3DGuiMatteObserverRejection::CopyFromBuffer);

	REQUIRE(BeginWorld3DGuiMatteObserver(MatteConfig(blitter, buffers)));
	std::array<uint32_t, 2> copied{};
	blitter.CopyToBuffer(buffers.screen.data(), copied.data(), 1, 1);
	blitter.CopyImageToBuffer(buffers.screen.data(), copied.data(), 1, 1, 1);
	result = EndWorld3DGuiMatteObserver();
	CHECK(result.valid);
	CHECK(result.rejected_operations == 0);
	CHECK(result.mirrored_operations == 0);

	REQUIRE(BeginWorld3DGuiMatteObserver(MatteConfig(blitter, buffers)));
	{
		World3DGuiMatteObserverSuppressionScope suppress;
		blitter.DrawRect(buffers.screen.data(), 1, 1, PixelColour{0});
	}
	blitter.DrawRect(buffers.screen.data() + 4, 1, 1, PixelColour{0});
	result = EndWorld3DGuiMatteObserver();
	CHECK(result.valid);
	CHECK(buffers.black[0] == 0);
	CHECK(buffers.white[0] == 255);
	CHECK(buffers.black[4] == 0);
	CHECK(buffers.white[4] == 0);
}

TEST_CASE("World3D matte observer production suppression is bounded")
{
	const auto root = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path();
	const std::string gfx = ReadSourceFile(root / "src/gfx.cpp");
	const std::string chat = ReadSourceFile(root / "src/network/network_chat_gui.cpp");
	CHECK(HasBoundedBaselineRestoreScope(gfx, "void UndrawMouseCursor()", "\t\t", "blitter->CopyFromBuffer"));
	CHECK(HasBoundedBaselineRestoreScope(gfx, "void GfxScroll(", "\t", "blitter->ScrollBuffer"));
	CHECK(HasBoundedBaselineRestoreScope(chat, "void NetworkUndrawChatMessage()", "\t\t", "blitter->CopyFromBuffer"));
	/* The screen-relocating scroll and the two backup restores are the only
	 * production suppressions; every other operation keeps failing closed. */
	CHECK(CountSuppressionScopes(gfx) == 2);
	CHECK(CountSuppressionScopes(chat) == 1);
}

TEST_CASE("World3D matte fixture writes a bounded single-pass artifact")
{
	DrawingStateRestore restore;
	constexpr uint32_t width = 96, height = 160, pitch = 100;
	std::vector<uint8_t> screen(static_cast<size_t>(pitch) * height * 4u, 27);
	Blitter_32bppSimple blitter;
	REQUIRE(SetWorld3DGuiMatteFixtureMetadata({0x1234, 71, 1, width, height, width * 2, height * 2, true}));
	SetTestScreen(screen, width, height, pitch);
	REQUIRE(BeginWorld3DGuiMatteFixture(&blitter, screen.data(), width, height, pitch, 2, 1, {1, 0, 3, 1}, {0, 1, width, height}));

	std::array<uint8_t, 256> remap{};
	const std::array<SimplePixel, 2> help_sprite = {{{90, 60, 30, 255, 0, 0}, {120, 80, 40, 128, 0, 0}}};
	Blitter::BlitterParams params{help_sprite.data(), remap.data(), 0, 0, 2, 1, 2, 1, 0, 0, screen.data() + 4, pitch};
	blitter.Draw(&params, BlitterMode::Normal, ZoomLevel::Min);
	std::array<SimplePixel, 16 * 16> cursor{};
	for (uint32_t y = 0; y < 16; ++y) for (uint32_t x = 0; x < 16; ++x) cursor[y * 16 + x] = {255, 206, 0, CursorAlpha(x, y), 0, 0};
	params = {cursor.data(), remap.data(), 0, 0, 16, 16, 16, 16, 64, 128, screen.data(), pitch};
	blitter.Draw(&params, BlitterMode::Normal, ZoomLevel::Min);
	REQUIRE(SetWorld3DGuiMatteFixtureCursorRect({64, 128, 80, 144}));
	REQUIRE(EndWorld3DGuiMatteFixture(screen.data()));
	const auto &fixture = GetWorld3DGuiMatteFixture();
	CHECK(fixture.mirrored_operations == 2);
	CHECK(fixture.rejected_operations == 0);
	CHECK(fixture.viewport_transparent);
	CHECK(fixture.help_has_opaque);
	CHECK(fixture.help_has_partial);
	CHECK(fixture.overlay.max_matte_residual <= 1);
	REQUIRE(ValidateWorld3DGuiMatteFixture(fixture));

	const std::string artifact = (std::filesystem::temp_directory_path() / "w02-011-matte-fixture.bin").string();
	REQUIRE(WriteWorld3DGuiMatteFixture(artifact, fixture));
	World3DGuiMatteFixture read;
	REQUIRE(ReadWorld3DGuiMatteFixture(artifact, read));
	CHECK(read.overlay.premultiplied_rgba == fixture.overlay.premultiplied_rgba);

	auto corrupt = [&](std::streamoff offset, uint8_t byte) {
		std::fstream stream(artifact, std::ios::binary | std::ios::in | std::ios::out);
		REQUIRE(stream.is_open());
		stream.seekp(offset);
		stream.put(static_cast<char>(byte));
	};
	constexpr std::streamoff header = sizeof("OTTD-W02-011-MATTE") + 4 + 4 * 8 + 3 * 4 + 12 * 4;
	corrupt(header + 6, 0); // Forged artifact-valid flag.
	CHECK_FALSE(ReadWorld3DGuiMatteFixture(artifact, read));
	REQUIRE(WriteWorld3DGuiMatteFixture(artifact, fixture));
	corrupt(sizeof("OTTD-W02-011-MATTE") + 4 + 2 * 8 + 8, 0); // Generation metadata.
	CHECK_FALSE(ReadWorld3DGuiMatteFixture(artifact, read));
	REQUIRE(WriteWorld3DGuiMatteFixture(artifact, fixture));
	constexpr std::streamoff black_capture = header + 7 + 2 * 4;
	constexpr std::streamoff black_bgra_size = black_capture + 8 * 4 + 8 + 4 * 4 + 1 + 2 * 8;
	corrupt(black_bgra_size, 0xFF); // Bounded payload length.
	CHECK_FALSE(ReadWorld3DGuiMatteFixture(artifact, read));
	REQUIRE(WriteWorld3DGuiMatteFixture(artifact, fixture));
	corrupt(black_bgra_size + 4 + width * 4, 0); // First black-row padding pixel.
	CHECK_FALSE(ReadWorld3DGuiMatteFixture(artifact, read));
}

TEST_CASE("World3D matte fixture reads an optional physical artifact")
{
	const char *path = std::getenv("OPENTTD_W02_011_VERIFY_MATTE_ARTIFACT");
	if (path == nullptr) {
		CHECK(true);
		return;
	}
	World3DGuiMatteFixture fixture;
	REQUIRE(ReadWorld3DGuiMatteFixture(path, fixture));
	CHECK(fixture.black.logical_width == 800);
	CHECK(fixture.black.logical_height == 600);
	CHECK(fixture.black.drawable_width == 1600);
	CHECK(fixture.black.drawable_height == 1200);
	CHECK(fixture.mirrored_operations > 0);
	CHECK(fixture.rejected_operations == 0);
	CHECK(fixture.overlay.max_matte_residual <= 1);
}

TEST_CASE("World3D alpha overlay reconstructs OpenTTD /256 mattes")
{
	std::vector<uint8_t> black_pixels(5 * 2 * 4), white_pixels(5 * 2 * 4);
	STATIC_REQUIRE(WORLD3D_GUI_ALPHA_OVERLAY_MAX_ALPHA_CANDIDATES == 5);
	STATIC_REQUIRE(WORLD3D_GUI_ALPHA_OVERLAY_MATTE_LUT_BYTES == 32u * 1024u * 1024u);
	for (int a = 0; a <= 255; ++a) for (int s = 0; s <= 255; ++s) {
		std::fill(black_pixels.begin(), black_pixels.end(), 0);
		std::fill(white_pixels.begin(), white_pixels.end(), 255);
		for (int c = 0; c < 3; ++c) {
			black_pixels[c] = static_cast<uint8_t>(a == 255 ? s : s * a / 256);
			white_pixels[c] = static_cast<uint8_t>(a == 255 ? s : 255 + (s - 255) * a / 256);
		}
		REQUIRE(StampWorld3DGuiFramePaddingSentinel(black_pixels.data(), 3, 2, 5, 4));
		REQUIRE(StampWorld3DGuiFramePaddingSentinel(white_pixels.data(), 3, 2, 5, 4));
		World3DGuiFrameCapture black, white;
		REQUIRE(CaptureWorld3DGuiFrame({black_pixels.data(), 3, 2, 5, 4, 3, 2, 6, 4, 7, {0, 0, 3, 2}, true}, black));
		REQUIRE(CaptureWorld3DGuiFrame({white_pixels.data(), 3, 2, 5, 4, 3, 2, 6, 4, 7, {0, 0, 3, 2}, true}, white));
		World3DGuiAlphaOverlay overlay;
		CHECK(ReconstructWorld3DGuiAlphaOverlay(black, white, overlay));
		CHECK(overlay.max_matte_residual <= 1);
	}
}

TEST_CASE("World3D alpha overlay rejects inconsistent mattes")
{
	std::vector<uint8_t> black_pixels(5 * 2 * 4), white_pixels(5 * 2 * 4, 255);
	REQUIRE(StampWorld3DGuiFramePaddingSentinel(black_pixels.data(), 3, 2, 5, 4));
	REQUIRE(StampWorld3DGuiFramePaddingSentinel(white_pixels.data(), 3, 2, 5, 4));
	black_pixels[0] = 200; white_pixels[0] = 10;
	World3DGuiFrameCapture black, white;
	REQUIRE(CaptureWorld3DGuiFrame({black_pixels.data(), 3, 2, 5, 4, 3, 2, 6, 4, 7, {0, 0, 3, 2}, true}, black));
	REQUIRE(CaptureWorld3DGuiFrame({white_pixels.data(), 3, 2, 5, 4, 3, 2, 6, 4, 7, {0, 0, 3, 2}, true}, white));
	World3DGuiAlphaOverlay overlay;
	CHECK_FALSE(ReconstructWorld3DGuiAlphaOverlay(black, white, overlay));
}

TEST_CASE("World3D alpha overlay fails closed for metadata and padding corruption")
{
	std::vector<uint8_t> black_pixels(5 * 2 * 4), white_pixels(5 * 2 * 4, 255);
	REQUIRE(StampWorld3DGuiFramePaddingSentinel(black_pixels.data(), 3, 2, 5, 4));
	REQUIRE(StampWorld3DGuiFramePaddingSentinel(white_pixels.data(), 3, 2, 5, 4));
	World3DGuiFrameCapture black, white;
	REQUIRE(CaptureWorld3DGuiFrame({black_pixels.data(), 3, 2, 5, 4, 3, 2, 6, 4, 7, {0, 0, 3, 2}, true}, black));
	REQUIRE(CaptureWorld3DGuiFrame({white_pixels.data(), 3, 2, 5, 4, 3, 2, 6, 4, 7, {0, 0, 3, 2}, true}, white));
	World3DGuiAlphaOverlay overlay;
	++white.view_generation;
	CHECK_FALSE(ReconstructWorld3DGuiAlphaOverlay(black, white, overlay));
	--white.view_generation;
	white.bgra[12] ^= 1;
	CHECK_FALSE(ReconstructWorld3DGuiAlphaOverlay(black, white, overlay));
}

TEST_CASE("World3D GUI capture preserves a pitched BGRA frame and dirty union")
{
	std::vector<uint8_t> pixels(5 * 2 * 4);
	auto input = MakeInput(pixels);
	World3DGuiFrameCapture capture;
	REQUIRE(CaptureWorld3DGuiFrame(input, capture));
	CHECK(capture.pitch == 5);
	CHECK(capture.bgra.size() == pixels.size());
	CHECK(capture.bgra == pixels);
	CHECK(capture.dirty.left == 1);
	CHECK(capture.dirty.right == 3);
	CHECK(capture.bgra[(1 * 5 + 0) * 4] == pixels[(1 * 5 + 0) * 4]); // Outside the dirty union remains captured.
	CHECK(ValidateWorld3DGuiFrameCapture(capture));
}

TEST_CASE("World3D GUI capture fails closed for malformed frame metadata")
{
	std::vector<uint8_t> pixels(5 * 2 * 4);
	auto input = MakeInput(pixels);
	World3DGuiFrameCapture capture;
	input.pitch = 2;
	CHECK_FALSE(CaptureWorld3DGuiFrame(input, capture));
	input = MakeInput(pixels);
	input.bytes_per_pixel = 3;
	CHECK_FALSE(CaptureWorld3DGuiFrame(input, capture));
	input = MakeInput(pixels, {1, 1, 1, 2});
	CHECK_FALSE(CaptureWorld3DGuiFrame(input, capture));
	input = MakeInput(pixels, {0, 0, 4, 2});
	CHECK_FALSE(CaptureWorld3DGuiFrame(input, capture));
	input = MakeInput(pixels, {1, 0, 3, 2}, true);
	CHECK_FALSE(CaptureWorld3DGuiFrame(input, capture));
	input = MakeInput(pixels, {0, 0, 3, 2}, true);
	CHECK(CaptureWorld3DGuiFrame(input, capture));
	CHECK(capture.full_frame);
}

TEST_CASE("World3D GUI capture detects row padding corruption")
{
	std::vector<uint8_t> pixels(5 * 2 * 4);
	World3DGuiFrameCapture capture;
	REQUIRE(CaptureWorld3DGuiFrame(MakeInput(pixels), capture));
	capture.bgra[(0 * capture.pitch + capture.width) * 4] ^= 0x01;
	CHECK_FALSE(ValidateWorld3DGuiFrameCapture(capture));
	MakeInput(pixels);
	std::swap_ranges(pixels.begin() + 3 * 4, pixels.begin() + 5 * 4, pixels.begin() + (1 * 5 + 3) * 4);
	CHECK_FALSE(CaptureWorld3DGuiFrame(InputFor(pixels), capture));
	REQUIRE(CaptureWorld3DGuiFrame(MakeInput(pixels), capture));
	capture.bgra.pop_back();
	CHECK_FALSE(ValidateWorld3DGuiFrameCapture(capture));
}

TEST_CASE("World3D GUI capture accepts a tightly packed BGRA frame")
{
	std::vector<uint8_t> pixels(3 * 2 * 4, 0x5A);
	REQUIRE(StampWorld3DGuiFramePaddingSentinel(pixels.data(), 3, 2, 3, 4));
	CHECK_FALSE(StampWorld3DGuiFramePaddingSentinel(pixels.data(), 1, std::numeric_limits<uint32_t>::max(), std::numeric_limits<uint32_t>::max(), 4));
	World3DGuiFrameCapture capture;
	CHECK(CaptureWorld3DGuiFrame({pixels.data(), 3, 2, 3, 4, 3, 2, 6, 4, 7, {1, 0, 3, 2}, false}, capture));
	CHECK(ValidateWorld3DGuiFrameCapture(capture));
}

TEST_CASE("World3D GUI capture validates a partial dirty transition")
{
	std::vector<uint8_t> pixels(5 * 2 * 4);
	World3DGuiFrameCapture before, after;
	REQUIRE(CaptureWorld3DGuiFrame(MakeInput(pixels), before));
	pixels[(0 * 5 + 1) * 4] ^= 0x7F;
	REQUIRE(CaptureWorld3DGuiFrame(InputFor(pixels), after));
	CHECK(ValidateWorld3DGuiDirtyTransition(before, after));
	pixels[(1 * 5 + 0) * 4] ^= 0x7F;
	REQUIRE(CaptureWorld3DGuiFrame(InputFor(pixels), after));
	CHECK_FALSE(ValidateWorld3DGuiDirtyTransition(before, after));
	pixels = before.bgra;
	REQUIRE(CaptureWorld3DGuiFrame(InputFor(pixels), after));
	CHECK_FALSE(ValidateWorld3DGuiDirtyTransition(before, after));
	pixels[(0 * 5 + 1) * 4] ^= 0x7F;
	REQUIRE(CaptureWorld3DGuiFrame(InputFor(pixels), after));
	++after.view_generation;
	CHECK_FALSE(ValidateWorld3DGuiDirtyTransition(before, after));
	--after.view_generation;
	++after.drawable_width;
	CHECK_FALSE(ValidateWorld3DGuiDirtyTransition(before, after));
	World3DGuiFrameCapture full;
	REQUIRE(CaptureWorld3DGuiFrame(InputFor(pixels, {0, 0, 3, 2}, true), full));
	CHECK_FALSE(ValidateWorld3DGuiDirtyTransition(before, full));
}

TEST_CASE("World3D live GUI fixture requires a full baseline and authentic partial update")
{
	auto fixture = MakeLiveFixture();
	CHECK(IsValidWorld3DGuiLiveFixture(fixture));
	CHECK(fixture.validation.changed_inside_dirty);
	CHECK(fixture.validation.unchanged_outside_dirty);
	CHECK(fixture.validation.padding_identical);
	CHECK(fixture.validation.window_count_grew);

	World3DGuiLiveFixtureProbe malformed;
	CHECK_FALSE(malformed.CaptureUpdate(fixture.update, 0x1234, 1));
	CHECK(malformed.GetState() == World3DGuiLiveFixtureState::Failed);

	World3DGuiLiveFixtureProbe full_update;
	CaptureStabilizedBaseline(full_update, fixture.baseline);
	REQUIRE(full_update.BeginBaselineQuiescence());
	REQUIRE(full_update.ArmGuiUpdate(3, 4));
	auto full = fixture.update;
	full.dirty = {0, 0, static_cast<int>(full.width), static_cast<int>(full.height)};
	full.full_frame = true;
	CHECK_FALSE(full_update.CaptureUpdate(full, 0x1234, 1));

	World3DGuiLiveFixtureProbe generation_drift;
	CaptureStabilizedBaseline(generation_drift, fixture.baseline);
	REQUIRE(generation_drift.BeginBaselineQuiescence());
	REQUIRE(generation_drift.ArmGuiUpdate(3, 4));
	auto generation_drifted = fixture.update;
	++generation_drifted.view_generation;
	CHECK_FALSE(generation_drift.CaptureUpdate(generation_drifted, 0x1234, 1));

	World3DGuiLiveFixtureProbe extent_drift;
	CaptureStabilizedBaseline(extent_drift, fixture.baseline);
	REQUIRE(extent_drift.BeginBaselineQuiescence());
	REQUIRE(extent_drift.ArmGuiUpdate(3, 4));
	auto extent_drifted = fixture.update;
	++extent_drifted.drawable_width;
	CHECK_FALSE(extent_drift.CaptureUpdate(extent_drifted, 0x1234, 1));

	World3DGuiLiveFixtureProbe host_window_drift;
	CaptureStabilizedBaseline(host_window_drift, fixture.baseline);
	REQUIRE(host_window_drift.BeginBaselineQuiescence());
	REQUIRE(host_window_drift.ArmGuiUpdate(3, 4));
	CHECK_FALSE(host_window_drift.CaptureUpdate(fixture.update, 0x1234, 2));

	World3DGuiLiveFixtureProbe missing_gui_window;
	CaptureStabilizedBaseline(missing_gui_window, fixture.baseline);
	REQUIRE(missing_gui_window.BeginBaselineQuiescence());
	CHECK_FALSE(missing_gui_window.ArmGuiUpdate(3, 3));
	World3DGuiLiveFixtureProbe extra_gui_window;
	CaptureStabilizedBaseline(extra_gui_window, fixture.baseline);
	REQUIRE(extra_gui_window.BeginBaselineQuiescence());
	CHECK_FALSE(extra_gui_window.ArmGuiUpdate(3, 5));

	World3DGuiLiveFixtureProbe timeout;
	REQUIRE(timeout.BeginBaselineStabilization());
	timeout.Tick();
	CHECK_FALSE(timeout.HasTimedOut(2));
	timeout.Tick();
	CHECK(timeout.HasTimedOut(2));
	World3DGuiLiveFixtureProbe quiescence;
	CaptureStabilizedBaseline(quiescence, fixture.baseline);
	REQUIRE(quiescence.BeginBaselineQuiescence());
	REQUIRE(quiescence.CaptureBaseline(fixture.update, 0x1234, 1));
	CHECK(quiescence.GetState() == World3DGuiLiveFixtureState::BaselineReadyForUpdate);
	CHECK(quiescence.GetFixture().baseline.full_frame);
	CHECK(quiescence.GetFixture().baseline.dirty.right == static_cast<int>(fixture.update.width));
	CHECK(quiescence.GetFixture().baseline.bgra == fixture.update.bgra);
	REQUIRE(quiescence.ArmGuiUpdate(3, 4));
	CHECK(quiescence.GetState() == World3DGuiLiveFixtureState::NeedUpdate);
	World3DGuiLiveFixtureProbe no_paint_quiescence;
	CaptureStabilizedBaseline(no_paint_quiescence, fixture.baseline);
	REQUIRE(no_paint_quiescence.BeginBaselineQuiescence());
	REQUIRE(no_paint_quiescence.ArmGuiUpdate(3, 4));
	CHECK(no_paint_quiescence.GetState() == World3DGuiLiveFixtureState::NeedUpdate);
	World3DGuiLiveFixtureProbe cumulative_timeout;
	REQUIRE(cumulative_timeout.BeginBaselineStabilization());
	cumulative_timeout.Tick();
	REQUIRE(cumulative_timeout.ArmBaselineCapture());
	REQUIRE(cumulative_timeout.CaptureBaseline(fixture.baseline, 0x1234, 1));
	REQUIRE(cumulative_timeout.BeginBaselineQuiescence());
	REQUIRE(cumulative_timeout.CaptureBaseline(fixture.baseline, 0x1234, 1));
	CHECK(cumulative_timeout.GetPhaseTickCount() == 1);
	cumulative_timeout.Tick();
	CHECK(cumulative_timeout.HasTimedOut(2));

	World3DGuiLiveFixtureProbe malformed_quiescence;
	CHECK_FALSE(malformed_quiescence.BeginBaselineQuiescence());
	CHECK(malformed_quiescence.GetState() == World3DGuiLiveFixtureState::Failed);
	World3DGuiLiveFixtureProbe missing_quiescence;
	CaptureStabilizedBaseline(missing_quiescence, fixture.baseline);
	CHECK_FALSE(missing_quiescence.ArmGuiUpdate(3, 4));
	CHECK(missing_quiescence.GetState() == World3DGuiLiveFixtureState::Failed);

	World3DGuiLiveFixtureProbe update_timeout;
	CaptureStabilizedBaseline(update_timeout, fixture.baseline);
	REQUIRE(update_timeout.BeginBaselineQuiescence());
	REQUIRE(update_timeout.ArmGuiUpdate(3, 4));
	CHECK_FALSE(update_timeout.HasTimedOut(1));
	update_timeout.Tick();
	CHECK(update_timeout.HasTimedOut(1));
}

TEST_CASE("World3D live GUI fixture writes and rejects corrupted artifacts")
{
	auto fixture = MakeLiveFixture();
	CHECK_FALSE(WriteWorld3DGuiLiveFixture({}, fixture));
	CHECK_FALSE(WriteWorld3DGuiLiveFixture("relative-live-fixture.bin", fixture));
	CHECK_FALSE(WriteWorld3DGuiLiveFixture("/definitely-not-a-real-directory/world3d-live-fixture.bin", fixture));

	auto payload_corrupt = fixture;
	payload_corrupt.update.bgra[0] ^= 0x01;
	CHECK_FALSE(IsValidWorld3DGuiLiveFixture(payload_corrupt));
	auto padding_corrupt = fixture;
	padding_corrupt.update.bgra[(padding_corrupt.update.width) * 4] ^= 0x01;
	CHECK_FALSE(IsValidWorld3DGuiLiveFixture(padding_corrupt));

	const auto path = std::filesystem::temp_directory_path() / "openttd-world3d-gui-live-fixture-test.bin";
	std::filesystem::remove(path);
	REQUIRE(WriteWorld3DGuiLiveFixture(path.string(), fixture));
	World3DGuiLiveFixture loaded;
	REQUIRE(ReadWorld3DGuiLiveFixture(path.string(), loaded));
	CHECK(loaded.baseline.bgra == fixture.baseline.bgra);
	CHECK(loaded.update.bgra == fixture.update.bgra);
	CHECK(loaded.validation.dirty_transition_valid);

	{
		const std::streamoff payload_size_offset = 18 + 4 + 8 + 8 + 4 + 4 + 4 + 4 + 4 + static_cast<std::streamoff>(loaded.event_path_claim.size()) + 11 + 73;
		std::fstream malformed_size(path, std::ios::binary | std::ios::in | std::ios::out);
		REQUIRE(malformed_size.is_open());
		malformed_size.seekp(payload_size_offset);
		for (uint8_t byte : {0xFF, 0xFF, 0xFF, 0x7F}) malformed_size.put(static_cast<char>(byte));
	}
	CHECK_FALSE(ReadWorld3DGuiLiveFixture(path.string(), loaded));
	REQUIRE(WriteWorld3DGuiLiveFixture(path.string(), fixture));

	{
		std::fstream corrupt(path, std::ios::binary | std::ios::in | std::ios::out);
		REQUIRE(corrupt.is_open());
		corrupt.seekp(-1, std::ios::end);
		corrupt.put('\0');
	}
	CHECK_FALSE(ReadWorld3DGuiLiveFixture(path.string(), loaded));
	std::filesystem::remove(path);
}

TEST_CASE("World3D cursor probe verifies the production alpha transition and bounded artifact")
{
	auto fixture = MakeCursorFixture();
	CHECK(IsValidWorld3DGuiCursorProbeFixture(fixture));
	CHECK(fixture.validation.changed_only_inside_cursor_rect);
	CHECK(fixture.validation.padding_identical);
	CHECK(fixture.validation.source_alpha_composited);

	auto outside = fixture;
	outside.after.bgra[0] ^= 1;
	CHECK_FALSE(IsValidWorld3DGuiCursorProbeFixture(outside));
	auto partial = fixture;
	partial.after.bgra[(static_cast<size_t>(4) * partial.after.pitch + 4) * 4u] ^= 1;
	CHECK_FALSE(IsValidWorld3DGuiCursorProbeFixture(partial));
	auto origin = fixture;
	origin.production_data_section_md5[0] ^= 1;
	CHECK_FALSE(IsValidWorld3DGuiCursorProbeFixture(origin));
	auto swapped_md5 = fixture;
	swapped_md5.production_data_section_md5 = {0x3b, 0xba, 0x29, 0x00, 0xf0, 0xe9, 0x88, 0x02, 0x73, 0x59, 0x44, 0x1f, 0x8f, 0x7e, 0xb3, 0x4f};
	CHECK_FALSE(IsValidWorld3DGuiCursorProbeFixture(swapped_md5));
	swapped_md5 = fixture;
	swapped_md5.production_data_section_md5 = {0x12, 0xc6, 0x7b, 0x12, 0x69, 0x24, 0x6f, 0x8a, 0x88, 0x68, 0x75, 0x5c, 0xad, 0x5d, 0xe6, 0x4b};
	CHECK_FALSE(IsValidWorld3DGuiCursorProbeFixture(swapped_md5));
	auto visibility = fixture;
	visibility.before_cursor_visible = true;
	CHECK_FALSE(IsValidWorld3DGuiCursorProbeFixture(visibility));
	auto adapter = fixture;
	adapter.after_adapter_generation++;
	CHECK_FALSE(IsValidWorld3DGuiCursorProbeFixture(adapter));
	auto host = fixture;
	host.after_host_view_identity++;
	CHECK_FALSE(IsValidWorld3DGuiCursorProbeFixture(host));

	const auto path = std::filesystem::temp_directory_path() / "openttd-world3d-cursor-probe-test.bin";
	std::filesystem::remove(path);
	REQUIRE(WriteWorld3DGuiCursorProbeFixture(path.string(), fixture));
	World3DGuiCursorProbeFixture loaded;
	REQUIRE(ReadWorld3DGuiCursorProbeFixture(path.string(), loaded));
	CHECK(loaded.after.bgra == fixture.after.bgra);
	CHECK(loaded.cursor_rect.left == 4);

	const auto payload_offset = std::filesystem::file_size(path) - fixture.after.bgra.size() - sizeof(uint32_t);
	{
		std::fstream malformed(path, std::ios::binary | std::ios::in | std::ios::out);
		REQUIRE(malformed.is_open());
		malformed.seekp(static_cast<std::streamoff>(payload_offset));
		for (uint8_t byte : {0xFF, 0xFF, 0xFF, 0x7F}) malformed.put(static_cast<char>(byte));
	}
	CHECK_FALSE(ReadWorld3DGuiCursorProbeFixture(path.string(), loaded));
	REQUIRE(WriteWorld3DGuiCursorProbeFixture(path.string(), fixture));
	{
		const std::streamoff before_visibility_offset = sizeof("OTTD-W02-011-CURSOR") + 4 + 4 + static_cast<std::streamoff>(fixture.event_path_claim.size()) + 4 * 4 + 2 * 4;
		std::fstream corrupt_visibility(path, std::ios::binary | std::ios::in | std::ios::out);
		REQUIRE(corrupt_visibility.is_open());
		corrupt_visibility.seekp(before_visibility_offset);
		corrupt_visibility.put('\1');
	}
	CHECK_FALSE(ReadWorld3DGuiCursorProbeFixture(path.string(), loaded));
	REQUIRE(WriteWorld3DGuiCursorProbeFixture(path.string(), fixture));
	{
		const std::streamoff validation_offset = sizeof("OTTD-W02-011-CURSOR") + 4 + 4 + static_cast<std::streamoff>(fixture.event_path_claim.size()) + 4 * 4 + 2 * 4 + 2 + 7 * 8 + 2 * 8 + 5 * 4 + 4 + static_cast<std::streamoff>(fixture.origin_filename.size()) + 4 + 16;
		std::fstream corrupt_validation(path, std::ios::binary | std::ios::in | std::ios::out);
		REQUIRE(corrupt_validation.is_open());
		corrupt_validation.seekp(validation_offset);
		corrupt_validation.put('\0');
	}
	CHECK_FALSE(ReadWorld3DGuiCursorProbeFixture(path.string(), loaded));
	std::filesystem::remove(path);
}

TEST_CASE("World3D cursor probe reads an optional physical artifact")
{
	const char *path = std::getenv("OPENTTD_W02_011_VERIFY_ARTIFACT");
	if (path == nullptr) {
		CHECK(true);
		return;
	}
	World3DGuiCursorProbeFixture fixture;
	REQUIRE(ReadWorld3DGuiCursorProbeFixture(path, fixture));
	CHECK(fixture.validation.same_borrowed_adapter);
}

namespace {
struct AnimationDrawingRestore {
	DrawingStateRestore drawing;
	bool disabled=_screen_disable_anim;
	AnimationDrawingRestore(){_screen_disable_anim=false;}
	~AnimationDrawingRestore(){_screen_disable_anim=this->disabled;}
};

/* Test-local RAII: production observer admission/mirroring stays untouched. */
struct AnimationScopedTarget {
	Blitter &blitter;
	DrawPixelInfo screen=_screen;
	Blitter::AnimationTarget previous;
	bool active;
	AnimationScopedTarget(Blitter &blitter,std::vector<uint8_t> &rgb,int width,int height,int pitch,Blitter::AnimationTarget target) : blitter(blitter),previous(target),active(blitter.ExchangeAnimationTarget(this->previous))
	{
		if(this->active)SetTestScreen(rgb,width,height,pitch);
	}
	~AnimationScopedTarget() noexcept {if(this->active){this->blitter.ExchangeAnimationTarget(this->previous);_screen=this->screen;}}
	AnimationScopedTarget(const AnimationScopedTarget &)=delete;
	AnimationScopedTarget &operator=(const AnimationScopedTarget &)=delete;
};
}

TEST_CASE("W44-008 animation target default rejection leaves borrowed view unchanged")
{
	Blitter_32bppSimple simple;std::array<uint16_t,12> aux{};
	Blitter::AnimationTarget target{aux.data(),3,2,6};
	CHECK_FALSE(simple.ExchangeAnimationTarget(target));CHECK(target.data==aux.data());CHECK(target.width==3);CHECK(target.height==2);CHECK(target.pitch==6);
	Blitter::AnimationTarget inactive;CHECK_FALSE(simple.ExchangeAnimationTarget(inactive));CHECK(inactive.data==nullptr);CHECK(inactive.width==0);CHECK(inactive.height==0);CHECK(inactive.pitch==0);
}

TEST_CASE("W44-008 animation target swaps only borrowed views and rejects invalid views atomically")
{
	AnimationDrawingRestore restore;Blitter_32bppAnim anim;std::array<uint16_t,16> aux{};
	Blitter::AnimationTarget target{aux.data(),3,2,8};REQUIRE(anim.ExchangeAnimationTarget(target));
	CHECK(target.data==nullptr);CHECK(target.width==0);CHECK(target.height==0);CHECK(target.pitch==0);
	const std::array invalid{Blitter::AnimationTarget{nullptr,3,2,8},Blitter::AnimationTarget{aux.data(),0,2,8},Blitter::AnimationTarget{aux.data(),3,-1,8},Blitter::AnimationTarget{aux.data(),3,2,2},Blitter::AnimationTarget{nullptr,0,0,1}};
	for(auto view:invalid){const auto before=view;CHECK_FALSE(anim.ExchangeAnimationTarget(view));CHECK(view.data==before.data);CHECK(view.width==before.width);CHECK(view.height==before.height);CHECK(view.pitch==before.pitch);}
	Blitter::AnimationTarget active;REQUIRE(anim.ExchangeAnimationTarget(active));CHECK(active.data==aux.data());CHECK(active.width==3);CHECK(active.height==2);CHECK(active.pitch==8);
	REQUIRE(anim.ExchangeAnimationTarget(active));CHECK(active.data==nullptr);CHECK(active.width==0);CHECK(active.height==0);CHECK(active.pitch==0);
	/* Detach before stack storage dies; the native allocation was never exchanged. */
	Blitter::AnimationTarget inactive;REQUIRE(anim.ExchangeAnimationTarget(inactive));CHECK(inactive.data==aux.data());
}

TEST_CASE("W44-008 animation target nested exception restores RGB aux and native allocation")
{
	AnimationDrawingRestore restore;std::vector<uint8_t> real(5*2*4,0x19),black(5*2*4,0x29),white(7*2*4,0x39);
	SetTestScreen(real,3,2,5);Blitter_32bppAnim anim;anim.PostResize();
	Blitter::AnimationTarget native;REQUIRE(anim.ExchangeAnimationTarget(native));REQUIRE(native.data);CHECK(native.width==3);CHECK(native.height==2);CHECK(native.pitch==8);
	const auto owned=native;REQUIRE(anim.ExchangeAnimationTarget(native));CHECK(native.data==nullptr);
	std::vector<uint16_t> black_aux(8*2,0xeeee),white_aux(6*2,0xdddd);const auto original_real=real;
	{
		AnimationScopedTarget outer(anim,black,3,2,5,{black_aux.data(),3,2,8});REQUIRE(outer.active);
		auto *sub=black.data()+(5+1)*4;anim.SetPixel(sub,0,0,PixelColour{10});anim.SetPixel(sub,1,0,PixelColour{11});
		CHECK(black_aux[9]==0x800a);CHECK(black_aux[10]==0x800b);CHECK(black_aux[6]==0xeeee);CHECK(black_aux[11]==0xeeee);
		REQUIRE(anim.BufferSize(2,1)==12);std::array<uint32_t,3> saved{};anim.CopyToBuffer(sub,saved.data(),2,1);
		const std::array<uint8_t,8> rgb_before{black[24],black[25],black[26],black[27],black[28],black[29],black[30],black[31]};
		anim.SetPixel(sub,0,0,PixelColour{17});anim.SetPixel(sub,1,0,PixelColour{18});anim.CopyFromBuffer(sub,saved.data(),2,1);
		CHECK(black_aux[9]==0x800a);CHECK(black_aux[10]==0x800b);CHECK(std::equal(rgb_before.begin(),rgb_before.end(),black.begin()+24));
		try {
			AnimationScopedTarget inner(anim,white,3,2,7,{white_aux.data(),3,2,6});REQUIRE(inner.active);
			anim.SetPixel(white.data()+(7+1)*4,0,0,PixelColour{12});CHECK(white_aux[7]==0x800c);CHECK(white_aux[8]==0xdddd);throw 7;
		} catch(int value){CHECK(value==7);}
		CHECK(_screen.dst_ptr==black.data());CHECK(_screen.pitch==5);anim.SetPixel(sub,0,0,PixelColour{13});CHECK(black_aux[9]==0x800d);CHECK(white_aux[7]==0x800c);CHECK(real==original_real);CHECK(owned.data[0]==0);
	}
	CHECK(_screen.dst_ptr==real.data());CHECK(_screen.width==3);CHECK(_screen.height==2);CHECK(_screen.pitch==5);
	Blitter::AnimationTarget recovered;REQUIRE(anim.ExchangeAnimationTarget(recovered));CHECK(recovered.data==owned.data);CHECK(recovered.width==owned.width);CHECK(recovered.height==owned.height);CHECK(recovered.pitch==owned.pitch);REQUIRE(anim.ExchangeAnimationTarget(recovered));
	anim.SetPixel(real.data(),0,0,PixelColour{14});CHECK(owned.data[0]==0x800e);CHECK(black_aux[9]==0x800d);
	/* PostResize is legal only after the borrowed scope has restored ownership. */
	real.resize(11*3*4);SetTestScreen(real,9,3,11);anim.PostResize();anim.SetPixel(real.data(),8,2,PixelColour{15});
	Blitter::AnimationTarget resized;REQUIRE(anim.ExchangeAnimationTarget(resized));REQUIRE(resized.data);CHECK(resized.width==9);CHECK(resized.height==3);CHECK(resized.pitch==16);CHECK(resized.data[2*16+8]==0x800f);REQUIRE(anim.ExchangeAnimationTarget(resized));
}

TEST_CASE("W44-008 animation recolour rejects default inactive and mismatched targets before writes")
{
	AnimationDrawingRestore restore;std::vector<uint8_t> rgb(5*2*4,0x51);SetTestScreen(rgb,3,2,5);const auto before=rgb;Palette supplied{};
	Blitter_32bppSimple simple;CHECK_FALSE(simple.RecolourAnimationTarget(supplied));CHECK(rgb==before);
	Blitter_32bppAnim anim;CHECK_FALSE(anim.RecolourAnimationTarget(supplied));CHECK(rgb==before);
	std::array<uint16_t,16> aux{};aux.fill(0x80e3);const auto tags=aux;
	AnimationScopedTarget scope(anim,rgb,3,2,5,{aux.data(),3,2,8});REQUIRE(scope.active);
	SECTION("animation disabled"){_screen_disable_anim=true;}
	SECTION("null RGB"){_screen.dst_ptr=nullptr;}
	SECTION("zero width"){_screen.width=0;}
	SECTION("mismatched width"){_screen.width=2;}
	SECTION("mismatched height"){_screen.height=1;}
	SECTION("RGB pitch too small"){_screen.pitch=2;}
	CHECK_FALSE(anim.RecolourAnimationTarget(supplied));CHECK(rgb==before);CHECK(aux==tags);
}

TEST_CASE("W44-008 animation recolour shares native brightness without changing palette tags or padding")
{
	AnimationDrawingRestore restore;std::vector<uint8_t> real(5*2*4,0x31),outer(7*2*4,0x41),inner(8*1*4,0x61);
	SetTestScreen(real,3,2,5);_cur_palette.palette[227]=Colour(7,8,9,231);Blitter_32bppAnim anim;anim.PostResize();
	Blitter::AnimationTarget native;REQUIRE(anim.ExchangeAnimationTarget(native));REQUIRE(native.data);const auto owned=native;REQUIRE(anim.ExchangeAnimationTarget(native));
	std::array<uint16_t,16> aux{};aux.fill(0xbeef);aux[0]=0;aux[1]=0x80e2;aux[2]=0x40e3;aux[3]=0x80e3;aux[4]=0xffe3;aux[8]=0x80ff;aux[9]=0x40ff;aux[10]=0xffff;aux[11]=0x00e3;aux[12]=0x40e2;const auto tags=aux;
	Palette supplied{};supplied.first_dirty=0;supplied.count_dirty=0;supplied.palette[227]=Colour(160,80,40,173);supplied.palette[255]=Colour(20,40,60,91);
	const auto pixel=[](const Colour &p,int r,int g,int b,int a){CHECK(p.r==r);CHECK(p.g==g);CHECK(p.b==b);CHECK(p.a==a);};
	{
		AnimationScopedTarget scope(anim,outer,5,2,7,{aux.data(),5,2,8});REQUIRE(scope.active);
		auto *pixels=reinterpret_cast<Colour *>(outer.data());for(size_t i=0;i<14;++i)pixels[i]=Colour(41,42,43,44);
		REQUIRE(anim.RecolourAnimationTarget(supplied));CHECK(aux==tags);pixel(pixels[0],41,42,43,44);pixel(pixels[1],41,42,43,44);
		pixel(pixels[2],80,40,20,173);pixel(pixels[3],160,80,40,173);pixel(pixels[4],255,170,100,173);
		pixel(pixels[7],20,40,60,91);pixel(pixels[8],10,20,30,91);pixel(pixels[9],39,79,119,91);pixel(pixels[10],0,0,0,173);pixel(pixels[11],41,42,43,44);
		for(const size_t padding:{5,6,12,13})pixel(pixels[padding],41,42,43,44);
		std::array<uint16_t,9> inner_aux{};inner_aux.fill(0x80ff);const auto inner_tags=inner_aux;
		{
			AnimationScopedTarget nested(anim,inner,5,1,8,{inner_aux.data(),5,1,9});REQUIRE(nested.active);REQUIRE(anim.RecolourAnimationTarget(supplied));CHECK(inner_aux==inner_tags);pixel(reinterpret_cast<Colour *>(inner.data())[0],20,40,60,91);
		}
		CHECK(_screen.dst_ptr==outer.data());supplied.palette[227]=Colour(100,120,140,201);REQUIRE(anim.RecolourAnimationTarget(supplied));pixel(pixels[3],100,120,140,201);CHECK(aux==tags);
		const auto native_colour=anim.LookupColourInPalette(227);pixel(native_colour,7,8,9,231);CHECK(owned.data[0]==0);CHECK(std::all_of(real.begin(),real.end(),[](uint8_t b){return b==0x31;}));
	}
	CHECK(_screen.dst_ptr==real.data());Blitter::AnimationTarget recovered;REQUIRE(anim.ExchangeAnimationTarget(recovered));CHECK(recovered.data==owned.data);CHECK(recovered.pitch==owned.pitch);REQUIRE(anim.ExchangeAnimationTarget(recovered));
	anim.SetPixel(real.data(),0,0,PixelColour{227});pixel(reinterpret_cast<Colour *>(real.data())[0],7,8,9,231);CHECK(owned.data[0]==0x80e3);
}

namespace {
World3DGuiMatteObserverConfig AnimatedMatteConfig(Blitter &anim,MatteBuffers &buffers,std::span<uint16_t> black,std::span<uint16_t> white)
{
	World3DGuiMatteObserverConfig config{&anim,buffers.screen.data(),5,3,7,71,{0,0,5,3},buffers.black,buffers.white,true};
	config.black_animation=black;config.white_animation=white;config.animation_pitch=9;return config;
}
MatteBuffers AnimatedBuffers(){return {std::vector<uint8_t>(7*3*4,41),std::vector<uint8_t>(7*3*4,73),std::vector<uint8_t>(7*3*4,101)};}
void AnimatedPixel(const std::vector<uint8_t> &buffer,size_t pixel,int r,int g,int b)
{
	const auto &p=reinterpret_cast<const Colour *>(buffer.data())[pixel];CHECK(p.r==r);CHECK(p.g==g);CHECK(p.b==b);CHECK(p.a==255);
}
}

TEST_CASE("W44-008 animated matte mirrors five real scalar entrypoints and encoded sprite")
{
	AnimationDrawingRestore restore;_cur_palette.palette[227]=Colour(80,120,160);_cur_palette.palette[228]=Colour(20,40,60);_cur_palette.palette[229]=Colour(100,120,140);
	auto buffers=AnimatedBuffers();SetTestScreen(buffers.screen,5,3,7);Blitter_32bppAnim anim;anim.PostResize();
	Blitter::AnimationTarget native;REQUIRE(anim.ExchangeAnimationTarget(native));REQUIRE(native.data);const auto owned=native;REQUIRE(anim.ExchangeAnimationTarget(native));
	std::vector<uint16_t> black(9*3,0xaaaa),white(9*3,0xbbbb);
	SpriteLoader::SpriteCollection collection;auto &source=collection[ZoomLevel::Min];source.AllocateData(ZoomLevel::Min,2);source.width=2;source.height=1;source.x_offs=source.y_offs=0;source.colours=SpriteComponent::RGB;source.colours.Set(SpriteComponent::Alpha);source.colours.Set(SpriteComponent::Palette);
	source.data[0]={64,0,0,255,227};source.data[1]={30,60,90,128,0};UniquePtrSpriteAllocator allocation;const auto *encoded=anim.Encode(SpriteType::Font,collection,allocation);REQUIRE(encoded);
	World3DGuiMatteObserverScope observer(AnimatedMatteConfig(anim,buffers,black,white));REQUIRE(observer.IsActive());
	for(unsigned y=0;y<3;++y)for(unsigned x=0;x<5;++x){CHECK(black[y*9+x]==0);CHECK(white[y*9+x]==0);}
	anim.SetPixel(buffers.screen.data(),0,0,PixelColour{227});anim.DrawRect(buffers.screen.data()+4,2,1,PixelColour{228});
	anim.DrawLine(buffers.screen.data()+7*4,0,0,4,0,5,1,PixelColour{229},1,0);
	Blitter::BlitterParams params{encoded->data,nullptr,0,0,2,1,2,1,0,0,buffers.screen.data()+(2*7+1)*4,7};anim.Draw(&params,BlitterMode::Normal,ZoomLevel::Min);
	anim.DrawColourMappingRect(buffers.screen.data(),1,1,PALETTE_TO_TRANSPARENT);
	const auto result=observer.End();CHECK(result.valid);CHECK(result.mirrored_operations==5);CHECK(result.rejected_operations==0);
	for(const auto *plane:{&buffers.screen,&buffers.black,&buffers.white}){AnimatedPixel(*plane,0,48,72,96);AnimatedPixel(*plane,1,20,40,60);AnimatedPixel(*plane,2,20,40,60);AnimatedPixel(*plane,7,100,120,140);AnimatedPixel(*plane,15,40,60,80);}
	AnimatedPixel(buffers.black,16,15,30,45);AnimatedPixel(buffers.white,16,142,157,172);AnimatedPixel(buffers.screen,16,35,50,65);
	CHECK(owned.data[0]==0);CHECK(owned.data[1]==0x80e4);CHECK(owned.data[2]==0x80e4);CHECK(owned.data[2*8+1]==0x40e3);CHECK(owned.data[2*8+2]==0);
	for(const auto *aux:{&black,&white}){CHECK((*aux)[0]==0);CHECK((*aux)[1]==0x80e4);CHECK((*aux)[2]==0x80e4);for(unsigned x=0;x<5;++x)CHECK((*aux)[9+x]==0x80e5);CHECK((*aux)[19]==0x40e3);CHECK((*aux)[20]==0);}
	for(unsigned y=0;y<3;++y){for(unsigned x=5;x<9;++x){CHECK(black[y*9+x]==0xaaaa);CHECK(white[y*9+x]==0xbbbb);}for(unsigned byte=5*4;byte<7*4;++byte){CHECK(buffers.screen[y*7*4+byte]==41);CHECK(buffers.black[y*7*4+byte]==73);CHECK(buffers.white[y*7*4+byte]==101);}}
	CHECK(_screen.dst_ptr==buffers.screen.data());CHECK(_screen.pitch==7);CHECK(anim.LookupColourInPalette(227)==Colour(80,120,160));
	Blitter::AnimationTarget recovered;REQUIRE(anim.ExchangeAnimationTarget(recovered));CHECK(recovered.data==owned.data);REQUIRE(anim.ExchangeAnimationTarget(recovered));
}

TEST_CASE("W44-008 animated matte rejects invalid aux config atomically")
{
	AnimationDrawingRestore restore;auto buffers=AnimatedBuffers();SetTestScreen(buffers.screen,5,3,7);Blitter_32bppAnim anim;anim.PostResize();std::vector<uint16_t> black(27,0xaaaa),white(27,0xbbbb);std::vector<uint8_t> misaligned(55,0xcc);const auto old_black=buffers.black,old_white=buffers.white;
	auto config=AnimatedMatteConfig(anim,buffers,black,white);
	SECTION("short black"){config.black_animation=config.black_animation.first(26);}
	SECTION("short white"){config.white_animation=config.white_animation.first(26);}
	SECTION("small pitch"){config.animation_pitch=4;}
	SECTION("aux planes alias"){config.white_animation=config.black_animation;}
	SECTION("aux aliases source RGB"){config.black_animation={reinterpret_cast<uint16_t *>(buffers.screen.data()),27};}
	SECTION("aux aliases black RGB"){config.black_animation={reinterpret_cast<uint16_t *>(buffers.black.data()),27};}
	SECTION("aux aliases white RGB"){config.white_animation={reinterpret_cast<uint16_t *>(buffers.white.data()),27};}
	SECTION("unaligned aux"){config.black_animation={reinterpret_cast<uint16_t *>(misaligned.data()+1),27};}
	SECTION("source dimensions mismatch"){_screen.width=4;}
	SECTION("disabled"){_screen_disable_anim=true;}
	World3DGuiMatteObserverScope observer(config);CHECK_FALSE(observer.IsActive());CHECK_FALSE(IsWorld3DGuiMatteObserverActive());CHECK(buffers.black==old_black);CHECK(buffers.white==old_white);CHECK(std::all_of(black.begin(),black.end(),[](uint16_t v){return v==0xaaaa;}));CHECK(std::all_of(white.begin(),white.end(),[](uint16_t v){return v==0xbbbb;}));
}

TEST_CASE("W44-008 animated matte rejects unsupported writes destination and generation")
{
	AnimationDrawingRestore restore;auto buffers=AnimatedBuffers();SetTestScreen(buffers.screen,5,3,7);Blitter_32bppAnim anim;anim.PostResize();std::vector<uint16_t> black(27),white(27);World3DGuiMatteObserverScope observer(AnimatedMatteConfig(anim,buffers,black,white));REQUIRE(observer.IsActive());
	auto expected=World3DGuiMatteObserverRejection::MapDestination;
	SECTION("buffer restore"){std::array<uint32_t,3> packed{};anim.CopyFromBuffer(buffers.screen.data(),packed.data(),2,1);expected=World3DGuiMatteObserverRejection::CopyFromBuffer;}
	SECTION("scroll"){int x=0,y=0,w=2,h=1;anim.ScrollBuffer(buffers.screen.data(),x,y,w,h,1,0);expected=World3DGuiMatteObserverRejection::ScrollBuffer;}
	SECTION("destination padding"){unsigned callbacks=0;MirrorWorld3DGuiMatteObserverOperation(anim,buffers.screen.data()+5*4,0,0,1,1,7,[&](void *){++callbacks;});CHECK(callbacks==0);}
	SECTION("generation"){NotifyWorld3DGuiMatteObserverGeneration(72);expected=World3DGuiMatteObserverRejection::GenerationChanged;}
	SECTION("wrong blitter"){Blitter_32bppAnim wrong;unsigned callbacks=0;MirrorWorld3DGuiMatteObserverOperation(wrong,buffers.screen.data(),0,0,1,1,7,[&](void *){++callbacks;});CHECK(callbacks==0);}
	SECTION("disabled operation"){_screen_disable_anim=true;anim.SetPixel(buffers.screen.data(),0,0,PixelColour{0});}
	const auto result=observer.End();CHECK_FALSE(result.valid);CHECK(result.rejected_operations>=1);if(expected!=World3DGuiMatteObserverRejection::MapDestination)CHECK(result.first_rejection==expected);
}

TEST_CASE("W44-008 animated matte suppression leaves mattes and aux isolated")
{
	AnimationDrawingRestore restore;_cur_palette.palette[227]=Colour(80,120,160);auto buffers=AnimatedBuffers();SetTestScreen(buffers.screen,5,3,7);Blitter_32bppAnim anim;anim.PostResize();std::vector<uint16_t> black(27),white(27);World3DGuiMatteObserverScope observer(AnimatedMatteConfig(anim,buffers,black,white));REQUIRE(observer.IsActive());
	const auto before_black=buffers.black,before_white=buffers.white;
	{World3DGuiMatteObserverSuppressionScope suppress;anim.SetPixel(buffers.screen.data(),0,0,PixelColour{227});}
	CHECK(buffers.black==before_black);CHECK(buffers.white==before_white);CHECK(black[0]==0);CHECK(white[0]==0);
	anim.SetPixel(buffers.screen.data(),1,0,PixelColour{227});const auto result=observer.End();CHECK(result.valid);CHECK(result.mirrored_operations==1);CHECK(result.rejected_operations==0);CHECK(black[1]==0x80e3);CHECK(white[1]==0x80e3);AnimatedPixel(buffers.black,1,80,120,160);AnimatedPixel(buffers.white,1,80,120,160);
}

TEST_CASE("W44-008 animated matte callback throw invalidates publication and restores native target")
{
	AnimationDrawingRestore restore;_cur_palette.palette[227]=Colour(80,120,160);auto buffers=AnimatedBuffers();SetTestScreen(buffers.screen,5,3,7);const auto screen=_screen;Blitter_32bppAnim anim;anim.PostResize();Blitter::AnimationTarget native;REQUIRE(anim.ExchangeAnimationTarget(native));const auto owned=native;REQUIRE(anim.ExchangeAnimationTarget(native));std::vector<uint16_t> black(27),white(27);
	World3DGuiMatteObserverScope observer(AnimatedMatteConfig(anim,buffers,black,white));REQUIRE(observer.IsActive());const auto real=buffers.screen;const auto old_white=buffers.white;unsigned callbacks=0;bool caught=false;
	try{MirrorWorld3DGuiMatteObserverOperation(anim,buffers.screen.data()+4,0,0,1,1,7,[&](void *dst){++callbacks;CHECK(dst==buffers.black.data()+4);CHECK(_screen.dst_ptr==buffers.black.data());CHECK_FALSE(ShouldMirrorWorld3DGuiMatteObserver());anim.SetPixel(dst,0,0,PixelColour{227});throw 17;});}catch(int value){caught=true;CHECK(value==17);}
	CHECK(caught);CHECK(callbacks==1);CHECK(buffers.screen==real);CHECK(buffers.white==old_white);CHECK(black[1]==0x80e3);CHECK(white[1]==0);CHECK(owned.data[1]==0);
	CHECK(_screen.dst_ptr==screen.dst_ptr);CHECK(_screen.left==screen.left);CHECK(_screen.top==screen.top);CHECK(_screen.width==screen.width);CHECK(_screen.height==screen.height);CHECK(_screen.pitch==screen.pitch);CHECK(_screen.zoom==screen.zoom);
	const auto result=observer.End();CHECK_FALSE(result.valid);CHECK(result.first_rejection==World3DGuiMatteObserverRejection::ReplayFailed);CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
	anim.SetPixel(buffers.screen.data(),1,0,PixelColour{227});CHECK(owned.data[1]==0x80e3);CHECK(anim.LookupColourInPalette(227)==Colour(80,120,160));
}

namespace {
World3DGuiRuntimeOverlayBeginInput AnimatedPublicationBegin(Blitter_32bppAnim &anim,std::vector<uint8_t> &screen)
{
	auto input=RuntimeOverlayInput(anim,screen);input.graphics_epoch=77;return input;
}
World3DGuiRuntimeOverlayEndInput AnimatedPublicationEnd(){return {3,2,3,2,71,true,77};}
World3DGuiPaletteSample PublicationPalette()
{
	World3DGuiPaletteSample sample;sample.graphics_epoch=77;sample.palette_revision=9;sample.rgba[4*227]=80;sample.rgba[4*227+1]=120;sample.rgba[4*227+2]=160;sample.rgba[4*227+3]=255;return sample;
}
void DrawPending(World3DGuiRuntimeOverlayCollector &collector,Blitter_32bppAnim &anim,std::vector<uint8_t> &screen)
{
	REQUIRE(collector.Begin(AnimatedPublicationBegin(anim,screen)).error==World3DGuiRuntimeOverlayError::None);anim.SetPixel(screen.data(),1,1,PixelColour{227});REQUIRE(collector.End(AnimatedPublicationEnd()).error==World3DGuiRuntimeOverlayError::None);REQUIRE(collector.IsPending());CHECK_FALSE(collector.IsCollecting());CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
}
}

TEST_CASE("W44-008 animated publication waits for delivered palette and preserves old owned frames")
{
	AnimationDrawingRestore restore;_cur_palette.palette[227]=Colour(3,5,7);std::vector<uint8_t> screen(5*2*4,41);SetTestScreen(screen,3,2,5);Blitter_32bppAnim anim;anim.PostResize();World3DGuiRuntimeOverlayCollector collector;
	Blitter::AnimationTarget native;REQUIRE(anim.ExchangeAnimationTarget(native));const auto owned=native;REQUIRE(anim.ExchangeAnimationTarget(native));
	DrawPending(collector,anim,screen);World3DGuiRuntimeOverlayError error;CHECK_FALSE(collector.Consume(true,error));CHECK(error==World3DGuiRuntimeOverlayError::None);CHECK(collector.PublicationSerial()==0);
	const auto real=screen;const std::vector<uint16_t> tags(owned.data,owned.data+owned.pitch*owned.height);auto sample=PublicationPalette();
	REQUIRE(collector.FinalizeAnimated(&anim,sample,AnimatedPublicationEnd()).error==World3DGuiRuntimeOverlayError::None);CHECK_FALSE(collector.IsPending());auto first=collector.Consume(true,error);REQUIRE(first);CHECK(first->serial==1);CHECK(first->graphics_epoch==77);CHECK(first->palette_revision==9);
	const auto expected=std::vector<uint8_t>{80,120,160,255};CHECK(first->overlay.pitch==5);CHECK(std::equal(expected.begin(),expected.end(),first->overlay.premultiplied_rgba.begin()+24));CHECK(first->overlay.alpha_histogram[255]==1);CHECK(first->overlay.alpha_histogram[0]==5);CHECK(screen==real);CHECK(std::equal(tags.begin(),tags.end(),owned.data));CHECK(anim.LookupColourInPalette(227)==Colour(3,5,7));
	const auto previous=first->overlay.premultiplied_rgba;sample.palette_revision=10;sample.rgba[4*227]=100;sample.rgba[4*227+1]=140;sample.rgba[4*227+2]=180;
	for(unsigned frame=0;frame<2;++frame){DrawPending(collector,anim,screen);REQUIRE(collector.FinalizeAnimated(&anim,sample,AnimatedPublicationEnd()).error==World3DGuiRuntimeOverlayError::None);const auto next=collector.Consume(true,error);REQUIRE(next);CHECK(next->serial==frame+2);CHECK(next->graphics_epoch==77);CHECK(next->palette_revision==10);CHECK(next->overlay.pitch==5);CHECK(next->overlay.premultiplied_rgba[24]==100);CHECK(next->overlay.premultiplied_rgba[25]==140);CHECK(next->overlay.premultiplied_rgba[26]==180);CHECK(next->overlay.premultiplied_rgba[27]==255);CHECK(first->overlay.premultiplied_rgba==previous);CHECK(screen==real);CHECK(std::equal(tags.begin(),tags.end(),owned.data));CHECK(anim.LookupColourInPalette(227)==Colour(3,5,7));}
}

TEST_CASE("W44-008 animated publication rejects stale finalize inputs without advancing serial")
{
	AnimationDrawingRestore restore;_cur_palette.palette[227]=Colour(3,5,7);std::vector<uint8_t> screen(5*2*4,41);SetTestScreen(screen,3,2,5);Blitter_32bppAnim anim,other;anim.PostResize();World3DGuiRuntimeOverlayCollector collector;DrawPending(collector,anim,screen);auto sample=PublicationPalette();auto end=AnimatedPublicationEnd();Blitter *current=&anim;
	SECTION("wrong palette graphics"){sample.graphics_epoch=78;}
	SECTION("zero graphics"){sample.graphics_epoch=0;}
	SECTION("zero revision"){sample.palette_revision=0;}
	SECTION("wrong live scalar Anim identity"){current=&other;}
	SECTION("no current blitter"){current=nullptr;}
	SECTION("not main thread"){end.caller_is_main_thread=false;}
	SECTION("surface generation"){++end.generation;}
	SECTION("logical extent"){++end.logical_width;}
	SECTION("drawable extent"){++end.drawable_height;}
	SECTION("end graphics"){++end.graphics_epoch;}
	CHECK(collector.FinalizeAnimated(current,sample,end).error!=World3DGuiRuntimeOverlayError::None);CHECK_FALSE(collector.IsPending());CHECK(collector.PublicationSerial()==0);World3DGuiRuntimeOverlayError error;CHECK_FALSE(collector.Consume(true,error));
	CHECK(collector.FinalizeAnimated(&anim,PublicationPalette(),AnimatedPublicationEnd()).error!=World3DGuiRuntimeOverlayError::None);CHECK(collector.PublicationSerial()==0);
}

TEST_CASE("W44-008 animated publication requires graphics at begin and matching graphics at end")
{
	AnimationDrawingRestore restore;_cur_palette.palette[227]=Colour(3,5,7);std::vector<uint8_t> screen(5*2*4,41);SetTestScreen(screen,3,2,5);Blitter_32bppAnim anim;anim.PostResize();World3DGuiRuntimeOverlayCollector collector;auto begin=AnimatedPublicationBegin(anim,screen);begin.graphics_epoch=0;
	CHECK(collector.Begin(begin).error!=World3DGuiRuntimeOverlayError::None);CHECK_FALSE(collector.IsCollecting());CHECK_FALSE(collector.IsPending());CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
	begin.graphics_epoch=77;REQUIRE(collector.Begin(begin).error==World3DGuiRuntimeOverlayError::None);anim.SetPixel(screen.data(),1,1,PixelColour{227});auto end=AnimatedPublicationEnd();end.graphics_epoch=78;
	CHECK(collector.End(end).error!=World3DGuiRuntimeOverlayError::None);CHECK_FALSE(collector.IsPending());CHECK_FALSE(collector.IsCollecting());CHECK_FALSE(IsWorld3DGuiMatteObserverActive());CHECK(collector.PublicationSerial()==0);World3DGuiRuntimeOverlayError error;CHECK_FALSE(collector.Consume(true,error));
}

TEST_CASE("W44-008 animated publication cancel recycle reset and new begin discard pending")
{
	AnimationDrawingRestore restore;_cur_palette.palette[227]=Colour(3,5,7);std::vector<uint8_t> screen(5*2*4,41);SetTestScreen(screen,3,2,5);Blitter_32bppAnim anim;anim.PostResize();World3DGuiRuntimeOverlayCollector collector;DrawPending(collector,anim,screen);REQUIRE(collector.FinalizeAnimated(&anim,PublicationPalette(),AnimatedPublicationEnd()).error==World3DGuiRuntimeOverlayError::None);World3DGuiRuntimeOverlayError error;auto consumed=collector.Consume(true,error);REQUIRE(consumed);
	DrawPending(collector,anim,screen);CHECK_FALSE(collector.Recycle(std::move(*consumed),true));CHECK(collector.IsPending());CHECK(collector.PublicationSerial()==1);REQUIRE(collector.Cancel(true).error==World3DGuiRuntimeOverlayError::None);CHECK_FALSE(collector.IsPending());CHECK_FALSE(collector.Consume(true,error));CHECK(collector.PublicationSerial()==1);
	DrawPending(collector,anim,screen);REQUIRE(collector.Begin(AnimatedPublicationBegin(anim,screen)).error==World3DGuiRuntimeOverlayError::None);CHECK_FALSE(collector.IsPending());CHECK(collector.IsCollecting());REQUIRE(collector.Cancel(true).error==World3DGuiRuntimeOverlayError::None);CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
	DrawPending(collector,anim,screen);REQUIRE(collector.Reset(true).error==World3DGuiRuntimeOverlayError::None);CHECK_FALSE(collector.IsPending());CHECK_FALSE(collector.IsCollecting());CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::StorageBytes(collector)==0);CHECK(collector.PublicationSerial()==1);CHECK_FALSE(collector.Consume(true,error));
	DrawPending(collector,anim,screen);REQUIRE(collector.FinalizeAnimated(&anim,PublicationPalette(),AnimatedPublicationEnd()).error==World3DGuiRuntimeOverlayError::None);auto fresh=collector.Consume(true,error);REQUIRE(fresh);CHECK(fresh->serial==2);CHECK(fresh->overlay.alpha_histogram[255]==1);CHECK(fresh->overlay.alpha_histogram[0]==5);
}

TEST_CASE("W44-008 animated publication charges aux storage before allocation and preserves Simple path")
{
	AnimationDrawingRestore restore;_cur_palette.palette[227]=Colour(3,5,7);std::vector<uint8_t> screen(5*2*4,41);Blitter_32bppAnim anim;World3DGuiRuntimeOverlayCollector collector;
	{
		/* Reusing black as RGBA retains2RGB+2aux=300MiB, not400MiB. */
		std::vector<uint8_t> large_screen(size_t(4096)*6400*4,0);SetTestScreen(large_screen,4096,6400,4096);
		World3DGuiRuntimeOverlayBeginInput large{&anim,large_screen.data(),4096,6400,4096,4096,6400,4096,6400,71,{0,0,4096,6400},true,77};
		REQUIRE(collector.Begin(large).error==World3DGuiRuntimeOverlayError::None);CHECK(collector.IsCollecting());CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::StorageBytes(collector)<=384u*1024u*1024u);REQUIRE(collector.Cancel(true).error==World3DGuiRuntimeOverlayError::None);CHECK_FALSE(collector.IsPending());REQUIRE(collector.Reset(true).error==World3DGuiRuntimeOverlayError::None);CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::StorageBytes(collector)==0);
	}
	/* Valid small backing storage: over-limit metadata must reject before reads
	 * or allocations, for both source RGB and expanded output separately. */
	SetTestScreen(screen,4096,8193,4096);World3DGuiRuntimeOverlayBeginInput oversized{&anim,screen.data(),4096,8193,4096,4096,8193,4096,8193,71,{0,0,4096,8193},true,77};
	CHECK(collector.Begin(oversized).error==World3DGuiRuntimeOverlayError::AllocationTooLarge);CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::StorageBytes(collector)==0);CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
	SetTestScreen(screen,3,2,5);auto output=AnimatedPublicationBegin(anim,screen);output.drawable_width=4096;output.drawable_height=8193;CHECK(collector.Begin(output).error==World3DGuiRuntimeOverlayError::AllocationTooLarge);CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::StorageBytes(collector)==0);CHECK_FALSE(IsWorld3DGuiMatteObserverActive());
	for(const unsigned width:{3u,6u,3u}){
		const unsigned height=width==3?2:4,pitch=width+2;std::vector<uint8_t> pixels(size_t(pitch)*height*4,41);SetTestScreen(pixels,width,height,pitch);anim.PostResize();
		World3DGuiRuntimeOverlayBeginInput begin{&anim,pixels.data(),width,height,pitch,width,height,width*2,height*2,71,{0,0,int(width),int(height)},true,77};const World3DGuiRuntimeOverlayEndInput end{width,height,width*2,height*2,71,true,77};
		const size_t source=size_t(pitch)*height*4,expanded=size_t(width*2)*(height*2)*4,aux=size_t(width)*height*2*sizeof(uint16_t),bound=std::max(source,expanded)+source+aux;
		REQUIRE(collector.Begin(begin).error==World3DGuiRuntimeOverlayError::None);CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::StorageBytes(collector)<=bound);anim.SetPixel(pixels.data(),1,1,PixelColour{227});REQUIRE(collector.End(end).error==World3DGuiRuntimeOverlayError::None);CHECK(collector.IsPending());CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::StorageBytes(collector)<=bound);
		REQUIRE(collector.FinalizeAnimated(&anim,PublicationPalette(),end).error==World3DGuiRuntimeOverlayError::None);CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::StorageBytes(collector)<=bound);World3DGuiRuntimeOverlayError error;auto publication=collector.Consume(true,error);REQUIRE(publication);CHECK(publication->overlay.width==width*2);CHECK(publication->overlay.height==height*2);CHECK(publication->overlay.alpha_histogram[255]==1);REQUIRE(collector.Recycle(std::move(*publication),true));CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::StorageBytes(collector)<=bound);
	}
	REQUIRE(collector.Reset(true).error==World3DGuiRuntimeOverlayError::None);CHECK(World3DGuiRuntimeOverlayCollectorTestAccess::StorageBytes(collector)==0);
	SetTestScreen(screen,3,2,5);Blitter_32bppSimple simple;World3DGuiRuntimeOverlayCollector plain_collector;REQUIRE(plain_collector.Begin(RuntimeOverlayInput(simple,screen)).error==World3DGuiRuntimeOverlayError::None);simple.SetPixel(screen.data(),1,1,PixelColour{0});REQUIRE(plain_collector.End({3,2,3,2,71,true}).error==World3DGuiRuntimeOverlayError::None);CHECK_FALSE(plain_collector.IsPending());World3DGuiRuntimeOverlayError error;const auto plain=plain_collector.Consume(true,error);REQUIRE(plain);CHECK(plain->serial==1);CHECK(plain->graphics_epoch==0);CHECK(plain->palette_revision==0);
}
