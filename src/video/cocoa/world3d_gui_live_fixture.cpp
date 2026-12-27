/* Platform-neutral W02-011 live GUI-frame fixture contract. */
#include "world3d_gui_live_fixture.h"

#include <fstream>
#include <filesystem>
#include <cstdio>
#include <limits>

namespace {

constexpr uint32_t LIVE_FIXTURE_VERSION = 1;
constexpr char LIVE_FIXTURE_MAGIC[] = "OTTD-W02-011-LIVE";
constexpr char EVENT_PATH_CLAIM[] = "OpenTTD UpdateWindows baseline stabilization -> DrawDirtyBlocks -> CocoaQuartz::Paint baseline -> UpdateWindows baseline refresh DrawDirtyBlocks -> UpdateWindows ShowHelpWindow/Window::SetDirty -> DrawDirtyBlocks -> RedrawScreenRect -> VideoDriver::MakeDirty -> VideoDriver_CocoaQuartz::Paint";
constexpr size_t MAX_CAPTURE_BYTES = 256u * 1024u * 1024u;

bool EqualMetadata(const World3DGuiFrameCapture &before, const World3DGuiFrameCapture &after)
{
	return before.width == after.width && before.height == after.height && before.pitch == after.pitch && before.bytes_per_pixel == after.bytes_per_pixel && before.logical_width == after.logical_width && before.logical_height == after.logical_height && before.drawable_width == after.drawable_width && before.drawable_height == after.drawable_height && before.view_generation == after.view_generation;
}

void CheckPixelChanges(const World3DGuiFrameCapture &before, const World3DGuiFrameCapture &after, bool &changed_inside, bool &unchanged_outside, bool &padding_identical)
{
	changed_inside = false;
	unchanged_outside = true;
	padding_identical = true;
	if (!EqualMetadata(before, after)) {
		unchanged_outside = false;
		padding_identical = false;
		return;
	}
	for (uint32_t y = 0; y < after.height; ++y) {
		for (uint32_t x = 0; x < after.width; ++x) {
			const size_t offset = (static_cast<size_t>(y) * after.pitch + x) * after.bytes_per_pixel;
			const bool changed = !std::equal(before.bgra.begin() + offset, before.bgra.begin() + offset + after.bytes_per_pixel, after.bgra.begin() + offset);
			const bool inside = x >= static_cast<uint32_t>(after.dirty.left) && x < static_cast<uint32_t>(after.dirty.right) && y >= static_cast<uint32_t>(after.dirty.top) && y < static_cast<uint32_t>(after.dirty.bottom);
			changed_inside = changed_inside || (changed && inside);
			if (changed && !inside) unchanged_outside = false;
		}
		const size_t offset = (static_cast<size_t>(y) * after.pitch + after.width) * after.bytes_per_pixel;
		const size_t padding_size = static_cast<size_t>(after.pitch - after.width) * after.bytes_per_pixel;
		if (!std::equal(before.bgra.begin() + offset, before.bgra.begin() + offset + padding_size, after.bgra.begin() + offset)) padding_identical = false;
	}
}

template <typename T>
bool WriteScalar(std::ostream &stream, T value)
{
	static_assert(std::is_integral_v<T> || std::is_enum_v<T>);
	for (size_t i = 0; i < sizeof(value); ++i) stream.put(static_cast<char>((static_cast<uint64_t>(value) >> (i * 8u)) & 0xFFu));
	return stream.good();
}

template <typename T>
bool ReadScalar(std::istream &stream, T &value)
{
	static_assert(std::is_integral_v<T> || std::is_enum_v<T>);
	uint64_t result = 0;
	for (size_t i = 0; i < sizeof(value); ++i) {
		const int byte = stream.get();
		if (byte == EOF) return false;
		result |= static_cast<uint64_t>(static_cast<uint8_t>(byte)) << (i * 8u);
	}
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

bool WriteCapture(std::ostream &stream, const World3DGuiFrameCapture &capture)
{
	return WriteScalar(stream, capture.width) && WriteScalar(stream, capture.height) && WriteScalar(stream, capture.pitch) && WriteScalar(stream, capture.bytes_per_pixel) && WriteScalar(stream, capture.logical_width) && WriteScalar(stream, capture.logical_height) && WriteScalar(stream, capture.drawable_width) && WriteScalar(stream, capture.drawable_height) && WriteScalar(stream, capture.view_generation) && WriteScalar(stream, capture.dirty.left) && WriteScalar(stream, capture.dirty.top) && WriteScalar(stream, capture.dirty.right) && WriteScalar(stream, capture.dirty.bottom) && WriteScalar(stream, static_cast<uint8_t>(capture.full_frame)) && WriteScalar(stream, capture.payload_hash) && WriteScalar(stream, capture.padding_hash) && capture.bgra.size() <= std::numeric_limits<uint32_t>::max() && WriteScalar(stream, static_cast<uint32_t>(capture.bgra.size())) && (capture.bgra.empty() || (stream.write(reinterpret_cast<const char *>(capture.bgra.data()), capture.bgra.size()), stream.good()));
}

bool HasExpectedCapturePayloadSize(const World3DGuiFrameCapture &capture, uint32_t payload_size)
{
	if (capture.width == 0 || capture.height == 0 || capture.pitch < capture.width || capture.bytes_per_pixel != 4 || capture.logical_width == 0 || capture.logical_height == 0 || capture.drawable_width == 0 || capture.drawable_height == 0 || capture.view_generation == 0 || capture.dirty.left < 0 || capture.dirty.top < 0 || capture.dirty.left >= capture.dirty.right || capture.dirty.top >= capture.dirty.bottom || capture.dirty.right > static_cast<int>(capture.width) || capture.dirty.bottom > static_cast<int>(capture.height) || capture.full_frame != (capture.dirty.left == 0 && capture.dirty.top == 0 && capture.dirty.right == static_cast<int>(capture.width) && capture.dirty.bottom == static_cast<int>(capture.height))) return false;
	if (capture.pitch > std::numeric_limits<size_t>::max() / capture.height / capture.bytes_per_pixel) return false;
	const size_t expected_size = static_cast<size_t>(capture.pitch) * capture.height * capture.bytes_per_pixel;
	return expected_size <= MAX_CAPTURE_BYTES && expected_size == payload_size;
}

bool ReadCapture(std::istream &stream, World3DGuiFrameCapture &capture)
{
	uint8_t full_frame;
	uint32_t payload_size;
	if (!ReadScalar(stream, capture.width) || !ReadScalar(stream, capture.height) || !ReadScalar(stream, capture.pitch) || !ReadScalar(stream, capture.bytes_per_pixel) || !ReadScalar(stream, capture.logical_width) || !ReadScalar(stream, capture.logical_height) || !ReadScalar(stream, capture.drawable_width) || !ReadScalar(stream, capture.drawable_height) || !ReadScalar(stream, capture.view_generation) || !ReadScalar(stream, capture.dirty.left) || !ReadScalar(stream, capture.dirty.top) || !ReadScalar(stream, capture.dirty.right) || !ReadScalar(stream, capture.dirty.bottom) || !ReadScalar(stream, full_frame) || !ReadScalar(stream, capture.payload_hash) || !ReadScalar(stream, capture.padding_hash) || !ReadScalar(stream, payload_size)) return false;
	if (full_frame > 1) return false;
	capture.full_frame = full_frame != 0;
	if (!HasExpectedCapturePayloadSize(capture, payload_size)) return false;
	capture.bgra.resize(static_cast<size_t>(payload_size));
	return payload_size == 0 || (stream.read(reinterpret_cast<char *>(capture.bgra.data()), payload_size), stream.good());
}

bool WriteValidation(std::ostream &stream, const World3DGuiLiveFixtureValidation &validation)
{
	return WriteScalar(stream, static_cast<uint8_t>(validation.baseline_valid)) && WriteScalar(stream, static_cast<uint8_t>(validation.baseline_full_frame)) && WriteScalar(stream, static_cast<uint8_t>(validation.update_valid)) && WriteScalar(stream, static_cast<uint8_t>(validation.update_partial_frame)) && WriteScalar(stream, static_cast<uint8_t>(validation.metadata_equal)) && WriteScalar(stream, static_cast<uint8_t>(validation.host_view_stable)) && WriteScalar(stream, static_cast<uint8_t>(validation.window_count_grew)) && WriteScalar(stream, static_cast<uint8_t>(validation.changed_inside_dirty)) && WriteScalar(stream, static_cast<uint8_t>(validation.unchanged_outside_dirty)) && WriteScalar(stream, static_cast<uint8_t>(validation.padding_identical)) && WriteScalar(stream, static_cast<uint8_t>(validation.dirty_transition_valid));
}

bool ReadValidation(std::istream &stream, World3DGuiLiveFixtureValidation &validation)
{
	uint8_t values[11];
	for (uint8_t &value : values) if (!ReadScalar(stream, value) || value > 1) return false;
	validation = {values[0] != 0, values[1] != 0, values[2] != 0, values[3] != 0, values[4] != 0, values[5] != 0, values[6] != 0, values[7] != 0, values[8] != 0, values[9] != 0, values[10] != 0};
	return true;
}

bool SameValidation(const World3DGuiLiveFixtureValidation &left, const World3DGuiLiveFixtureValidation &right)
{
	return left.baseline_valid == right.baseline_valid && left.baseline_full_frame == right.baseline_full_frame && left.update_valid == right.update_valid && left.update_partial_frame == right.update_partial_frame && left.metadata_equal == right.metadata_equal && left.host_view_stable == right.host_view_stable && left.window_count_grew == right.window_count_grew && left.changed_inside_dirty == right.changed_inside_dirty && left.unchanged_outside_dirty == right.unchanged_outside_dirty && left.padding_identical == right.padding_identical && left.dirty_transition_valid == right.dirty_transition_valid;
}

} // namespace

World3DGuiLiveFixtureValidation ValidateWorld3DGuiLiveFixture(const World3DGuiLiveFixture &fixture)
{
	World3DGuiLiveFixtureValidation validation{};
	validation.baseline_valid = ValidateWorld3DGuiFrameCapture(fixture.baseline);
	validation.baseline_full_frame = fixture.baseline.full_frame;
	validation.update_valid = ValidateWorld3DGuiFrameCapture(fixture.update);
	validation.update_partial_frame = !fixture.update.full_frame;
	validation.metadata_equal = EqualMetadata(fixture.baseline, fixture.update);
	validation.host_view_stable = fixture.host_view_identity != 0 && fixture.host_view_identity == fixture.update_host_view_identity;
	validation.window_count_grew = fixture.post_update_gui_window_count == fixture.pre_update_gui_window_count + 1 && fixture.baseline_host_window_count == 1 && fixture.update_host_window_count == 1;
	CheckPixelChanges(fixture.baseline, fixture.update, validation.changed_inside_dirty, validation.unchanged_outside_dirty, validation.padding_identical);
	validation.dirty_transition_valid = ValidateWorld3DGuiDirtyTransition(fixture.baseline, fixture.update);
	return validation;
}

bool IsValidWorld3DGuiLiveFixture(const World3DGuiLiveFixture &fixture)
{
	const auto validation = ValidateWorld3DGuiLiveFixture(fixture);
	return fixture.event_path_claim == EVENT_PATH_CLAIM && SameValidation(fixture.validation, validation) && validation.baseline_valid && validation.baseline_full_frame && validation.update_valid && validation.update_partial_frame && validation.metadata_equal && validation.host_view_stable && validation.window_count_grew && validation.changed_inside_dirty && validation.unchanged_outside_dirty && validation.padding_identical && validation.dirty_transition_valid;
}

bool IsWorld3DGuiLiveFixtureProbeEnabled()
{
	const char *value = std::getenv("OPENTTD_W02_011_CAPTURE_PROBE");
	return value != nullptr && std::strcmp(value, "live-v1") == 0;
}

World3DGuiLiveFixtureProbe &GetWorld3DGuiLiveFixtureProbe()
{
	static World3DGuiLiveFixtureProbe probe;
	return probe;
}

[[noreturn]] void FailWorld3DGuiCaptureProbe(std::string_view diagnostic)
{
	std::fputs("W02-011 probe failure: ", stderr);
	std::fwrite(diagnostic.data(), 1, diagnostic.size(), stderr);
	std::fputc('\n', stderr);
	std::fflush(stderr);
	std::_Exit(EXIT_FAILURE);
}

bool World3DGuiLiveFixtureProbe::CaptureBaseline(const World3DGuiFrameCapture &baseline, uint64_t host_view_identity, uint32_t host_window_count)
{
	const bool refresh_after_quiescence = this->state == World3DGuiLiveFixtureState::BaselineQuiescing;
	if ((this->state != World3DGuiLiveFixtureState::BaselineReady && !refresh_after_quiescence) || !ValidateWorld3DGuiFrameCapture(baseline) || (!refresh_after_quiescence && !baseline.full_frame) || host_view_identity == 0 || host_window_count != 1) {
		this->state = World3DGuiLiveFixtureState::Failed;
		return false;
	}
	World3DGuiFrameCapture full_snapshot;
	const World3DGuiFrameCaptureInput full_input{
		baseline.bgra.data(), baseline.width, baseline.height, baseline.pitch, baseline.bytes_per_pixel,
		baseline.logical_width, baseline.logical_height, baseline.drawable_width, baseline.drawable_height, baseline.view_generation,
		{0, 0, static_cast<int>(baseline.width), static_cast<int>(baseline.height)}, true,
	};
	if (!CaptureWorld3DGuiFrame(full_input, full_snapshot)) {
		this->state = World3DGuiLiveFixtureState::Failed;
		return false;
	}
	this->fixture.baseline = std::move(full_snapshot);
	this->fixture.host_view_identity = host_view_identity;
	this->fixture.baseline_host_window_count = host_window_count;
	this->fixture.event_path_claim = EVENT_PATH_CLAIM;
	this->state = refresh_after_quiescence ? World3DGuiLiveFixtureState::BaselineReadyForUpdate : World3DGuiLiveFixtureState::BaselineCaptured;
	return true;
}

bool World3DGuiLiveFixtureProbe::BeginBaselineQuiescence()
{
	if (this->state != World3DGuiLiveFixtureState::BaselineCaptured) {
		this->state = World3DGuiLiveFixtureState::Failed;
		return false;
	}
	this->state = World3DGuiLiveFixtureState::BaselineQuiescing;
	return true;
}

bool World3DGuiLiveFixtureProbe::BeginBaselineStabilization()
{
	if (this->state != World3DGuiLiveFixtureState::NeedBaseline) {
		this->state = World3DGuiLiveFixtureState::Failed;
		return false;
	}
	this->phase_tick_count = 0;
	this->state = World3DGuiLiveFixtureState::BaselineStabilizing;
	return true;
}

bool World3DGuiLiveFixtureProbe::ArmBaselineCapture()
{
	if (this->state != World3DGuiLiveFixtureState::BaselineStabilizing) {
		this->state = World3DGuiLiveFixtureState::Failed;
		return false;
	}
	this->state = World3DGuiLiveFixtureState::BaselineReady;
	return true;
}

bool World3DGuiLiveFixtureProbe::ArmGuiUpdate(uint32_t pre_update_gui_window_count, uint32_t post_update_gui_window_count)
{
	if ((this->state != World3DGuiLiveFixtureState::BaselineQuiescing && this->state != World3DGuiLiveFixtureState::BaselineReadyForUpdate) || post_update_gui_window_count != pre_update_gui_window_count + 1) {
		this->state = World3DGuiLiveFixtureState::Failed;
		return false;
	}
	this->fixture.pre_update_gui_window_count = pre_update_gui_window_count;
	this->fixture.post_update_gui_window_count = post_update_gui_window_count;
	this->state = World3DGuiLiveFixtureState::NeedUpdate;
	return true;
}

bool World3DGuiLiveFixtureProbe::CaptureUpdate(const World3DGuiFrameCapture &update, uint64_t host_view_identity, uint32_t host_window_count)
{
	if (this->state != World3DGuiLiveFixtureState::NeedUpdate) {
		this->state = World3DGuiLiveFixtureState::Failed;
		return false;
	}
	this->fixture.update = update;
	this->fixture.update_host_view_identity = host_view_identity;
	this->fixture.update_host_window_count = host_window_count;
	this->fixture.validation = ValidateWorld3DGuiLiveFixture(this->fixture);
	if (!IsValidWorld3DGuiLiveFixture(this->fixture)) {
		this->state = World3DGuiLiveFixtureState::Failed;
		return false;
	}
	this->state = World3DGuiLiveFixtureState::Complete;
	return true;
}

void World3DGuiLiveFixtureProbe::Tick()
{
	if (this->state == World3DGuiLiveFixtureState::BaselineStabilizing || this->state == World3DGuiLiveFixtureState::BaselineReady || this->state == World3DGuiLiveFixtureState::BaselineCaptured || this->state == World3DGuiLiveFixtureState::BaselineQuiescing || this->state == World3DGuiLiveFixtureState::BaselineReadyForUpdate || this->state == World3DGuiLiveFixtureState::NeedUpdate) ++this->phase_tick_count;
}

bool World3DGuiLiveFixtureProbe::HasTimedOut(uint32_t max_ticks) const
{
	return max_ticks > 0 && (this->state == World3DGuiLiveFixtureState::BaselineStabilizing || this->state == World3DGuiLiveFixtureState::BaselineReady || this->state == World3DGuiLiveFixtureState::BaselineCaptured || this->state == World3DGuiLiveFixtureState::BaselineQuiescing || this->state == World3DGuiLiveFixtureState::BaselineReadyForUpdate || this->state == World3DGuiLiveFixtureState::NeedUpdate) && this->phase_tick_count >= max_ticks;
}

bool WriteWorld3DGuiLiveFixture(const std::string &path, const World3DGuiLiveFixture &fixture)
{
	if (path.empty() || !std::filesystem::path(path).is_absolute() || std::filesystem::path(path).filename().empty() || !IsValidWorld3DGuiLiveFixture(fixture)) return false;
	std::ofstream stream(path, std::ios::binary | std::ios::trunc);
	if (!stream.is_open()) return false;
	return stream.write(LIVE_FIXTURE_MAGIC, sizeof(LIVE_FIXTURE_MAGIC)) && WriteScalar(stream, LIVE_FIXTURE_VERSION) && WriteScalar(stream, fixture.host_view_identity) && WriteScalar(stream, fixture.update_host_view_identity) && WriteScalar(stream, fixture.pre_update_gui_window_count) && WriteScalar(stream, fixture.post_update_gui_window_count) && WriteScalar(stream, fixture.baseline_host_window_count) && WriteScalar(stream, fixture.update_host_window_count) && WriteString(stream, fixture.event_path_claim) && WriteValidation(stream, fixture.validation) && WriteCapture(stream, fixture.baseline) && WriteCapture(stream, fixture.update) && stream.good();
}

bool ReadWorld3DGuiLiveFixture(const std::string &path, World3DGuiLiveFixture &fixture)
{
	std::ifstream stream(path, std::ios::binary);
	char magic[sizeof(LIVE_FIXTURE_MAGIC)];
	uint32_t version;
	World3DGuiLiveFixture result{};
	if (!stream.is_open() || !stream.read(magic, sizeof(magic)) || std::memcmp(magic, LIVE_FIXTURE_MAGIC, sizeof(magic)) != 0 || !ReadScalar(stream, version) || version != LIVE_FIXTURE_VERSION || !ReadScalar(stream, result.host_view_identity) || !ReadScalar(stream, result.update_host_view_identity) || !ReadScalar(stream, result.pre_update_gui_window_count) || !ReadScalar(stream, result.post_update_gui_window_count) || !ReadScalar(stream, result.baseline_host_window_count) || !ReadScalar(stream, result.update_host_window_count) || !ReadString(stream, result.event_path_claim) || !ReadValidation(stream, result.validation) || !ReadCapture(stream, result.baseline) || !ReadCapture(stream, result.update) || stream.peek() != EOF || !IsValidWorld3DGuiLiveFixture(result)) return false;
	fixture = std::move(result);
	return true;
}
