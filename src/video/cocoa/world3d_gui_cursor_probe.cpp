/* Platform-neutral W02-011 physical cursor probe contract. */
#include "world3d_gui_cursor_probe.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>

namespace {

constexpr uint32_t CURSOR_FIXTURE_VERSION = 1;
constexpr char CURSOR_FIXTURE_MAGIC[] = "OTTD-W02-011-CURSOR";
constexpr char EVENT_PATH_CLAIM[] = "OpenTTD UpdateWindows -> test-only cursor-v1 preparation -> production DrawMouseCursor -> production DrawSprite/32bpp-simple -> VideoDriver::MakeDirty -> VideoDriver_CocoaQuartz::Paint";
constexpr size_t MAX_CAPTURE_BYTES = 256u * 1024u * 1024u;
constexpr std::array<uint8_t, 4> EXPECTED_GRFID{0x57, 0x32, 0x30, 0x31};
constexpr std::array<uint8_t, 16> EXPECTED_PRODUCTION_DATA_SECTION_MD5{0xbe, 0x1f, 0x88, 0x87, 0x9a, 0x9f, 0x96, 0xea, 0xb9, 0x36, 0x4b, 0xf9, 0xf0, 0x90, 0x73, 0x4d};
constexpr char EXPECTED_FILENAME[] = "w02-011-cursor-alpha.grf";
constexpr std::array<const char *, 16> ALPHA_ROWS{{
	"1000000000000000", "1F20000000000000", "1FF3000000000000", "1FFF300000000000",
	"1FFFF30000000000", "1FFFFF3000000000", "1FFFFFF300000000", "1FFFFFFF30000000",
	"1FFFFFFFF3000000", "100F000000000000", "000F000000000000", "000F000000000000",
	"000F000000000000", "000F000000000000", "0000000000000000", "0000000000000000",
}};

uint64_t HashBytes(const uint8_t *data, size_t size)
{
	uint64_t hash = 1469598103934665603ULL;
	for (size_t i = 0; i < size; ++i) hash = (hash ^ data[i]) * 1099511628211ULL;
	return hash;
}

bool ExpectedPayloadSize(uint32_t width, uint32_t height, uint32_t pitch, uint32_t bytes_per_pixel, size_t &size)
{
	if (width == 0 || height == 0 || pitch < width || bytes_per_pixel != 4 || pitch > std::numeric_limits<size_t>::max() / height / bytes_per_pixel) return false;
	size = static_cast<size_t>(pitch) * height * bytes_per_pixel;
	return size <= MAX_CAPTURE_BYTES;
}

uint64_t HashPadding(const World3DGuiCursorFrame &frame)
{
	uint64_t hash = 1469598103934665603ULL;
	for (uint32_t y = 0; y < frame.height; ++y) {
		const size_t offset = (static_cast<size_t>(y) * frame.pitch + frame.width) * frame.bytes_per_pixel;
		hash = (hash ^ HashBytes(frame.bgra.data() + offset, static_cast<size_t>(frame.pitch - frame.width) * frame.bytes_per_pixel)) * 1099511628211ULL;
	}
	return hash;
}

bool CaptureFrame(const uint8_t *bgra, uint32_t width, uint32_t height, uint32_t pitch, World3DGuiCursorFrame &frame)
{
	size_t size;
	if (bgra == nullptr || !ExpectedPayloadSize(width, height, pitch, 4, size)) return false;
	frame = {width, height, pitch, 4, 0, 0, {}};
	frame.bgra.assign(bgra, bgra + size);
	frame.payload_hash = HashBytes(frame.bgra.data(), frame.bgra.size());
	frame.padding_hash = HashPadding(frame);
	return true;
}

bool ValidFrame(const World3DGuiCursorFrame &frame)
{
	size_t size;
	return ExpectedPayloadSize(frame.width, frame.height, frame.pitch, frame.bytes_per_pixel, size) && frame.bgra.size() == size && frame.payload_hash == HashBytes(frame.bgra.data(), frame.bgra.size()) && frame.padding_hash == HashPadding(frame);
}

uint8_t AlphaAt(uint32_t x, uint32_t y)
{
	switch (ALPHA_ROWS[y][x]) {
		case '0': return 0;
		case '1': return 64;
		case '2': return 128;
		case '3': return 192;
		case 'F': return 255;
		default: return 0;
	}
}

bool IsExactCursorRect(const World3DGuiCursorProbeFixture &fixture)
{
	const auto &rect = fixture.cursor_rect;
	return rect.left >= 0 && rect.top >= 0 && rect.right - rect.left == 16 && rect.bottom - rect.top == 16 && rect.right <= static_cast<int>(fixture.before.width) && rect.bottom <= static_cast<int>(fixture.before.height) && fixture.cursor_hotspot_x == 0 && fixture.cursor_hotspot_y == 0;
}

uint8_t Compose(uint8_t source, uint8_t destination, uint8_t alpha)
{
	if (alpha == 0) return destination;
	if (alpha == 255) return source;
	return static_cast<uint8_t>((static_cast<int>(source - destination) * alpha) / 256 + destination);
}

bool CheckPixels(const World3DGuiCursorProbeFixture &fixture, bool &changed_only_inside, bool &padding_identical, bool &alpha_composited)
{
	changed_only_inside = false;
	padding_identical = true;
	alpha_composited = false;
	if (!ValidFrame(fixture.before) || !ValidFrame(fixture.after) || fixture.before.width != fixture.after.width || fixture.before.height != fixture.after.height || fixture.before.pitch != fixture.after.pitch || fixture.before.bytes_per_pixel != fixture.after.bytes_per_pixel || !IsExactCursorRect(fixture)) return false;
	bool changed = false;
	bool zero = false;
	bool partial = false;
	bool solid = false;
	for (uint32_t y = 0; y < fixture.before.height; ++y) {
		for (uint32_t x = 0; x < fixture.before.width; ++x) {
			const size_t offset = (static_cast<size_t>(y) * fixture.before.pitch + x) * 4u;
			const bool differs = !std::equal(fixture.before.bgra.begin() + offset, fixture.before.bgra.begin() + offset + 4u, fixture.after.bgra.begin() + offset);
			const bool inside = x >= static_cast<uint32_t>(fixture.cursor_rect.left) && x < static_cast<uint32_t>(fixture.cursor_rect.right) && y >= static_cast<uint32_t>(fixture.cursor_rect.top) && y < static_cast<uint32_t>(fixture.cursor_rect.bottom);
			if (differs && !inside) return false;
			changed = changed || differs;
		}
		const size_t padding = (static_cast<size_t>(y) * fixture.before.pitch + fixture.before.width) * 4u;
		if (!std::equal(fixture.before.bgra.begin() + padding, fixture.before.bgra.begin() + padding + static_cast<size_t>(fixture.before.pitch - fixture.before.width) * 4u, fixture.after.bgra.begin() + padding)) padding_identical = false;
	}
	for (uint32_t y = 0; y < 16; ++y) for (uint32_t x = 0; x < 16; ++x) {
		const size_t offset = (static_cast<size_t>(fixture.cursor_rect.top + y) * fixture.before.pitch + fixture.cursor_rect.left + x) * 4u;
		const uint8_t alpha = AlphaAt(x, y);
		const auto &before = fixture.before.bgra;
		const auto &after = fixture.after.bgra;
		if (alpha == 0) {
			zero = true;
			if (!std::equal(before.begin() + offset, before.begin() + offset + 4u, after.begin() + offset)) return false;
		} else {
			const std::array<uint8_t, 4> expected{{Compose(0, before[offset], alpha), Compose(206, before[offset + 1], alpha), Compose(255, before[offset + 2], alpha), 255}};
			if (!std::equal(expected.begin(), expected.end(), after.begin() + offset)) return false;
			partial = partial || (alpha > 0 && alpha < 255);
			solid = solid || alpha == 255;
		}
	}
	changed_only_inside = changed;
	alpha_composited = zero && partial && solid;
	return changed_only_inside && padding_identical && alpha_composited;
}

template <typename T> bool WriteScalar(std::ostream &stream, T value)
{
	for (size_t i = 0; i < sizeof(value); ++i) stream.put(static_cast<char>((static_cast<uint64_t>(value) >> (i * 8u)) & 0xFFu));
	return stream.good();
}

template <typename T> bool ReadScalar(std::istream &stream, T &value)
{
	uint64_t result = 0;
	for (size_t i = 0; i < sizeof(value); ++i) { const int byte = stream.get(); if (byte == EOF) return false; result |= static_cast<uint64_t>(static_cast<uint8_t>(byte)) << (i * 8u); }
	value = static_cast<T>(result);
	return true;
}

bool WriteString(std::ostream &stream, const std::string &value)
{
	return value.size() <= std::numeric_limits<uint32_t>::max() && WriteScalar(stream, static_cast<uint32_t>(value.size())) && (value.empty() || (stream.write(value.data(), value.size()), stream.good()));
}

bool ReadString(std::istream &stream, std::string &value)
{
	uint32_t size;
	if (!ReadScalar(stream, size) || size > (1u << 20)) return false;
	value.resize(size);
	return size == 0 || (stream.read(value.data(), size), stream.good());
}

bool WriteFrame(std::ostream &stream, const World3DGuiCursorFrame &frame)
{
	return WriteScalar(stream, frame.width) && WriteScalar(stream, frame.height) && WriteScalar(stream, frame.pitch) && WriteScalar(stream, frame.bytes_per_pixel) && WriteScalar(stream, frame.payload_hash) && WriteScalar(stream, frame.padding_hash) && frame.bgra.size() <= std::numeric_limits<uint32_t>::max() && WriteScalar(stream, static_cast<uint32_t>(frame.bgra.size())) && (frame.bgra.empty() || (stream.write(reinterpret_cast<const char *>(frame.bgra.data()), frame.bgra.size()), stream.good()));
}

bool ReadFrame(std::istream &stream, World3DGuiCursorFrame &frame)
{
	uint32_t payload_size;
	if (!ReadScalar(stream, frame.width) || !ReadScalar(stream, frame.height) || !ReadScalar(stream, frame.pitch) || !ReadScalar(stream, frame.bytes_per_pixel) || !ReadScalar(stream, frame.payload_hash) || !ReadScalar(stream, frame.padding_hash) || !ReadScalar(stream, payload_size)) return false;
	size_t expected_size;
	if (!ExpectedPayloadSize(frame.width, frame.height, frame.pitch, frame.bytes_per_pixel, expected_size) || expected_size != payload_size) return false;
	frame.bgra.resize(expected_size);
	return expected_size == 0 || (stream.read(reinterpret_cast<char *>(frame.bgra.data()), expected_size), stream.good());
}

bool WriteValidation(std::ostream &stream, const World3DGuiCursorProbeValidation &value)
{
	for (bool item : {value.before_valid, value.after_valid, value.expected_origin, value.before_cursor_hidden, value.after_cursor_visible, value.cursor_rect_exact, value.changed_only_inside_cursor_rect, value.padding_identical, value.source_alpha_composited, value.same_borrowed_adapter}) if (!WriteScalar(stream, static_cast<uint8_t>(item))) return false;
	return true;
}

bool ReadValidation(std::istream &stream, World3DGuiCursorProbeValidation &value)
{
	uint8_t items[10];
	for (uint8_t &item : items) if (!ReadScalar(stream, item) || item > 1) return false;
	value = {items[0] != 0, items[1] != 0, items[2] != 0, items[3] != 0, items[4] != 0, items[5] != 0, items[6] != 0, items[7] != 0, items[8] != 0, items[9] != 0};
	return true;
}

World3DGuiCursorProbeValidation ComputeValidation(const World3DGuiCursorProbeFixture &fixture)
{
	World3DGuiCursorProbeValidation validation{};
	validation.before_valid = ValidFrame(fixture.before);
	validation.after_valid = ValidFrame(fixture.after);
	validation.expected_origin = fixture.origin_filename == EXPECTED_FILENAME && fixture.grfid == EXPECTED_GRFID && fixture.production_data_section_md5 == EXPECTED_PRODUCTION_DATA_SECTION_MD5;
	validation.before_cursor_hidden = !fixture.before_cursor_visible;
	validation.after_cursor_visible = fixture.after_cursor_visible;
	validation.cursor_rect_exact = IsExactCursorRect(fixture);
	CheckPixels(fixture, validation.changed_only_inside_cursor_rect, validation.padding_identical, validation.source_alpha_composited);
	validation.same_borrowed_adapter = fixture.before_adapter_view != 0 && fixture.before_adapter_view == fixture.after_adapter_view && fixture.after_adapter_view == fixture.paint_adapter_view && fixture.before_adapter_generation != 0 && fixture.before_adapter_generation == fixture.after_adapter_generation && fixture.after_adapter_generation == fixture.host_view_generation && fixture.before_host_view_identity != 0 && fixture.before_host_view_identity == fixture.after_host_view_identity && fixture.after_host_view_identity == fixture.host_view_identity && fixture.host_window_count == 1 && fixture.logical_width != 0 && fixture.logical_height != 0 && fixture.drawable_width != 0 && fixture.drawable_height != 0;
	return validation;
}

bool SameValidation(const World3DGuiCursorProbeValidation &left, const World3DGuiCursorProbeValidation &right)
{
	return left.before_valid == right.before_valid && left.after_valid == right.after_valid && left.expected_origin == right.expected_origin && left.before_cursor_hidden == right.before_cursor_hidden && left.after_cursor_visible == right.after_cursor_visible && left.cursor_rect_exact == right.cursor_rect_exact && left.changed_only_inside_cursor_rect == right.changed_only_inside_cursor_rect && left.padding_identical == right.padding_identical && left.source_alpha_composited == right.source_alpha_composited && left.same_borrowed_adapter == right.same_borrowed_adapter;
}

} // namespace

