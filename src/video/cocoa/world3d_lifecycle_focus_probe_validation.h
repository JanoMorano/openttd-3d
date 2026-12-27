/* Pure admission and event-order checks for the dormant production observer. */
#ifndef WORLD3D_LIFECYCLE_FOCUS_PROBE_VALIDATION_H
#define WORLD3D_LIFECYCLE_FOCUS_PROBE_VALIDATION_H

#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

enum class World3DLifecycleFocusPhase : uint8_t { Disabled, Resize, Fullscreen, Minimize, Focus };

struct World3DLifecycleFocusAdmission {
	bool exact_gate = false, exact_phase = false, exact_cycles = false, bounded_timeout = false;
	bool packaged = false, output_descendant = false, exit_on_complete = false;
};

inline bool IsWorld3DLifecycleFocusAdmissionValid(const World3DLifecycleFocusAdmission &value)
{
	return value.exact_gate && value.exact_phase && value.exact_cycles && value.bounded_timeout && value.packaged && value.output_descendant && value.exit_on_complete;
}

/** LaunchServices cannot know an app PID before it starts. Bind only this token
 * to the actual process; numeric PID values are deliberately not admitted. */
inline bool ResolveWorld3DLifecycleFocusPid(std::string_view token, uint64_t process_pid, uint64_t &bound_pid)
{
	if (token != "self" || process_pid == 0) return false;
	bound_pid = process_pid;
	return true;
}

inline bool IsWorld3DLifecycleFocusAdmissionKeyDownValid(bool ctrl_f3, bool was_active, bool active, uint64_t observed_pid, uint64_t expected_pid, uint64_t observed_window, uint64_t expected_start_time_ns, std::string_view nonce, std::string_view run_id)
{
	return ctrl_f3 && !was_active && active && observed_pid == expected_pid && observed_window != 0 &&
		expected_start_time_ns != 0 && nonce.size() >= 16 && run_id.size() >= 16;
}

/** Keep an app failure diagnostically useful without allowing an unbounded or
 * control-character-bearing value into the durable JSONL evidence. */
inline constexpr size_t kWorld3DLifecycleFocusMaximumFailureReasonBytes = 1536;

inline std::string SanitizeWorld3DLifecycleFocusFailureReason(std::string_view value)
{
	std::string result;
	result.reserve(value.size() < kWorld3DLifecycleFocusMaximumFailureReasonBytes ? value.size() : kWorld3DLifecycleFocusMaximumFailureReasonBytes);
	for (unsigned char character : value) {
		if (result.size() == kWorld3DLifecycleFocusMaximumFailureReasonBytes) break;
		result += (character < 0x20 || character == 0x7f) ? '?' : static_cast<char>(character);
	}
	return result.empty() ? "unspecified" : result;
}

/** Pure facts supplied by Cocoa before the first renderer presentation. */
inline bool IsWorld3DRendererHostPresentationReady(bool main_thread, bool host_attached, bool hidden_or_has_hidden_ancestor)
{
	return main_thread && host_attached && !hidden_or_has_hidden_ancestor;
}

/** The renderer host is a subview of the Cocoa wrapper view and must cover it
 * exactly. A host built in the wrong coordinate space keeps its size but sits
 * outside the window, so the Classic backing store stays on screen while the
 * renderer reports successful presentations. */
inline bool DoesWorld3DRendererHostCoverView(double host_x, double host_y, double host_width, double host_height, double view_width, double view_height)
{
	return host_x == 0.0 && host_y == 0.0 && view_width > 0.0 && view_height > 0.0 && host_width == view_width && host_height == view_height;
}

inline const char *World3DLifecycleFocusUnexpectedRendererFailureCode(bool capture_released)
{
	return capture_released ? "unexpected-renderer-failure" : "unexpected-renderer-failure-capture-release";
}

struct World3DLifecycleFocusW02014ArmRequest {
	uint64_t schema_version = 0, pid = 0, process_start_time_ns = 0, window_number = 0;
	std::string_view task, action, nonce, process_run_id, process_identity;
};

struct World3DLifecycleFocusW02014NativeFailureWitness {
	uint64_t generation = 0, present_sequence = 0, token_digest = 0;
	uint64_t device_registry_id_before = 0, device_registry_id_after = 0;
	uint32_t render_one_frame_entered = 0, next_drawable_call_delta = 0, next_drawable_returned_nil = 0;
	uint32_t device_restored = 0, frame_aborted = 0, complete = 0;
};

