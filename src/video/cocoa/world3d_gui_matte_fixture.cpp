/* Platform-neutral W02-011 single-pass matte fixture. */
#include "world3d_gui_matte_fixture.h"

#include "../../debug.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>

namespace {
constexpr char MAGIC[] = "OTTD-W02-011-MATTE";
constexpr uint32_t VERSION = 1;
constexpr size_t MAX_BYTES = 256u * 1024u * 1024u;

uint64_t Hash(const uint8_t *data, size_t size)
{
	uint64_t value = 1469598103934665603ULL;
	for (size_t i = 0; i < size; ++i) value = (value ^ data[i]) * 1099511628211ULL;
	return value;
}

uint64_t PaddingHash(const uint8_t *data, uint32_t width, uint32_t height, uint32_t pitch)
{
	uint64_t value = 1469598103934665603ULL;
	for (uint32_t y = 0; y < height; ++y) value = (value ^ Hash(data + (static_cast<size_t>(y) * pitch + width) * 4u, static_cast<size_t>(pitch - width) * 4u)) * 1099511628211ULL;
	return value;
}

bool ValidRect(const World3DGuiCaptureRect &rect, uint32_t width, uint32_t height)
{
	return rect.left >= 0 && rect.top >= 0 && rect.left <= rect.right && rect.top <= rect.bottom && rect.right <= static_cast<int>(width) && rect.bottom <= static_cast<int>(height);
}

template <typename T> bool Write(std::ostream &stream, T value)
{
	for (size_t i = 0; i < sizeof(value); ++i) stream.put(static_cast<char>((static_cast<uint64_t>(value) >> (i * 8u)) & 0xFFu));
	return stream.good();
}

template <typename T> bool Read(std::istream &stream, T &value)
{
	uint64_t result = 0;
	for (size_t i = 0; i < sizeof(value); ++i) { const int byte = stream.get(); if (byte == EOF) return false; result |= static_cast<uint64_t>(static_cast<uint8_t>(byte)) << (i * 8u); }
	value = static_cast<T>(result);
	return true;
}

bool WriteBytes(std::ostream &stream, const std::vector<uint8_t> &bytes)
{
	return bytes.size() <= MAX_BYTES && Write(stream, static_cast<uint32_t>(bytes.size())) && (bytes.empty() || (stream.write(reinterpret_cast<const char *>(bytes.data()), bytes.size()), stream.good()));
}

bool ReadBytes(std::istream &stream, std::vector<uint8_t> &bytes, size_t &total_bytes)
{
	uint32_t size;
	if (!Read(stream, size) || size > MAX_BYTES - total_bytes) return false;
	total_bytes += size;
	bytes.resize(size);
	return size == 0 || (stream.read(reinterpret_cast<char *>(bytes.data()), size), stream.good());
}

bool WriteCapture(std::ostream &stream, const World3DGuiFrameCapture &capture)
{
	return Write(stream, capture.width) && Write(stream, capture.height) && Write(stream, capture.pitch) && Write(stream, capture.bytes_per_pixel) && Write(stream, capture.logical_width) && Write(stream, capture.logical_height) && Write(stream, capture.drawable_width) && Write(stream, capture.drawable_height) && Write(stream, capture.view_generation) && Write(stream, capture.dirty.left) && Write(stream, capture.dirty.top) && Write(stream, capture.dirty.right) && Write(stream, capture.dirty.bottom) && Write(stream, static_cast<uint8_t>(capture.full_frame)) && Write(stream, capture.payload_hash) && Write(stream, capture.padding_hash) && WriteBytes(stream, capture.bgra);
}

bool ReadCapture(std::istream &stream, World3DGuiFrameCapture &capture, size_t &total_bytes)
{
	uint8_t full;
	if (!Read(stream, capture.width) || !Read(stream, capture.height) || !Read(stream, capture.pitch) || !Read(stream, capture.bytes_per_pixel) || !Read(stream, capture.logical_width) || !Read(stream, capture.logical_height) || !Read(stream, capture.drawable_width) || !Read(stream, capture.drawable_height) || !Read(stream, capture.view_generation) || !Read(stream, capture.dirty.left) || !Read(stream, capture.dirty.top) || !Read(stream, capture.dirty.right) || !Read(stream, capture.dirty.bottom) || !Read(stream, full) || full > 1 || !Read(stream, capture.payload_hash) || !Read(stream, capture.padding_hash) || !ReadBytes(stream, capture.bgra, total_bytes)) return false;
	capture.full_frame = full != 0;
	return ValidateWorld3DGuiFrameCapture(capture);
}

bool WriteOverlay(std::ostream &stream, const World3DGuiAlphaOverlay &overlay)
{
	if (!Write(stream, overlay.width) || !Write(stream, overlay.height) || !Write(stream, overlay.pitch) || !Write(stream, overlay.dirty.left) || !Write(stream, overlay.dirty.top) || !Write(stream, overlay.dirty.right) || !Write(stream, overlay.dirty.bottom) || !Write(stream, overlay.generation) || !Write(stream, overlay.max_matte_residual)) return false;
	for (uint32_t value : overlay.alpha_histogram) if (!Write(stream, value)) return false;
	return WriteBytes(stream, overlay.black_bgra) && WriteBytes(stream, overlay.white_bgra) && WriteBytes(stream, overlay.premultiplied_rgba);
}

bool ReadOverlay(std::istream &stream, World3DGuiAlphaOverlay &overlay, size_t &total_bytes)
{
	if (!Read(stream, overlay.width) || !Read(stream, overlay.height) || !Read(stream, overlay.pitch) || !Read(stream, overlay.dirty.left) || !Read(stream, overlay.dirty.top) || !Read(stream, overlay.dirty.right) || !Read(stream, overlay.dirty.bottom) || !Read(stream, overlay.generation) || !Read(stream, overlay.max_matte_residual)) return false;
	for (uint32_t &value : overlay.alpha_histogram) if (!Read(stream, value)) return false;
	return ReadBytes(stream, overlay.black_bgra, total_bytes) && ReadBytes(stream, overlay.white_bgra, total_bytes) && ReadBytes(stream, overlay.premultiplied_rgba, total_bytes) && ValidateWorld3DGuiAlphaOverlay(overlay);
}

struct Runtime {
	World3DGuiMatteFixtureMetadata metadata{};
	World3DGuiMatteFixture fixture{};
	std::vector<uint8_t> black, white;
	uint32_t width = 0, height = 0, pitch = 0;
	uint64_t screen_padding_hash = 0;
	bool active = false;
	bool ready = false;
};

Runtime &GetRuntime() { static Runtime runtime; return runtime; }

bool HelpAlpha(const World3DGuiMatteFixture &fixture, bool &opaque, bool &partial)
{
	opaque = partial = false;
	if (!ValidRect(fixture.help_rect, fixture.overlay.width, fixture.overlay.height)) return false;
	for (int y = fixture.help_rect.top; y < fixture.help_rect.bottom; ++y) for (int x = fixture.help_rect.left; x < fixture.help_rect.right; ++x) {
		const uint8_t alpha = fixture.overlay.premultiplied_rgba[(static_cast<size_t>(y) * fixture.overlay.pitch + x) * 4u + 3];
		opaque = opaque || alpha == 255;
		partial = partial || (alpha > 0 && alpha < 255);
	}
	return opaque;
}

bool TransparentViewport(const World3DGuiMatteFixture &fixture)
{
	if (!ValidRect(fixture.viewport_rect, fixture.overlay.width, fixture.overlay.height)) return false;
	for (int y = fixture.viewport_rect.top; y < fixture.viewport_rect.bottom; ++y) for (int x = fixture.viewport_rect.left; x < fixture.viewport_rect.right; ++x) {
		if (x >= fixture.help_rect.left && x < fixture.help_rect.right && y >= fixture.help_rect.top && y < fixture.help_rect.bottom) continue;
		if (x >= fixture.cursor_rect.left && x < fixture.cursor_rect.right && y >= fixture.cursor_rect.top && y < fixture.cursor_rect.bottom) continue;
		const uint8_t alpha = fixture.overlay.premultiplied_rgba[(static_cast<size_t>(y) * fixture.overlay.pitch + x) * 4u + 3];
		if (alpha != 0) return false;
	}
	return true;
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

bool CursorOverlay(const World3DGuiMatteFixture &fixture, bool &partial, bool &without_halo)
{
	partial = without_halo = false;
	if (!ValidRect(fixture.cursor_rect, fixture.overlay.width, fixture.overlay.height) || fixture.cursor_rect.right - fixture.cursor_rect.left != 16 || fixture.cursor_rect.bottom - fixture.cursor_rect.top != 16) return false;
	for (uint32_t y = 0; y < 16; ++y) for (uint32_t x = 0; x < 16; ++x) {
		const size_t offset = (static_cast<size_t>(fixture.cursor_rect.top + y) * fixture.overlay.pitch + fixture.cursor_rect.left + x) * 4u;
		const uint8_t alpha = CursorAlpha(x, y);
		const auto &rgba = fixture.overlay.premultiplied_rgba;
		if (alpha == 0) {
			if (rgba[offset + 3] != 0) return false;
			continue;
		}
		partial = partial || alpha < 255;
		const uint8_t expected_g = static_cast<uint8_t>((206u * alpha + 127u) / 255u);
		if (std::abs(static_cast<int>(rgba[offset]) - alpha) > 1 || std::abs(static_cast<int>(rgba[offset + 1]) - expected_g) > 1 || rgba[offset + 2] > 1 || std::abs(static_cast<int>(rgba[offset + 3]) - alpha) > 1) return false;
	}
	without_halo = true;
	return partial;
}

bool WithinArtifactBudget(const World3DGuiMatteFixture &fixture)
{
	size_t total = 0;
	for (const auto *bytes : {&fixture.black.bgra, &fixture.white.bgra, &fixture.overlay.black_bgra, &fixture.overlay.white_bgra, &fixture.overlay.premultiplied_rgba}) {
		if (bytes->size() > MAX_BYTES - total) return false;
		total += bytes->size();
	}
	return true;
}

bool HasPartialAlpha(const World3DGuiAlphaOverlay &overlay)
{
	for (size_t alpha = 1; alpha < 255; ++alpha) if (overlay.alpha_histogram[alpha] != 0) return true;
	return false;
}
}

bool IsWorld3DGuiMatteFixtureProbeEnabled()
{
	const char *value = std::getenv("OPENTTD_W02_011_CAPTURE_PROBE");
	return value != nullptr && std::strcmp(value, "matte-v1") == 0;
}

bool SetWorld3DGuiMatteFixtureMetadata(const World3DGuiMatteFixtureMetadata &metadata)
{
	if (!metadata.caller_is_main_thread || metadata.host_view_identity == 0 || metadata.generation == 0 || metadata.host_window_count != 1 || metadata.logical_width == 0 || metadata.logical_height == 0 || metadata.drawable_width == 0 || metadata.drawable_height == 0) return false;
	GetRuntime().metadata = metadata;
	return true;
}

bool BeginWorld3DGuiMatteFixture(Blitter *blitter, uint8_t *screen_bgra, uint32_t width, uint32_t height, uint32_t pitch, uint32_t window_count, uint32_t help_window_count, World3DGuiCaptureRect help_rect, World3DGuiCaptureRect viewport_rect)
{
	Runtime &runtime = GetRuntime();
	if (runtime.active || screen_bgra == nullptr || width == 0 || height == 0 || pitch < width || !ValidRect(help_rect, width, height) || !ValidRect(viewport_rect, width, height) || pitch > std::numeric_limits<size_t>::max() / height / 4u) return false;
	const size_t bytes = static_cast<size_t>(pitch) * height * 4u;
	if (bytes > MAX_BYTES / 5u || runtime.metadata.generation == 0) return false;
	runtime.black.assign(bytes, 0);
	runtime.white.assign(bytes, 0);
	if (!StampWorld3DGuiFramePaddingSentinel(runtime.black.data(), width, height, pitch, 4) || !StampWorld3DGuiFramePaddingSentinel(runtime.white.data(), width, height, pitch, 4)) return false;
	World3DGuiMatteObserverConfig config{blitter, screen_bgra, width, height, pitch, runtime.metadata.generation, {0, 0, static_cast<int>(width), static_cast<int>(height)}, runtime.black, runtime.white, runtime.metadata.caller_is_main_thread};
	if (!BeginWorld3DGuiMatteObserver(config)) return false;
	runtime.fixture = {};
	runtime.fixture.screen_before_hash = Hash(screen_bgra, bytes);
	runtime.screen_padding_hash = PaddingHash(screen_bgra, width, height, pitch);
	runtime.fixture.host_view_identity = runtime.metadata.host_view_identity;
	runtime.fixture.generation = runtime.metadata.generation;
	runtime.fixture.host_window_count = runtime.metadata.host_window_count;
	runtime.fixture.window_count = window_count;
	runtime.fixture.help_window_count = help_window_count;
	runtime.fixture.help_rect = help_rect;
	runtime.fixture.viewport_rect = viewport_rect;
	runtime.width = width;
	runtime.height = height;
	runtime.pitch = pitch;
	runtime.active = true;
	runtime.ready = false;
	return true;
}

bool SetWorld3DGuiMatteFixtureCursorRect(World3DGuiCaptureRect cursor_rect)
{
	Runtime &runtime = GetRuntime();
	if (!runtime.active || !ValidRect(cursor_rect, runtime.width, runtime.height) || cursor_rect.right - cursor_rect.left != 16 || cursor_rect.bottom - cursor_rect.top != 16) return false;
	runtime.fixture.cursor_rect = cursor_rect;
	return true;
}

bool EndWorld3DGuiMatteFixture(uint8_t *screen_bgra)
{
	Runtime &runtime = GetRuntime();
	if (!runtime.active || screen_bgra == nullptr) return false;
	runtime.active = false;
	const auto result = EndWorld3DGuiMatteObserver();
	if (!result.valid) {
		Debug(Facility::Driver, Severity::Critical, "W02-011 matte-v1 observer rejected the production draw: mirrored={} rejected={}", result.mirrored_operations, result.rejected_operations);
		return false;
	}
	const World3DGuiFrameCaptureInput input{runtime.black.data(), runtime.width, runtime.height, runtime.pitch, 4, runtime.metadata.logical_width, runtime.metadata.logical_height, runtime.metadata.drawable_width, runtime.metadata.drawable_height, runtime.metadata.generation, {0, 0, static_cast<int>(runtime.width), static_cast<int>(runtime.height)}, true};
	if (!CaptureWorld3DGuiFrame(input, runtime.fixture.black)) return false;
	World3DGuiFrameCaptureInput white_input = input;
	white_input.bgra = runtime.white.data();
	if (!CaptureWorld3DGuiFrame(white_input, runtime.fixture.white) || !ReconstructWorld3DGuiAlphaOverlay(runtime.fixture.black, runtime.fixture.white, runtime.fixture.overlay)) return false;
	runtime.fixture.screen_after_hash = Hash(screen_bgra, static_cast<size_t>(runtime.pitch) * runtime.height * 4u);
	runtime.fixture.mirrored_operations = result.mirrored_operations;
	runtime.fixture.rejected_operations = result.rejected_operations;
	runtime.fixture.screen_padding_unchanged = PaddingHash(screen_bgra, runtime.width, runtime.height, runtime.pitch) == runtime.screen_padding_hash;
	runtime.fixture.viewport_transparent = TransparentViewport(runtime.fixture);
	bool opaque, partial;
	HelpAlpha(runtime.fixture, opaque, partial);
	runtime.fixture.help_has_opaque = opaque;
	runtime.fixture.help_has_partial = partial;
	CursorOverlay(runtime.fixture, runtime.fixture.cursor_has_partial, runtime.fixture.cursor_composites_without_halo);
	runtime.fixture.artifact_valid = true;
	runtime.ready = ValidateWorld3DGuiMatteFixture(runtime.fixture);
	if (!runtime.ready) {
		Debug(Facility::Driver, Severity::Critical, "W02-011 matte-v1 fixture validation failed: mirrored={} rejected={} padding={} viewport={} help_opaque={} help_partial={} cursor_partial={} cursor_halo={} residual={}", runtime.fixture.mirrored_operations, runtime.fixture.rejected_operations, runtime.fixture.screen_padding_unchanged, runtime.fixture.viewport_transparent, runtime.fixture.help_has_opaque, runtime.fixture.help_has_partial, runtime.fixture.cursor_has_partial, runtime.fixture.cursor_composites_without_halo, runtime.fixture.overlay.max_matte_residual);
	}
	return runtime.ready;
}

bool IsWorld3DGuiMatteFixtureActive() { return GetRuntime().active; }
bool IsWorld3DGuiMatteFixtureReady() { return GetRuntime().ready; }
const World3DGuiMatteFixture &GetWorld3DGuiMatteFixture() { return GetRuntime().fixture; }

bool ValidateWorld3DGuiMatteFixture(const World3DGuiMatteFixture &fixture)
{
	World3DGuiAlphaOverlay reconstructed;
	bool opaque, partial;
	bool cursor_partial, cursor_without_halo;
	return fixture.artifact_valid && WithinArtifactBudget(fixture) && fixture.screen_before_hash != 0 && fixture.screen_after_hash != 0 && fixture.host_view_identity != 0 && fixture.generation != 0 && fixture.host_window_count == 1 && fixture.help_window_count == 1 && fixture.mirrored_operations != 0 && fixture.rejected_operations == 0 && fixture.screen_padding_unchanged && ValidateWorld3DGuiFrameCapture(fixture.black) && ValidateWorld3DGuiFrameCapture(fixture.white) && ReconstructWorld3DGuiAlphaOverlay(fixture.black, fixture.white, reconstructed) && reconstructed.width == fixture.overlay.width && reconstructed.height == fixture.overlay.height && reconstructed.pitch == fixture.overlay.pitch && reconstructed.dirty.left == fixture.overlay.dirty.left && reconstructed.dirty.top == fixture.overlay.dirty.top && reconstructed.dirty.right == fixture.overlay.dirty.right && reconstructed.dirty.bottom == fixture.overlay.dirty.bottom && reconstructed.generation == fixture.overlay.generation && reconstructed.black_bgra == fixture.overlay.black_bgra && reconstructed.white_bgra == fixture.overlay.white_bgra && reconstructed.premultiplied_rgba == fixture.overlay.premultiplied_rgba && reconstructed.alpha_histogram == fixture.overlay.alpha_histogram && reconstructed.max_matte_residual == fixture.overlay.max_matte_residual && HasPartialAlpha(fixture.overlay) && TransparentViewport(fixture) && HelpAlpha(fixture, opaque, partial) && CursorOverlay(fixture, cursor_partial, cursor_without_halo) && fixture.viewport_transparent && fixture.help_has_opaque == opaque && fixture.help_has_partial == partial && fixture.cursor_has_partial == cursor_partial && fixture.cursor_composites_without_halo == cursor_without_halo;
}

bool WriteWorld3DGuiMatteFixture(const std::string &path, const World3DGuiMatteFixture &fixture)
{
	if (path.empty() || !std::filesystem::path(path).is_absolute() || !ValidateWorld3DGuiMatteFixture(fixture)) return false;
	std::ofstream stream(path, std::ios::binary | std::ios::trunc);
	if (!stream.is_open() || !stream.write(MAGIC, sizeof(MAGIC)) || !Write(stream, VERSION) || !Write(stream, fixture.screen_before_hash) || !Write(stream, fixture.screen_after_hash) || !Write(stream, fixture.host_view_identity) || !Write(stream, fixture.generation) || !Write(stream, fixture.host_window_count) || !Write(stream, fixture.window_count) || !Write(stream, fixture.help_window_count)) return false;
	for (int value : {fixture.help_rect.left, fixture.help_rect.top, fixture.help_rect.right, fixture.help_rect.bottom, fixture.viewport_rect.left, fixture.viewport_rect.top, fixture.viewport_rect.right, fixture.viewport_rect.bottom, fixture.cursor_rect.left, fixture.cursor_rect.top, fixture.cursor_rect.right, fixture.cursor_rect.bottom}) if (!Write(stream, value)) return false;
	for (bool value : {fixture.screen_padding_unchanged, fixture.viewport_transparent, fixture.help_has_opaque, fixture.help_has_partial, fixture.cursor_has_partial, fixture.cursor_composites_without_halo, fixture.artifact_valid}) if (!Write(stream, static_cast<uint8_t>(value))) return false;
	return Write(stream, fixture.mirrored_operations) && Write(stream, fixture.rejected_operations) && WriteCapture(stream, fixture.black) && WriteCapture(stream, fixture.white) && WriteOverlay(stream, fixture.overlay) && stream.good();
}

bool ReadWorld3DGuiMatteFixture(const std::string &path, World3DGuiMatteFixture &fixture)
{
	std::ifstream stream(path, std::ios::binary);
	char magic[sizeof(MAGIC)];
	uint32_t version;
	World3DGuiMatteFixture result{};
	uint8_t flags[7];
	std::error_code error;
	if (!stream.is_open() || std::filesystem::file_size(path, error) > MAX_BYTES + 4096u || error || !stream.read(magic, sizeof(magic)) || std::memcmp(magic, MAGIC, sizeof(MAGIC)) != 0 || !Read(stream, version) || version != VERSION || !Read(stream, result.screen_before_hash) || !Read(stream, result.screen_after_hash) || !Read(stream, result.host_view_identity) || !Read(stream, result.generation) || !Read(stream, result.host_window_count) || !Read(stream, result.window_count) || !Read(stream, result.help_window_count)) return false;
	for (int *value : {&result.help_rect.left, &result.help_rect.top, &result.help_rect.right, &result.help_rect.bottom, &result.viewport_rect.left, &result.viewport_rect.top, &result.viewport_rect.right, &result.viewport_rect.bottom, &result.cursor_rect.left, &result.cursor_rect.top, &result.cursor_rect.right, &result.cursor_rect.bottom}) if (!Read(stream, *value)) return false;
	for (uint8_t &value : flags) if (!Read(stream, value) || value > 1) return false;
	size_t total_bytes = 0;
	if (!Read(stream, result.mirrored_operations) || !Read(stream, result.rejected_operations) || !ReadCapture(stream, result.black, total_bytes) || !ReadCapture(stream, result.white, total_bytes) || !ReadOverlay(stream, result.overlay, total_bytes) || stream.peek() != EOF) return false;
	result.screen_padding_unchanged = flags[0] != 0;
	result.viewport_transparent = flags[1] != 0;
	result.help_has_opaque = flags[2] != 0;
	result.help_has_partial = flags[3] != 0;
	result.cursor_has_partial = flags[4] != 0;
	result.cursor_composites_without_halo = flags[5] != 0;
	result.artifact_valid = flags[6] != 0;
	if (!ValidateWorld3DGuiMatteFixture(result)) return false;
	fixture = std::move(result);
	return true;
}