bool IsWorld3DGuiCursorProbeEnabled()
{
	const char *value = std::getenv("OPENTTD_W02_011_CAPTURE_PROBE");
	return value != nullptr && std::strcmp(value, "cursor-v1") == 0;
}

World3DGuiCursorProbe &GetWorld3DGuiCursorProbe()
{
	static World3DGuiCursorProbe probe;
	return probe;
}

bool ValidateWorld3DGuiCursorProbeFixture(const World3DGuiCursorProbeFixture &fixture)
{
	const auto validation = ComputeValidation(fixture);
	return validation.before_valid && validation.after_valid && validation.expected_origin && validation.before_cursor_hidden && validation.after_cursor_visible && validation.cursor_rect_exact && validation.changed_only_inside_cursor_rect && validation.padding_identical && validation.source_alpha_composited && validation.same_borrowed_adapter;
}

bool IsValidWorld3DGuiCursorProbeFixture(const World3DGuiCursorProbeFixture &fixture)
{
	const auto validation = ComputeValidation(fixture);
	return fixture.event_path_claim == EVENT_PATH_CLAIM && ValidateWorld3DGuiCursorProbeFixture(fixture) && SameValidation(fixture.validation, validation) && validation.before_valid && validation.after_valid && validation.expected_origin && validation.before_cursor_hidden && validation.after_cursor_visible && validation.cursor_rect_exact && validation.changed_only_inside_cursor_rect && validation.padding_identical && validation.source_alpha_composited && validation.same_borrowed_adapter;
}

