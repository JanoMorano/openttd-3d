#include "world3d_gui_alpha_overlay.h"
#include "world3d_gui_parallel_rows.h"

#include <algorithm>
#include <array>
#include <limits>
#include <mutex>

namespace {
int BlendBlack(int s, int a) { return a == 255 ? s : s * a / 256; }
int BlendWhite(int s, int a) { return a == 255 ? s : 255 + (s - 255) * a / 256; }

bool SameMetadata(const World3DGuiFrameCapture &a, const World3DGuiFrameCapture &b)
{
	return a.width == b.width && a.height == b.height && a.pitch == b.pitch && a.bytes_per_pixel == b.bytes_per_pixel && a.logical_width == b.logical_width && a.logical_height == b.logical_height && a.drawable_width == b.drawable_width && a.drawable_height == b.drawable_height && a.dirty.left == b.dirty.left && a.dirty.top == b.dirty.top && a.dirty.right == b.dirty.right && a.dirty.bottom == b.dirty.bottom && a.full_frame == b.full_frame && a.view_generation == b.view_generation;
}

/* Packed (error << 8) | straight-sRGB. The table is bounded (32 MiB) and
 * built once from the exact /256 equations; lookup replaces a 256*256 search. */
using MatteLut = std::array<uint16_t, 256u * 256u * 256u>;
static_assert(sizeof(MatteLut) == WORLD3D_GUI_ALPHA_OVERLAY_MATTE_LUT_BYTES);
MatteLut &GetMatteLut()
{
	static MatteLut lut;
	static std::once_flag once;
	std::call_once(once, [] {
		lut.fill(0xFFFFu);
		for (int a = 0; a <= 255; ++a) for (int s = 0; s <= 255; ++s) {
			const int b0 = BlendBlack(s, a), w0 = BlendWhite(s, a);
			for (int db = -1; db <= 1; ++db) for (int dw = -1; dw <= 1; ++dw) {
				const int b = b0 + db, w = w0 + dw;
				if (b < 0 || b > 255 || w < 0 || w > 255) continue;
				const uint16_t value = static_cast<uint16_t>((std::max(std::abs(db), std::abs(dw)) << 8) | s);
				uint16_t &slot = lut[(a * 256u + b) * 256u + w];
				if (value < slot) slot = value;
			}
		}
	});
	return lut;
}
}