inline bool IsWorld3DLifecycleFocusW02014NativeFailureWitnessComplete(const World3DLifecycleFocusW02014NativeFailureWitness &value)
{
	return value.generation != 0 && value.present_sequence != 0 && value.token_digest != 0 &&
		value.device_registry_id_before != 0 && value.device_registry_id_before == value.device_registry_id_after &&
		value.render_one_frame_entered == 1 && value.next_drawable_call_delta == 1 &&
		value.next_drawable_returned_nil == 1 && value.device_restored == 1 && value.frame_aborted == 1 && value.complete == 1;
}

inline bool IsWorld3DLifecycleFocusW02014ArmRequestValid(const World3DLifecycleFocusW02014ArmRequest &value, std::string_view nonce, std::string_view process_run_id, uint64_t pid, uint64_t process_start_time_ns, uint64_t window_number)
{
	return value.schema_version == 2 && value.task == "W02-014" && value.action == "arm-native-metal-next-drawable" &&
		value.nonce == nonce && value.process_run_id == process_run_id && value.pid == pid &&
		value.process_start_time_ns == process_start_time_ns && value.process_identity == std::to_string(pid) + ":" + std::to_string(process_start_time_ns) &&
		value.window_number == window_number;
}

inline bool HasExactWorld3DLifecycleFocusW02014ArmRequestKeys(std::string_view text)
{
	constexpr std::array<std::string_view, 9> expected{"schema_version", "task", "action", "nonce", "process_run_id", "pid", "process_start_time_ns", "process_identity", "window_number"};
	size_t position = 0, count = 0;
	auto space = [&]() { while (position < text.size() && std::isspace(static_cast<unsigned char>(text[position]))) ++position; };
	space();
	if (position == text.size() || text[position++] != '{') return false;
	std::array<bool, expected.size()> seen{};
	for (;;) {
		space();
		if (position >= text.size() || text[position++] != '"') return false;
		const size_t key_start = position, key_end = text.find('"', key_start);
		if (key_end == std::string_view::npos || text.find('\\', key_start) < key_end) return false;
		const std::string_view key{text.data() + key_start, key_end - key_start};
		position = key_end + 1; space();
		if (position >= text.size() || text[position++] != ':') return false;
		space();
		if (position >= text.size()) return false;
		if (text[position] == '"') {
			const size_t value_start = ++position, value_end = text.find('"', value_start);
			if (value_end == std::string_view::npos || text.find('\\', value_start) < value_end) return false;
			position = value_end + 1;
		} else {
			const size_t value_start = position;
			while (position < text.size() && std::isdigit(static_cast<unsigned char>(text[position]))) ++position;
			if (position == value_start) return false;
		}
		bool matched = false;
		for (size_t index = 0; index < expected.size(); ++index) {
			if (key == expected[index]) { if (seen[index]) return false; seen[index] = true; matched = true; break; }
		}
		if (!matched) return false;
		++count; space();
		if (position >= text.size()) return false;
		if (text[position] == '}') { ++position; break; }
		if (text[position++] != ',') return false;
	}
	space();
	return position == text.size() && count == expected.size();
}

/* This is deliberately pure: the production observer feeds it facts but never
 * asks it to manufacture a focus loss or a renderer fault. */
enum class World3DLifecycleFocusRunKind : uint8_t { Recoverable75, RendererFailureOne };
enum class World3DLifecycleFocusStep : uint8_t { Idle, Admitted, ViewportPoint, ArmRequested, Dragged, Locked, Captured, Cause, Released, Failure, MouseUpDispatched, CursorRoundTrip, KeyDispatched, Terminal, Failed };

constexpr uint32_t WORLD3D_LIFECYCLE_FOCUS_PROTOCOL_VERSION = 1;

struct World3DLifecycleFocusWindowCensus {
	uint32_t appkit_product_windows = 0, cg_product_windows = 0;
	uint32_t appkit_ogre_windows = 0, cg_ogre_windows = 0;
	uint64_t appkit_window_number = 0, cg_window_number = 0;
};