bool World3DGuiCursorProbe::CaptureBefore(const uint8_t *bgra, uint32_t width, uint32_t height, uint32_t pitch, World3DGuiCaptureRect cursor_rect, bool cursor_visible, uint64_t adapter_view, uint64_t adapter_generation, uint64_t host_view_identity, std::string origin_filename, std::array<uint8_t, 4> grfid, std::array<uint8_t, 16> production_data_section_md5)
{
	if (this->state != State::NeedBefore || cursor_visible || adapter_view == 0 || adapter_generation == 0 || host_view_identity == 0 || !CaptureFrame(bgra, width, height, pitch, this->fixture.before)) { this->state = State::Failed; return false; }
	this->fixture.cursor_rect = cursor_rect;
	this->fixture.cursor_hotspot_x = 0;
	this->fixture.cursor_hotspot_y = 0;
	this->fixture.before_cursor_visible = cursor_visible;
	this->fixture.before_adapter_view = adapter_view;
	this->fixture.before_adapter_generation = adapter_generation;
	this->fixture.before_host_view_identity = host_view_identity;
	this->fixture.origin_filename = std::move(origin_filename);
	this->fixture.grfid = grfid;
	this->fixture.production_data_section_md5 = production_data_section_md5;
	this->fixture.event_path_claim = EVENT_PATH_CLAIM;
	if (!IsExactCursorRect(this->fixture) || this->fixture.origin_filename != EXPECTED_FILENAME || grfid != EXPECTED_GRFID || production_data_section_md5 != EXPECTED_PRODUCTION_DATA_SECTION_MD5) { this->state = State::Failed; return false; }
	this->state = State::NeedAfter;
	return true;
}