namespace {
bool ReconstructMattes(const World3DGuiFrameCaptureInput &input, std::vector<uint8_t> &&black, std::vector<uint8_t> &&white, World3DGuiAlphaOverlay &overlay, std::vector<uint8_t> &&rgba, bool reuse_black_as_rgba = false)
{
	const size_t bytes = black.size();
	if (reuse_black_as_rgba) rgba = std::move(black); else rgba.assign(bytes, 0);
	World3DGuiAlphaOverlay result{input.width, input.height, input.pitch, input.dirty, input.view_generation, std::move(black), std::move(white), std::move(rgba), 0, {}};
	result.black_reused_as_rgba = reuse_black_as_rgba;
	const auto &black_pixels = reuse_black_as_rgba ? result.premultiplied_rgba : result.black_bgra;
	const auto &white_pixels = result.white_bgra;
	const MatteLut &lut = GetMatteLut();
	constexpr size_t block_pixels = 1024;
	static constexpr auto transparent_black = [] {
		std::array<uint8_t, block_pixels * 4> bytes{};
		for (size_t i = 3; i < bytes.size(); i += 4) bytes[i] = 255;
		return bytes;
	}();
	static constexpr auto transparent_white = [] {
		std::array<uint8_t, block_pixels * 4> bytes{};
		bytes.fill(255);
		return bytes;
	}();
	/* Rows are independent, so bands of them are rebuilt side by side and only the counts are joined. */
	struct Band {
		std::array<uint32_t, 256> alpha_histogram{};
		decltype(World3DGuiAlphaOverlay::block_probes) block_probes = 0;
		uint8_t max_matte_residual = 0;
		bool valid = false;
	};
	std::array<Band, WORLD3D_GUI_MAX_BANDS> bands{};
	const size_t band_count = World3DGuiBandCount(uint64_t(input.width) * input.height, input.height);
	uint8_t *const premultiplied = result.premultiplied_rgba.data();
	const auto rebuild = [&](size_t index) -> bool {
	Band &band = bands[index];
	for (uint32_t y = uint32_t(uint64_t(input.height) * index / band_count), end = uint32_t(uint64_t(input.height) * (index + 1) / band_count); y < end; ++y) for (uint32_t x = 0; x < input.width;) {
		const size_t p = (static_cast<size_t>(y) * input.pitch + x) * 4u;
		const size_t count = std::min<size_t>(input.width - x, block_pixels);
		/* A mixed block falls back pixel by pixel; do not rescan its overlapping suffixes. */
		if (count > 1 && x % block_pixels == 0) {
			++band.block_probes;
			const auto *b = black_pixels.data() + p, *w = white_pixels.data() + p;
			if (std::equal(transparent_black.begin(), transparent_black.begin() + count * 4, b) && std::equal(transparent_white.begin(), transparent_white.begin() + count * 4, w)) {
				if (reuse_black_as_rgba) std::fill_n(premultiplied + p, count * 4u, 0);
				band.alpha_histogram[0] += count;
				x += count;
				continue;
			}
			if (std::equal(b, b + count * 4, w)) {
				for (size_t i = 0; i < count * 4; i += 4) {
					auto *out = premultiplied + p + i;
					const std::array<uint8_t, 3> rgb{b[i + 2], b[i + 1], b[i]};
					std::copy(rgb.begin(), rgb.end(), out); out[3] = 255;
				}
				band.alpha_histogram[255] += count;
				x += count;
				continue;
			}
		}
		++x;
		if (black_pixels[p] == 0 && black_pixels[p + 1] == 0 && black_pixels[p + 2] == 0 && white_pixels[p] == 255 && white_pixels[p + 1] == 255 && white_pixels[p + 2] == 255) {
			if (reuse_black_as_rgba) premultiplied[p + 3] = 0;
			++band.alpha_histogram[0];
			continue;
		}
		if (std::equal(black_pixels.data() + p, black_pixels.data() + p + 3, white_pixels.data() + p)) {
			auto *out = premultiplied + p;
			const std::array<uint8_t, 3> rgb{black_pixels[p + 2], black_pixels[p + 1], black_pixels[p]};
			std::copy(rgb.begin(), rgb.end(), out); out[3] = 255;
			++band.alpha_histogram[255];
			continue;
		}
		for (int c = 0; c < 3; ++c) if (black_pixels[p + c] > white_pixels[p + c]) return false;
		const int difference = (white_pixels[p] - black_pixels[p] + white_pixels[p + 1] - black_pixels[p + 1] + white_pixels[p + 2] - black_pixels[p + 2]) / 3;
		const int centre = difference == 0 ? 255 : std::clamp(256 - difference, 0, 254);
		const std::array<int, WORLD3D_GUI_ALPHA_OVERLAY_MAX_ALPHA_CANDIDATES> candidates = {centre - 1, centre, centre + 1, 0, 255};
		int best_a = -1, best_error = 2;
		int colours[3]{};
		for (int a : candidates) {
			if (a < 0 || a > 255) continue;
			int error = 0, candidate[3]{};
			for (int c = 0; c < 3; ++c) {
				const int b = black_pixels[p + c], w = white_pixels[p + c];
				const uint16_t fit = lut[(a * 256u + b) * 256u + w];
				if (fit == 0xFFFFu) { error = 3; break; }
				error = std::max(error, static_cast<int>(fit >> 8)); candidate[c] = fit & 0xFF;
			}
			if (error < best_error || (error == best_error && best_a > 0 && a == 0)) { best_error = error; best_a = a; std::copy(std::begin(candidate), std::end(candidate), std::begin(colours)); }
		}
		if (best_a < 0 || best_error > 1) return false;
		/* a=1 is byte-for-byte indistinguishable from a transparent pixel on
		 * black/white /256 mattes; canonicalise it to transparent. */
		if (best_a == 1 && black_pixels[p] == 0 && black_pixels[p + 1] == 0 && black_pixels[p + 2] == 0 && white_pixels[p] == 255 && white_pixels[p + 1] == 255 && white_pixels[p + 2] == 255) best_a = 0;
		const int out_a = best_a == 255 ? 255 : (best_a * 255 + 128) / 256;
		for (int c = 0; c < 3; ++c) premultiplied[p + (2 - c)] = static_cast<uint8_t>((colours[c] * out_a + 127) / 255); // BGRA -> RGBA
		premultiplied[p + 3] = static_cast<uint8_t>(out_a);
		band.max_matte_residual = std::max(band.max_matte_residual, static_cast<uint8_t>(best_error));
		++band.alpha_histogram[out_a];
	}
	return true;
	};
	auto work = [&](size_t index) { bands[index].valid = rebuild(index); };
	ForEachWorld3DGuiBand(band_count, work);
	for (size_t index = 0; index < band_count; ++index) {
		const Band &band = bands[index];
		if (!band.valid) return false;
		for (size_t alpha = 0; alpha < band.alpha_histogram.size(); ++alpha) result.alpha_histogram[alpha] += band.alpha_histogram[alpha];
		result.block_probes += band.block_probes;
		result.max_matte_residual = std::max(result.max_matte_residual, band.max_matte_residual);
	}
	/* Preserve padding exactly for bounded artifacts; it is not overlay data. */
	if (!reuse_black_as_rgba) for (uint32_t y = 0; y < input.height; ++y) for (uint32_t x = input.width; x < input.pitch; ++x) {
		const size_t p = (static_cast<size_t>(y) * input.pitch + x) * 4u;
		std::copy_n(black_pixels.data() + p, 4u, result.premultiplied_rgba.data() + p);
	}
	overlay = std::move(result);
	return ValidateWorld3DGuiAlphaOverlay(overlay);
}
}