inline bool IsWorld3DLifecycleFocusWindowCensusValid(const World3DLifecycleFocusWindowCensus &value)
{
	return value.appkit_product_windows == 1 && value.cg_product_windows == 1 &&
		value.appkit_ogre_windows == 0 && value.cg_ogre_windows == 0 &&
		value.appkit_window_number != 0 && value.appkit_window_number == value.cg_window_number;
}

struct World3DLifecycleFocusRun {
	World3DLifecycleFocusRunKind kind = World3DLifecycleFocusRunKind::Recoverable75;
	World3DLifecycleFocusStep step = World3DLifecycleFocusStep::Idle;
	uint32_t local_cycle = 0, global_cycle = 0;
	bool failed = false, failure_observed = false;
};

inline bool AdvanceWorld3DLifecycleFocusRun(World3DLifecycleFocusRun &run, World3DLifecycleFocusStep next, bool renderer_failure = false)
{
	if (run.failed) return false;
	if (next == World3DLifecycleFocusStep::Terminal) {
		const bool failure_terminal = run.kind == World3DLifecycleFocusRunKind::RendererFailureOne && renderer_failure && run.local_cycle == 1 && run.failure_observed && run.step == World3DLifecycleFocusStep::KeyDispatched;
		const bool recoverable_terminal = run.kind == World3DLifecycleFocusRunKind::Recoverable75 && run.local_cycle == 75 && run.step == World3DLifecycleFocusStep::KeyDispatched;
		if (!failure_terminal && !recoverable_terminal) return false;
		run.step = next; return true;
	}
	if (next == World3DLifecycleFocusStep::Admitted) {
		if (run.step != World3DLifecycleFocusStep::Idle || run.local_cycle != 0) return false;
		run.step = next; return true;
	}
	if (run.step == World3DLifecycleFocusStep::KeyDispatched && next == World3DLifecycleFocusStep::ViewportPoint) {
		if (run.kind != World3DLifecycleFocusRunKind::Recoverable75 || run.local_cycle >= 75) return false;
		run.local_cycle++; run.global_cycle++; run.step = next; return true;
	}
	if (run.step == World3DLifecycleFocusStep::Admitted && next == World3DLifecycleFocusStep::ViewportPoint) {
		run.local_cycle = 1; run.global_cycle++; run.step = next; return true;
	}
	if (next <= run.step) return false;
	if (run.kind == World3DLifecycleFocusRunKind::Recoverable75) {
		/* Recoverable cycles have no owner failure, so explicitly bypass it. */
		if (next == World3DLifecycleFocusStep::Failure) return false;
		if (run.step == World3DLifecycleFocusStep::Released && next == World3DLifecycleFocusStep::MouseUpDispatched) {
			run.step = next;
			return true;
		}
	}
	/* RendererFailureOne must retain Released -> Failure -> MouseUpDispatched. */
	if (static_cast<uint8_t>(next) != static_cast<uint8_t>(run.step) + 1) return false;
	if (next == World3DLifecycleFocusStep::Failure) run.failure_observed = true;
	run.step = next; return true;
}

struct World3DLifecycleFocusFrame {
	uint64_t generation = 0, overlay_generation = 0;
	uint32_t logical_width = 0, logical_height = 0, backing_width = 0, backing_height = 0;
	bool owner_live = false, host_hidden = true, submitted = false, presented = false, one_product_window = false, no_ogre_window = false;
};

inline bool IsWorld3DLifecycleFocusFrameValid(const World3DLifecycleFocusFrame &value)
{
	const bool zero = value.logical_width == 0 || value.logical_height == 0 || value.backing_width == 0 || value.backing_height == 0;
	if (zero) return !value.owner_live && value.host_hidden && !value.submitted && !value.presented;
	return value.owner_live && !value.host_hidden && value.submitted && value.presented && value.overlay_generation == value.generation && value.one_product_window && value.no_ogre_window;
}

inline World3DLifecycleFocusPhase ParseWorld3DLifecycleFocusPhase(std::string_view value)
{
	if (value == "resize") return World3DLifecycleFocusPhase::Resize;
	if (value == "fullscreen") return World3DLifecycleFocusPhase::Fullscreen;
	if (value == "minimize") return World3DLifecycleFocusPhase::Minimize;
	if (value == "focus") return World3DLifecycleFocusPhase::Focus;
	return World3DLifecycleFocusPhase::Disabled;
}

#endif