bool World3DGuiCursorProbe::CaptureAfter(const uint8_t *bgra, uint32_t width, uint32_t height, uint32_t pitch, World3DGuiCaptureRect cursor_rect, bool cursor_visible, uint64_t adapter_view, uint64_t adapter_generation, uint64_t host_view_identity)
{
	if (this->state != State::NeedAfter || !cursor_visible || adapter_view == 0 || adapter_generation == 0 || host_view_identity == 0 || cursor_rect.left != this->fixture.cursor_rect.left || cursor_rect.top != this->fixture.cursor_rect.top || cursor_rect.right != this->fixture.cursor_rect.right || cursor_rect.bottom != this->fixture.cursor_rect.bottom || !CaptureFrame(bgra, width, height, pitch, this->fixture.after)) { this->state = State::Failed; return false; }
	this->fixture.after_cursor_visible = cursor_visible;
	this->fixture.after_adapter_view = adapter_view;
	this->fixture.after_adapter_generation = adapter_generation;
	this->fixture.after_host_view_identity = host_view_identity;
	this->state = State::ReadyToWrite;
	return true;
}

bool World3DGuiCursorProbe::Finalize(uint64_t paint_adapter_view, uint64_t host_view_identity, uint64_t host_view_generation, uint32_t host_window_count, uint32_t logical_width, uint32_t logical_height, uint32_t drawable_width, uint32_t drawable_height)
{
	if (this->state != State::ReadyToWrite) { this->state = State::Failed; return false; }
	this->fixture.paint_adapter_view = paint_adapter_view;
	this->fixture.host_view_identity = host_view_identity;
	this->fixture.host_view_generation = host_view_generation;
	this->fixture.host_window_count = host_window_count;
	this->fixture.logical_width = logical_width;
	this->fixture.logical_height = logical_height;
	this->fixture.drawable_width = drawable_width;
	this->fixture.drawable_height = drawable_height;
	this->fixture.validation = ComputeValidation(this->fixture);
	if (!IsValidWorld3DGuiCursorProbeFixture(this->fixture)) { this->state = State::Failed; return false; }
	this->state = State::Complete;
	return true;
}