bool ReconstructWorld3DGuiAlphaOverlay(World3DGuiFrameCapture black, World3DGuiFrameCapture white, World3DGuiAlphaOverlay &overlay)
{
	if (!ValidateWorld3DGuiFrameCapture(black) || !ValidateWorld3DGuiFrameCapture(white) || !SameMetadata(black, white)) return false;
	const World3DGuiFrameCaptureInput input{black.bgra.data(), black.width, black.height, black.pitch, black.bytes_per_pixel, black.logical_width, black.logical_height, black.drawable_width, black.drawable_height, black.view_generation, black.dirty, black.full_frame};
	return ReconstructMattes(input, std::move(black.bgra), std::move(white.bgra), overlay, {});
}

bool ReconstructWorld3DGuiAlphaOverlay(const World3DGuiFrameCaptureInput &input, std::vector<uint8_t> &&black, std::vector<uint8_t> &&white, World3DGuiAlphaOverlay &overlay, std::vector<uint8_t> &&recycled_rgba, bool reuse_black_as_rgba)
{
	if (&recycled_rgba == &overlay.black_bgra || &recycled_rgba == &overlay.white_bgra || &recycled_rgba == &overlay.premultiplied_rgba) return false;
	if (&black == &white || &black == &recycled_rgba || &white == &recycled_rgba || input.bgra != black.data() || !ValidateWorld3DGuiFrameCaptureInput(input, black.size())) return false;
	auto white_input = input;
	white_input.bgra = white.data();
	if (!ValidateWorld3DGuiFrameCaptureInput(white_input, white.size())) return false;
	return ReconstructMattes(input, std::move(black), std::move(white), overlay, std::move(recycled_rgba), reuse_black_as_rgba);
}

bool ValidateWorld3DGuiAlphaOverlay(const World3DGuiAlphaOverlay &overlay)
{
	if (overlay.width == 0 || overlay.height == 0 || overlay.pitch < overlay.width || overlay.generation == 0 || overlay.max_matte_residual > 1) return false;
	if (overlay.pitch > std::numeric_limits<size_t>::max() / overlay.height / 4u) return false;
	const size_t size = static_cast<size_t>(overlay.pitch) * overlay.height * 4u;
	const bool source_canvas = overlay.matte_width != 0 || overlay.matte_height != 0 || overlay.matte_pitch != 0;
	const uint32_t width = source_canvas ? overlay.matte_width : overlay.width;
	const uint32_t height = source_canvas ? overlay.matte_height : overlay.height;
	const uint32_t pitch = source_canvas ? overlay.matte_pitch : overlay.pitch;
	if (width == 0 || height == 0 || width > overlay.width || height > overlay.height || pitch < width || pitch > std::numeric_limits<size_t>::max() / height / 4u) return false;
	const size_t matte_size = static_cast<size_t>(pitch) * height * 4u;
	if (size > 256u * 1024u * 1024u || matte_size > 256u * 1024u * 1024u ||
		(overlay.black_reused_as_rgba ? !overlay.black_bgra.empty() : overlay.black_bgra.size() != matte_size) ||
		overlay.white_bgra.size() != matte_size || overlay.premultiplied_rgba.size() != size) return false;
	uint64_t histogram_total = 0;
	for (uint32_t value : overlay.alpha_histogram) histogram_total += value;
	return histogram_total == static_cast<uint64_t>(width) * height;
}