bool World3DGuiCursorProbe::IsReadyToWrite() const
{
	return this->state == State::ReadyToWrite || this->state == State::Complete;
}

bool World3DGuiCursorProbe::NeedsCapture() const
{
	return this->state == State::NeedBefore;
}

bool WriteWorld3DGuiCursorProbeFixture(const std::string &path, const World3DGuiCursorProbeFixture &fixture)
{
	if (path.empty() || !std::filesystem::path(path).is_absolute() || std::filesystem::path(path).filename().empty() || !IsValidWorld3DGuiCursorProbeFixture(fixture)) return false;
	std::ofstream stream(path, std::ios::binary | std::ios::trunc);
	if (!stream.is_open()) return false;
	return stream.write(CURSOR_FIXTURE_MAGIC, sizeof(CURSOR_FIXTURE_MAGIC)) && WriteScalar(stream, CURSOR_FIXTURE_VERSION) && WriteString(stream, fixture.event_path_claim) && WriteScalar(stream, fixture.cursor_rect.left) && WriteScalar(stream, fixture.cursor_rect.top) && WriteScalar(stream, fixture.cursor_rect.right) && WriteScalar(stream, fixture.cursor_rect.bottom) && WriteScalar(stream, fixture.cursor_hotspot_x) && WriteScalar(stream, fixture.cursor_hotspot_y) && WriteScalar(stream, static_cast<uint8_t>(fixture.before_cursor_visible)) && WriteScalar(stream, static_cast<uint8_t>(fixture.after_cursor_visible)) && WriteScalar(stream, fixture.before_adapter_view) && WriteScalar(stream, fixture.before_adapter_generation) && WriteScalar(stream, fixture.after_adapter_view) && WriteScalar(stream, fixture.after_adapter_generation) && WriteScalar(stream, fixture.paint_adapter_view) && WriteScalar(stream, fixture.before_host_view_identity) && WriteScalar(stream, fixture.after_host_view_identity) && WriteScalar(stream, fixture.host_view_identity) && WriteScalar(stream, fixture.host_view_generation) && WriteScalar(stream, fixture.host_window_count) && WriteScalar(stream, fixture.logical_width) && WriteScalar(stream, fixture.logical_height) && WriteScalar(stream, fixture.drawable_width) && WriteScalar(stream, fixture.drawable_height) && WriteString(stream, fixture.origin_filename) && (stream.write(reinterpret_cast<const char *>(fixture.grfid.data()), fixture.grfid.size()), stream.good()) && (stream.write(reinterpret_cast<const char *>(fixture.production_data_section_md5.data()), fixture.production_data_section_md5.size()), stream.good()) && WriteValidation(stream, fixture.validation) && WriteFrame(stream, fixture.before) && WriteFrame(stream, fixture.after) && stream.good();
}

bool ReadWorld3DGuiCursorProbeFixture(const std::string &path, World3DGuiCursorProbeFixture &fixture)
{
	std::ifstream stream(path, std::ios::binary);
	char magic[sizeof(CURSOR_FIXTURE_MAGIC)];
	uint32_t version;
	World3DGuiCursorProbeFixture result{};
	uint8_t before_cursor_visible;
	uint8_t after_cursor_visible;
	if (!stream.is_open() || !stream.read(magic, sizeof(magic)) || std::memcmp(magic, CURSOR_FIXTURE_MAGIC, sizeof(magic)) != 0 || !ReadScalar(stream, version) || version != CURSOR_FIXTURE_VERSION || !ReadString(stream, result.event_path_claim) || !ReadScalar(stream, result.cursor_rect.left) || !ReadScalar(stream, result.cursor_rect.top) || !ReadScalar(stream, result.cursor_rect.right) || !ReadScalar(stream, result.cursor_rect.bottom) || !ReadScalar(stream, result.cursor_hotspot_x) || !ReadScalar(stream, result.cursor_hotspot_y) || !ReadScalar(stream, before_cursor_visible) || !ReadScalar(stream, after_cursor_visible) || before_cursor_visible > 1 || after_cursor_visible > 1 || !ReadScalar(stream, result.before_adapter_view) || !ReadScalar(stream, result.before_adapter_generation) || !ReadScalar(stream, result.after_adapter_view) || !ReadScalar(stream, result.after_adapter_generation) || !ReadScalar(stream, result.paint_adapter_view) || !ReadScalar(stream, result.before_host_view_identity) || !ReadScalar(stream, result.after_host_view_identity) || !ReadScalar(stream, result.host_view_identity) || !ReadScalar(stream, result.host_view_generation) || !ReadScalar(stream, result.host_window_count) || !ReadScalar(stream, result.logical_width) || !ReadScalar(stream, result.logical_height) || !ReadScalar(stream, result.drawable_width) || !ReadScalar(stream, result.drawable_height) || !ReadString(stream, result.origin_filename) || !stream.read(reinterpret_cast<char *>(result.grfid.data()), result.grfid.size()) || !stream.read(reinterpret_cast<char *>(result.production_data_section_md5.data()), result.production_data_section_md5.size()) || !ReadValidation(stream, result.validation) || !ReadFrame(stream, result.before) || !ReadFrame(stream, result.after) || stream.peek() != EOF) return false;
	result.before_cursor_visible = before_cursor_visible != 0;
	result.after_cursor_visible = after_cursor_visible != 0;
	if (!IsValidWorld3DGuiCursorProbeFixture(result)) return false;
	fixture = std::move(result);
	return true;
}
