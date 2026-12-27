#include "world3d_lifecycle_focus_probe.h"
#include "../../gfx_type.h"
#include "../../openttd.h"

#import <Cocoa/Cocoa.h>

#include <chrono>
#include <bit>
#include <charconv>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fcntl.h>
#include <libproc.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace {
constexpr const char *kSourceRoot = "/Volumes/PROJECTS_FILES/SOURCE_CODE";
constexpr size_t kMaxProtocolBytes = 1024 * 1024;
enum class ProbeState : uint8_t { Dormant, AwaitRequest, AwaitDrag, AwaitRelease, AwaitKey, Failed };
struct ProbeData {
	ProbeState state = ProbeState::Dormant;
	World3DLifecycleFocusRun run{};
	World3DLifecycleFocusPhase phase = World3DLifecycleFocusPhase::Disabled;
	std::filesystem::path output;
	uint32_t cycles = 0, sequence = 0, global_offset = 0;
	uint64_t pid = 0, window_number = 0, event_sequence = 0, process_start_time_ns = 0;
	std::string nonce, cause, run_id, mode;
	bool drag_seen = false, release_seen = false, focus_admission_keydown_pending = false, focus_ready_published = false;
	std::chrono::steady_clock::time_point deadline{};
};
ProbeData &Data() { static ProbeData data; return data; }

bool ExactEnvironment(const char *name, const char *expected)
{
	const char *value = std::getenv(name);
	return value != nullptr && std::strcmp(value, expected) == 0;
}

bool Descendant(const std::filesystem::path &path)
{
	std::error_code ec;
	const auto root = std::filesystem::weakly_canonical(kSourceRoot, ec);
	if (ec) return false;
	const auto value = std::filesystem::weakly_canonical(path.parent_path(), ec) / path.filename();
	if (ec) return false;
	const auto r = root.string(), v = value.string();
	return v.size() > r.size() && v.compare(0, r.size(), r) == 0 && v[r.size()] == '/';
}

bool SafeAncestors(const std::filesystem::path &path)
{
	std::error_code ec;
	const auto root = std::filesystem::weakly_canonical(kSourceRoot, ec);
	if (ec) return false;
	for (auto value = path; value != root && value.has_parent_path(); value = value.parent_path()) {
		auto status = std::filesystem::symlink_status(value, ec);
		if (ec || std::filesystem::is_symlink(status)) return false;
	}
	return true;
}

bool SyncDirectory(const std::filesystem::path &path)
{
	const int fd = open(path.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW);
	if (fd < 0) return false;
	const bool ok = fsync(fd) == 0 && close(fd) == 0;
	return ok;
}

bool Atomic(const std::filesystem::path &path, const std::string &text)
{
	if (text.size() > kMaxProtocolBytes || !Descendant(path) || !SafeAncestors(path.parent_path()) || std::filesystem::is_symlink(path) || std::filesystem::is_symlink(path.parent_path())) return false;
	const auto temporary = path.string() + ".tmp";
	const int fd = open(temporary.c_str(), O_CREAT | O_EXCL | O_WRONLY | O_NOFOLLOW, 0600);
	if (fd < 0) return false;
	const bool written = write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size()) && fsync(fd) == 0;
	const bool closed = close(fd) == 0;
	const bool ok = written && closed && rename(temporary.c_str(), path.c_str()) == 0 && SyncDirectory(path.parent_path());
	if (!ok) unlink(temporary.c_str());
	return ok;
}

bool Read(const std::filesystem::path &path, std::string &text)
{
	if (!Descendant(path) || !SafeAncestors(path.parent_path()) || std::filesystem::is_symlink(path)) return false;
	const int fd = open(path.c_str(), O_RDONLY | O_NOFOLLOW);
	if (fd < 0) return false;
	char buffer[4096]; ssize_t count;
	while ((count = read(fd, buffer, sizeof(buffer))) > 0) {
		if (text.size() + static_cast<size_t>(count) > kMaxProtocolBytes) { close(fd); return false; }
		text.append(buffer, static_cast<size_t>(count));
	}
	close(fd);
	return count == 0;
}

std::string JsonEscape(std::string_view value);
void Fail(const char *reason, const char *detail = nullptr);

bool AppendJournal(const char *event, const char *source, const char *reason = nullptr, uint16_t keycode = 0, const std::string *cursor_before_x = nullptr, const std::string *cursor_before_y = nullptr, const std::string *cursor_probe_x = nullptr, const std::string *cursor_probe_y = nullptr, const std::string *cursor_restored_x = nullptr, const std::string *cursor_restored_y = nullptr, const World3DLifecycleFocusW02014NativeFailureWitness *native_failure = nullptr)
{
	ProbeData &d = Data();
	const auto journal = d.output / "focus-raw.jsonl";
	if (!Descendant(journal) || !SafeAncestors(journal.parent_path())) return false;
	const int fd = open(journal.c_str(), O_CREAT | O_APPEND | O_WRONLY | O_NOFOLLOW, 0600);
	if (fd < 0) return false;
	struct stat status{};
	if (fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) || static_cast<size_t>(status.st_size) >= kMaxProtocolBytes) { close(fd); return false; }
	const uint64_t event_sequence = ++d.event_sequence;
	const auto timestamp = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
	const World3DLifecycleFocusW02014NativeFailureWitness empty_native_failure{};
	const auto &native = native_failure == nullptr ? empty_native_failure : *native_failure;
	const std::string text = "{\"schema_version\":3,\"allowlist_version\":" + std::to_string(WORLD3D_LIFECYCLE_FOCUS_PROTOCOL_VERSION) + ",\"session_nonce\":\"" + JsonEscape(d.nonce) + "\",\"process_run_id\":\"" + JsonEscape(d.run_id) + "\",\"mode\":\"" + JsonEscape(d.mode) + "\",\"pid\":" + std::to_string(d.pid) + ",\"process_start_time_ns\":" + std::to_string(d.process_start_time_ns) + ",\"process_identity\":\"" + std::to_string(d.pid) + ":" + std::to_string(d.process_start_time_ns) + "\",\"window_number\":" + std::to_string(d.window_number) + ",\"event_sequence\":" + std::to_string(event_sequence) + ",\"timestamp_ns\":" + std::to_string(timestamp) + ",\"local_cycle\":" + std::to_string(d.sequence) + ",\"global_cycle\":" + std::to_string(d.global_offset + d.sequence) + ",\"cause\":\"" + JsonEscape(d.cause) + "\",\"event\":\"" + JsonEscape(event) + "\",\"event_source\":\"" + JsonEscape(source) + "\",\"capture_before\":false,\"capture_after\":" + (std::strcmp(event, "captured") == 0 ? "true" : "false") + ",\"cg_lock\":\"" + (std::strcmp(event, "cg-lock-result") == 0 ? "kCGErrorSuccess" : "not-applicable") + "\",\"cg_release\":\"" + (std::strcmp(event, "cg-release-result") == 0 ? "kCGErrorSuccess" : "not-applicable") + "\",\"key_dispatch_token\":" + std::to_string(keycode) + ",\"key_dispatch_result\":\"" + (keycode != 0 ? (reason != nullptr && (std::strcmp(reason, "handled") == 0 || std::strcmp(reason, "unhandled") == 0) ? reason : "observed") : "not-applicable") + "\",\"cursor_before_x\":\"" + JsonEscape(cursor_before_x == nullptr ? "" : *cursor_before_x) + "\",\"cursor_before_y\":\"" + JsonEscape(cursor_before_y == nullptr ? "" : *cursor_before_y) + "\",\"cursor_probe_x\":\"" + JsonEscape(cursor_probe_x == nullptr ? "" : *cursor_probe_x) + "\",\"cursor_probe_y\":\"" + JsonEscape(cursor_probe_y == nullptr ? "" : *cursor_probe_y) + "\",\"cursor_restored_x\":\"" + JsonEscape(cursor_restored_x == nullptr ? "" : *cursor_restored_x) + "\",\"cursor_restored_y\":\"" + JsonEscape(cursor_restored_y == nullptr ? "" : *cursor_restored_y) + "\",\"w02_014_generation\":" + std::to_string(native.generation) + ",\"w02_014_present_sequence\":" + std::to_string(native.present_sequence) + ",\"w02_014_token_digest\":" + std::to_string(native.token_digest) + ",\"w02_014_device_registry_id_before\":" + std::to_string(native.device_registry_id_before) + ",\"w02_014_device_registry_id_after\":" + std::to_string(native.device_registry_id_after) + ",\"w02_014_render_one_frame_entered\":" + std::to_string(native.render_one_frame_entered) + ",\"w02_014_next_drawable_call_delta\":" + std::to_string(native.next_drawable_call_delta) + ",\"w02_014_next_drawable_returned_nil\":" + std::to_string(native.next_drawable_returned_nil) + ",\"w02_014_device_restored\":" + std::to_string(native.device_restored) + ",\"w02_014_frame_aborted\":" + std::to_string(native.frame_aborted) + ",\"w02_014_complete\":" + std::to_string(native.complete) + ",\"reason\":\"" + JsonEscape(reason == nullptr ? "accepted" : reason) + "\"}\n";
	const bool ok = text.size() <= kMaxProtocolBytes && write(fd, text.data(), text.size()) == static_cast<ssize_t>(text.size()) && fsync(fd) == 0 && close(fd) == 0 && SyncDirectory(journal.parent_path());
	return ok;
}

uint64_t ProcessStartTimeNs()
{
	proc_bsdinfo info{};
	if (proc_pidinfo(getpid(), PROC_PIDTBSDINFO, 0, &info, sizeof(info)) != sizeof(info) || info.pbi_start_tvsec <= 0 || info.pbi_start_tvusec < 0) return 0;
	return static_cast<uint64_t>(info.pbi_start_tvsec) * 1000000000ULL + static_cast<uint64_t>(info.pbi_start_tvusec) * 1000ULL;
}

bool Advance(World3DLifecycleFocusStep step, bool renderer_failure = false)
{
	ProbeData &d = Data();
	if (!AdvanceWorld3DLifecycleFocusRun(d.run, step, renderer_failure)) { Fail("state-machine"); return false; }
	return true;
}

World3DLifecycleFocusWindowCensus CensusWindows(uint64_t expected_window)
{
	World3DLifecycleFocusWindowCensus census{};
	Class product_class = NSClassFromString(@"OTTD_CocoaWindow");
	for (NSWindow *window in NSApp.windows) {
		const std::string name = NSStringFromClass(window.class).UTF8String ?: "";
		if (name.find("Ogre") != std::string::npos) ++census.appkit_ogre_windows;
		if (product_class != Nil && [window isKindOfClass:product_class]) {
			++census.appkit_product_windows;
			if (static_cast<uint64_t>(window.windowNumber) == expected_window) census.appkit_window_number = expected_window;
		}
	}
	CFArrayRef values = CGWindowListCopyWindowInfo(kCGWindowListOptionAll | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
	if (values == nullptr) return census;
	for (NSDictionary *entry in (__bridge NSArray *)values) {
		if ([entry[(id)kCGWindowOwnerPID] longLongValue] != getpid()) continue;
		const std::string owner = [entry[(id)kCGWindowOwnerName] UTF8String] ?: "";
		const std::string title = [entry[(id)kCGWindowName] UTF8String] ?: "";
		if (owner.find("Ogre") != std::string::npos || title.find("Ogre") != std::string::npos) ++census.cg_ogre_windows;
		const uint64_t number = static_cast<uint64_t>([entry[(id)kCGWindowNumber] unsignedLongLongValue]);
		if ([entry[(id)kCGWindowLayer] integerValue] == 0) ++census.cg_product_windows;
		if (number == expected_window) census.cg_window_number = expected_window;
	}
	CFRelease(values);
	return census;
}

std::string JsonEscape(std::string_view value)
{
	std::string result;
	for (char c : value) {
		if (c == '"' || c == '\\') result += '\\';
		if (static_cast<unsigned char>(c) < 0x20) return {};
		result += c;
	}
	return result;
}

bool JsonString(const std::string &text, const char *key, std::string &value)
{
	const std::string prefix = std::string("\"") + key + "\":\"";
	const size_t begin = text.find(prefix);
	if (begin == std::string::npos || text.find(prefix, begin + 1) != std::string::npos) return false;
	const size_t start = begin + prefix.size(), end = text.find('"', start);
	if (end == std::string::npos || text.find('\\', start) < end) return false;
	value = text.substr(start, end - start);
	return !value.empty();
}

bool JsonUInt(const std::string &text, const char *key, uint64_t &value)
{
	const std::string prefix = std::string("\"") + key + "\":";
	const size_t begin = text.find(prefix);
	if (begin == std::string::npos || text.find(prefix, begin + 1) != std::string::npos) return false;
	const char *number = text.c_str() + begin + prefix.size(); char *end = nullptr;
	errno = 0; const unsigned long long parsed = std::strtoull(number, &end, 10);
	if (errno != 0 || end == number || (*end != ',' && *end != '}' && !std::isspace(static_cast<unsigned char>(*end)))) return false;
	value = parsed; return true;
}

bool JsonCursorCoordinate(const std::string &text, const char *key, std::string &value)
{
	if (!JsonString(text, key, value) || value.empty() || value.size() > 16) return false;
	uint64_t bits = 0;
	const auto [end, error] = std::from_chars(value.data(), value.data() + value.size(), bits, 16);
	return error == std::errc() && end == value.data() + value.size() && std::isfinite(std::bit_cast<double>(bits));
}

std::string CursorCoordinate(CGFloat value)
{
	char buffer[17]{};
	const auto [end, error] = std::to_chars(buffer, buffer + 16, std::bit_cast<uint64_t>(static_cast<double>(value)), 16);
	return error == std::errc() ? std::string(buffer, end) : std::string();
}

bool IsCurrentCursorCoordinate(const std::string &x, const std::string &y)
{
	CGEventRef event = CGEventCreate(nullptr);
	if (event == nullptr) return false;
	const CGPoint point = CGEventGetLocation(event);
	CFRelease(event);
	return CursorCoordinate(point.x) == x && CursorCoordinate(point.y) == y;
}

const char *ExpectedCause(uint32_t sequence)
{
	ProbeData &d = Data();
	if (d.mode == "renderer-failure") return sequence == 1 ? "renderer-failure" : "";
	static constexpr const char *causes[] = {"focus-loss", "escape", "mode-exit"};
	return causes[(sequence - 1) % 3];
}

bool WriteHook(const char *state, const char *source, const char *reason = nullptr, uint16_t keycode = 0, const World3DLifecycleFocusW02014NativeFailureWitness *native_failure = nullptr)
{
	ProbeData &d = Data();
	if (!AppendJournal(state, source, reason, keycode, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, native_failure)) return false;
	const uint64_t event = ++d.event_sequence;
	const World3DLifecycleFocusW02014NativeFailureWitness empty_native_failure{};
	const auto &native = native_failure == nullptr ? empty_native_failure : *native_failure;
	std::string text = "{\"schema_version\":1,\"phase\":\"focus\",\"state\":\"" + std::string(state) + "\",\"event_sequence\":" + std::to_string(event) + ",\"capture_before\":false,\"capture_after\":" + (std::strcmp(state, "capture-armed") == 0 ? "true" : "false") + ",\"cg_lock\":\"" + (std::strcmp(state, "capture-armed") == 0 ? "kCGErrorSuccess" : "not-applicable") + "\",\"cg_release\":\"" + (std::strcmp(state, "released") == 0 ? "kCGErrorSuccess" : "not-applicable") + "\",\"pid\":" + std::to_string(d.pid) + ",\"window_number\":" + std::to_string(d.window_number) + ",\"seq\":" + std::to_string(d.sequence) + ",\"nonce\":\"" + JsonEscape(d.nonce) + "\",\"cause\":\"" + JsonEscape(d.cause) + "\",\"event_source\":\"" + JsonEscape(source) + "\",\"key_dispatch_token\":" + std::to_string(keycode) + ",\"accepted_reason\":\"" + (reason == nullptr ? "accepted" : JsonEscape(reason)) + "\",\"w02_014_generation\":" + std::to_string(native.generation) + ",\"w02_014_present_sequence\":" + std::to_string(native.present_sequence) + ",\"w02_014_token_digest\":" + std::to_string(native.token_digest) + ",\"w02_014_device_registry_id_before\":" + std::to_string(native.device_registry_id_before) + ",\"w02_014_device_registry_id_after\":" + std::to_string(native.device_registry_id_after) + ",\"w02_014_render_one_frame_entered\":" + std::to_string(native.render_one_frame_entered) + ",\"w02_014_next_drawable_call_delta\":" + std::to_string(native.next_drawable_call_delta) + ",\"w02_014_next_drawable_returned_nil\":" + std::to_string(native.next_drawable_returned_nil) + ",\"w02_014_device_restored\":" + std::to_string(native.device_restored) + ",\"w02_014_frame_aborted\":" + std::to_string(native.frame_aborted) + ",\"w02_014_complete\":" + std::to_string(native.complete) + "}\n";
	return Atomic(d.output / "focus-hook.json", text);
}

void Fail(const char *reason, const char *detail)
{
	ProbeData &d = Data();
	if (d.state == ProbeState::Failed) return;
	d.state = ProbeState::Failed;
	if (!d.output.empty()) {
		AppendJournal("failed", "World3DLifecycleFocusProbe", detail == nullptr ? reason : detail);
		const uint64_t event = ++d.event_sequence;
		Atomic(d.output / "focus-hook.json", "{\"schema_version\":1,\"phase\":\"focus\",\"state\":\"failed\",\"event_sequence\":" + std::to_string(event) + ",\"pid\":" + std::to_string(d.pid) + ",\"window_number\":" + std::to_string(d.window_number) + ",\"seq\":" + std::to_string(d.sequence) + ",\"nonce\":\"" + JsonEscape(d.nonce) + "\",\"error_code\":\"W02-014-" + JsonEscape(reason) + "\"}\n");
	}
}

bool Admit()
{
	ProbeData &d = Data();
	const char *phase = std::getenv("OPENTTD_W02_LIFECYCLE_FOCUS_PHASE"), *output = std::getenv("OPENTTD_W02_LIFECYCLE_FOCUS_OUTPUT"), *cycles = std::getenv("OPENTTD_W02_LIFECYCLE_FOCUS_CYCLES"), *timeout = std::getenv("OPENTTD_W02_LIFECYCLE_FOCUS_TIMEOUT_SECONDS"), *pid = std::getenv("OPENTTD_W02_LIFECYCLE_FOCUS_PID"), *nonce = std::getenv("OPENTTD_W02_LIFECYCLE_FOCUS_NONCE"), *mode = std::getenv("OPENTTD_W02_LIFECYCLE_FOCUS_MODE"), *run_id = std::getenv("OPENTTD_W02_LIFECYCLE_FOCUS_RUN_ID"), *offset = std::getenv("OPENTTD_W02_LIFECYCLE_FOCUS_GLOBAL_OFFSET");
	d.phase = ParseWorld3DLifecycleFocusPhase(phase == nullptr ? "" : phase); d.output = output == nullptr ? "" : output; d.cycles = cycles == nullptr ? 0 : std::strtoul(cycles, nullptr, 10); d.nonce = nonce == nullptr ? "" : nonce; d.mode = mode == nullptr ? "" : mode; d.run_id = run_id == nullptr ? "" : run_id; d.global_offset = offset == nullptr ? 0 : std::strtoul(offset, nullptr, 10);
	const unsigned long seconds = timeout == nullptr ? 0 : std::strtoul(timeout, nullptr, 10);
	const bool recoverable = d.mode == "recoverable" && d.cycles == 75 && d.global_offset == 0;
	const bool renderer_failure = d.mode == "renderer-failure" && d.cycles == 1 && d.global_offset >= 75 && d.global_offset < 100;
	uint64_t bound_pid = 0;
	if (!ResolveWorld3DLifecycleFocusPid(pid == nullptr ? "" : pid, static_cast<uint64_t>(getpid()), bound_pid) || d.phase != World3DLifecycleFocusPhase::Focus || (!recoverable && !renderer_failure) || seconds == 0 || seconds > 240 || d.nonce.size() < 16 || d.run_id.size() < 16 || !ExactEnvironment("OPENTTD_W02_LIFECYCLE_FOCUS", "production-v1") || !ExactEnvironment("OPENTTD_W02_LIFECYCLE_FOCUS_EXIT_ON_COMPLETE", "1") || !d.output.is_absolute() || !Descendant(d.output) || std::filesystem::exists(d.output) || ![[NSBundle mainBundle].bundlePath.pathExtension isEqualToString:@"app"]) return false;
	d.pid = bound_pid;
	std::error_code ec; std::filesystem::create_directories(d.output, ec);
	if (ec || std::filesystem::is_symlink(d.output) || !SafeAncestors(d.output)) return false;
	d.run.kind = renderer_failure ? World3DLifecycleFocusRunKind::RendererFailureOne : World3DLifecycleFocusRunKind::Recoverable75;
	d.run.global_cycle = d.global_offset;
	if (!Advance(World3DLifecycleFocusStep::Admitted)) return false;
	d.process_start_time_ns = ProcessStartTimeNs();
	if (d.process_start_time_ns == 0) return false;
	if (!AppendJournal("admission", "World3DLifecycleFocusProbe")) return false;
	d.deadline = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
	d.state = ProbeState::AwaitRequest;
	return true;
}
}

bool World3DLifecycleFocusProbe::IsEnabled() const { return ExactEnvironment("OPENTTD_W02_LIFECYCLE_FOCUS", "production-v1") && ParseWorld3DLifecycleFocusPhase(std::getenv("OPENTTD_W02_LIFECYCLE_FOCUS_PHASE") == nullptr ? "" : std::getenv("OPENTTD_W02_LIFECYCLE_FOCUS_PHASE")) != World3DLifecycleFocusPhase::Disabled; }

World3DLifecycleFocusProbe::Action World3DLifecycleFocusProbe::NextAction(bool main_thread, uint32_t windows, uint64_t pid)
{
	ProbeData &d = Data();
	if (d.phase == World3DLifecycleFocusPhase::Focus) return Action::None;
	if (d.state == ProbeState::Dormant && !Admit()) return Action::None;
	if (!main_thread || windows != 1 || pid != d.pid || std::chrono::steady_clock::now() > d.deadline) Fail("admission-or-timeout");
	return Action::None;
}

void World3DLifecycleFocusProbe::WitnessFocusAdmissionKeyDown(bool ctrl_f3, bool was_active, bool active, uint64_t pid, uint64_t window_number)
{
	ProbeData &d = Data();
	if (d.state == ProbeState::Dormant && !Admit()) return;
	if (d.state == ProbeState::Failed || d.phase != World3DLifecycleFocusPhase::Focus || d.focus_ready_published || d.focus_admission_keydown_pending) return;
	if (!IsWorld3DLifecycleFocusAdmissionKeyDownValid(ctrl_f3, was_active, active, pid, d.pid, window_number, d.process_start_time_ns, d.nonce, d.run_id)) { Fail("focus-admission-keydown-invalid"); return; }
	d.window_number = window_number;
	if (!AppendJournal("focus-admission-keydown", "OTTD_CocoaView::keyDown->OpenTTD::HandleKeypress", "inactive-to-active", static_cast<uint16_t>(WKC_CTRL | WKC_F3))) { Fail("focus-admission-keydown-journal"); return; }
	d.focus_admission_keydown_pending = true;
}

void World3DLifecycleFocusProbe::PollFocusRequest(uint64_t pid, uint64_t window_number)
{
	ProbeData &d = Data();
	if (d.state == ProbeState::Failed || d.phase != World3DLifecycleFocusPhase::Focus) return;
	if (!d.focus_admission_keydown_pending) { Fail("focus-admission-keydown-missing"); return; }
	if (pid != d.pid || window_number == 0 || window_number != d.window_number || std::chrono::steady_clock::now() > d.deadline) { Fail("identity-or-timeout"); return; }
	if (!d.focus_ready_published) {
		NSWindow *window = [NSApp windowWithWindowNumber:static_cast<NSInteger>(window_number)];
		if (window == nil || window.contentView == nil) { Fail("window-missing"); return; }
		const auto census = CensusWindows(window_number);
		if (!IsWorld3DLifecycleFocusWindowCensusValid(census)) { Fail("window-census"); return; }
		NSBundle *bundle = NSBundle.mainBundle;
		std::error_code executable_error;
		const auto executable = bundle.executablePath == nil ? std::filesystem::path() : std::filesystem::canonical(bundle.executablePath.UTF8String, executable_error);
		if (bundle.bundleIdentifier == nil || executable_error || executable.empty() || !executable.is_absolute()) { Fail("bundle-identity"); return; }
			const std::string process = "{\"schema_version\":3,\"allowlist_version\":" + std::to_string(WORLD3D_LIFECYCLE_FOCUS_PROTOCOL_VERSION) + ",\"session_nonce\":\"" + JsonEscape(d.nonce) + "\",\"process_run_id\":\"" + JsonEscape(d.run_id) + "\",\"mode\":\"" + JsonEscape(d.mode) + "\",\"pid\":" + std::to_string(d.pid) + ",\"process_start_time_ns\":" + std::to_string(d.process_start_time_ns) + ",\"process_identity\":\"" + std::to_string(d.pid) + ":" + std::to_string(d.process_start_time_ns) + "\",\"bundle_id\":\"" + JsonEscape(bundle.bundleIdentifier.UTF8String) + "\",\"bundle_path\":\"" + JsonEscape(bundle.bundlePath.UTF8String) + "\",\"canonical_executable\":\"" + JsonEscape(executable.string()) + "\",\"window_number\":" + std::to_string(d.window_number) + ",\"appkit_product_windows\":" + std::to_string(census.appkit_product_windows) + ",\"cg_product_windows\":" + std::to_string(census.cg_product_windows) + ",\"appkit_ogre_windows\":" + std::to_string(census.appkit_ogre_windows) + ",\"cg_ogre_windows\":" + std::to_string(census.cg_ogre_windows) + "}\n";
		if (!Atomic(d.output / "focus-process.json", process)) { Fail("process-manifest"); return; }
		const NSRect logical = window.contentView.bounds;
		const NSRect screen = [window.contentView convertRect:logical toView:nil];
		const NSRect global = [window convertRectToScreen:screen];
		const CGFloat scale = window.backingScaleFactor;
		const std::string viewport = "{\"schema_version\":2,\"pid\":" + std::to_string(d.pid) + ",\"window_number\":" + std::to_string(d.window_number) + ",\"logical_x\":" + std::to_string(global.origin.x + global.size.width / 2) + ",\"logical_y\":" + std::to_string(global.origin.y + global.size.height / 2) + ",\"drawable_width\":" + std::to_string(logical.size.width * scale) + ",\"drawable_height\":" + std::to_string(logical.size.height * scale) + "}\n";
		if (!Atomic(d.output / "focus-viewport.json", viewport) || !AppendJournal("window-census", "CGWindowListCopyWindowInfo+NSApp.windows", "appkit=1/cg=1/ogre=0") || !AppendJournal("window-event-loop-owner", "Cocoa::PresentWorld3DGuiRuntimeOverlay", "main-thread/OpenTTD_CocoaWindow") || !WriteHook("ready", "Cocoa::PresentWorld3DGuiRuntimeOverlay")) { Fail("output"); return; }
		d.focus_ready_published = true;
	}
	if (window_number != d.window_number || d.state != ProbeState::AwaitRequest) return;
	const auto request = d.output / "focus-request.json";
	if (!std::filesystem::exists(request)) return;
	std::string text; if (!Read(request, text)) { Fail("request-read"); return; }
	std::string phase, action, nonce, cause; uint64_t request_pid = 0, request_window = 0, request_sequence = 0, schema = 0;
	if (!JsonUInt(text, "schema_version", schema) || !JsonString(text, "phase", phase) || !JsonString(text, "action", action) || !JsonString(text, "nonce", nonce) || !JsonString(text, "cause", cause) || !JsonUInt(text, "pid", request_pid) || !JsonUInt(text, "window_number", request_window) || !JsonUInt(text, "seq", request_sequence) || schema != 1 || phase != "focus" || action != "arm-capture" || nonce != d.nonce || request_pid != d.pid || request_window != d.window_number || request_sequence != d.sequence + 1 || request_sequence > d.cycles || cause != ExpectedCause(static_cast<uint32_t>(request_sequence))) { Fail("request-invalid"); return; }
	if (!Advance(World3DLifecycleFocusStep::ViewportPoint) || !Advance(World3DLifecycleFocusStep::ArmRequested)) return;
	d.sequence = static_cast<uint32_t>(request_sequence); d.cause = cause; d.drag_seen = false; d.release_seen = false; d.state = ProbeState::AwaitDrag;
	if (!AppendJournal("capture-arm-request", "PollFocusRequest") || !AppendJournal("actual-cause-request", "PollFocusRequest", d.cause.c_str())) { Fail("journal"); return; }
	if (!Atomic(d.output / "focus-request.json", "{\"consumed\":true}\n")) Fail("request-consume");
}

#if defined(WORLD3D_W02_014_TEST_RENDERER_CONTRACT)
bool World3DLifecycleFocusProbe::TakeW02014NativeFaultArmRequest()
{
	ProbeData &d = Data();
	if (d.phase != World3DLifecycleFocusPhase::Focus || d.mode != "renderer-failure" || d.state != ProbeState::AwaitRelease || d.cause != "renderer-failure") return false;
	const auto request = d.output / "focus-fault-request.json";
	if (!std::filesystem::exists(request)) return false;
	std::string text, task, action, nonce, run_id, identity;
	uint64_t schema = 0, pid = 0, start = 0, window = 0;
	if (!Read(request, text) || !HasExactWorld3DLifecycleFocusW02014ArmRequestKeys(text) || !JsonUInt(text, "schema_version", schema) || !JsonString(text, "task", task) || !JsonString(text, "action", action) || !JsonString(text, "nonce", nonce) || !JsonString(text, "process_run_id", run_id) || !JsonUInt(text, "pid", pid) || !JsonUInt(text, "process_start_time_ns", start) || !JsonString(text, "process_identity", identity) || !JsonUInt(text, "window_number", window) || !IsWorld3DLifecycleFocusW02014ArmRequestValid({schema, pid, start, window, task, action, nonce, run_id, identity}, d.nonce, d.run_id, d.pid, d.process_start_time_ns, d.window_number) || !Atomic(request, "{\"consumed\":true}\n")) {
		Fail("native-fault-arm-request-invalid");
		return false;
	}
	if (!AppendJournal("native-fault-arm-request", "World3DLifecycleFocusProbe", "schema-2-bound")) {
		Fail("native-fault-arm-journal");
		return false;
	}
	return true;
}

void World3DLifecycleFocusProbe::WitnessW02014NativeFailure(const World3DLifecycleFocusW02014NativeFailureWitness &witness, bool capture_released)
{
	ProbeData &d = Data();
	if (d.phase == World3DLifecycleFocusPhase::Focus && d.mode == "renderer-failure" && d.state == ProbeState::AwaitRelease && d.cause == "renderer-failure" && capture_released && d.release_seen && IsWorld3DLifecycleFocusW02014NativeFailureWitnessComplete(witness)) {
		if (!Advance(World3DLifecycleFocusStep::Cause) || !Advance(World3DLifecycleFocusStep::Released) || !AppendJournal("actual-native-failure", "World3DRuntimeOwner::Present->World3DCandidateBridge::Present->World3DOgreCompositor::RenderFrame", "W02-014-native-metal-next-drawable", 0, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &witness) || !Advance(World3DLifecycleFocusStep::Failure)) { Fail("native-failure-journal"); return; }
		if (!WriteHook("released", "World3DRuntimeOwner::Present->World3DCandidateBridge::Present->World3DOgreCompositor::RenderFrame", "W02-014-native-metal-next-drawable", 0, &witness)) { Fail("native-failure-output"); return; }
		d.state = ProbeState::AwaitKey;
		return;
	}
	Fail("unexpected-native-renderer-failure");
}
#endif

void World3DLifecycleFocusProbe::WitnessBackingStore(const World3DLifecycleFocusFrame &frame) { if (Data().state != ProbeState::Failed && !IsWorld3DLifecycleFocusFrameValid(frame)) Fail("lifecycle-invariant"); }
void World3DLifecycleFocusProbe::WitnessViewportDrag(uint64_t pid) { ProbeData &d = Data(); if (d.state == ProbeState::AwaitDrag && pid == d.pid) { if (!Advance(World3DLifecycleFocusStep::Dragged)) return; d.drag_seen = true; if (!AppendJournal("real-unconsumed-drag", "OpenTTD::CheckMouseEvents")) Fail("journal"); } }

void World3DLifecycleFocusProbe::WitnessMouseAssociation(uint64_t pid, uint64_t window_number, bool locked, bool success)
{
	ProbeData &d = Data(); if (d.state == ProbeState::Dormant || d.state == ProbeState::Failed || d.phase != World3DLifecycleFocusPhase::Focus) return;
	if (pid != d.pid || window_number != d.window_number || !success) { Fail("mouse-association"); return; }
	if (locked && d.state == ProbeState::AwaitDrag) { if (!d.drag_seen || !Advance(World3DLifecycleFocusStep::Locked)) { Fail("capture-without-unconsumed-drag"); return; } if (!AppendJournal("cg-lock-result", "CGAssociateMouseAndMouseCursorPosition", success ? "kCGErrorSuccess" : "CGError") || !Advance(World3DLifecycleFocusStep::Captured)) { Fail("journal"); return; } d.state = ProbeState::AwaitRelease; if (!WriteHook("captured", "OpenTTD::CheckMouseEvents")) Fail("output"); return; }
	if (!locked && d.state == ProbeState::AwaitRelease) { d.release_seen = true; if (!AppendJournal("cg-release-result", "CGAssociateMouseAndMouseCursorPosition", success ? "kCGErrorSuccess" : "CGError")) Fail("journal"); }
}

void World3DLifecycleFocusProbe::WitnessAppKit(const char *notification, bool capture_released)
{
	ProbeData &d = Data(); if (d.state == ProbeState::Dormant || d.state == ProbeState::Failed || d.phase != World3DLifecycleFocusPhase::Focus || notification == nullptr) return;
	if (std::strcmp(notification, "NSWindowDidBecomeKeyNotification") == 0) { if (!AppendJournal("notification", notification)) Fail("journal"); return; }
	if (d.cause == "focus-loss" && d.state == ProbeState::AwaitRelease && std::strcmp(notification, "NSWindowDidResignKeyNotification") == 0) { if (!capture_released || !d.release_seen || !Advance(World3DLifecycleFocusStep::Cause)) { Fail("focus-release"); return; } if (!AppendJournal("notification", notification) || !Advance(World3DLifecycleFocusStep::Released)) { Fail("journal"); return; } d.state = ProbeState::AwaitKey; if (!WriteHook("released", notification)) Fail("output"); }
}

void World3DLifecycleFocusProbe::WitnessKeyRelease(const char *cause, bool capture_released)
{
	ProbeData &d = Data(); if (d.state != ProbeState::AwaitRelease || d.phase != World3DLifecycleFocusPhase::Focus) return;
	if (cause == nullptr || d.cause != cause || !capture_released || !d.release_seen || !Advance(World3DLifecycleFocusStep::Cause)) { Fail("key-release"); return; }
	if (!AppendJournal("actual-cause-request", "OpenTTD::HandleKeypress", cause) || !Advance(World3DLifecycleFocusStep::Released)) { Fail("journal"); return; }
	d.state = ProbeState::AwaitKey; if (!WriteHook("released", "OpenTTD::HandleKeypress")) Fail("output");
}
void World3DLifecycleFocusProbe::WitnessMouseUpDispatcher(bool dispatched)
{
	ProbeData &d = Data(); if (d.state != ProbeState::AwaitKey || d.phase != World3DLifecycleFocusPhase::Focus) return;
	if (!dispatched || !Advance(World3DLifecycleFocusStep::MouseUpDispatched) || !AppendJournal("mouse-up-dispatcher", "OTTD_CocoaView::mouseUp", "post-HandleMouseEvents") || !WriteHook("mouse-up-dispatched", "OTTD_CocoaView::mouseUp", "post-HandleMouseEvents")) { Fail("mouse-up-dispatcher"); return; }
}
void World3DLifecycleFocusProbe::WitnessKeyDispatch(uint16_t keycode, bool handled)
{
	ProbeData &d = Data();
	if (keycode != 33 || d.state != ProbeState::AwaitKey || d.phase != World3DLifecycleFocusPhase::Focus) return;
	if (!handled) { Fail("hotkey-unhandled"); return; }
	const auto request = d.output / "focus-cursor-request.json";
	std::string text, phase, action, nonce, run_id, before_x, before_y, probe_x, probe_y, restored_x, restored_y;
	uint64_t schema = 0, pid = 0, window = 0, sequence = 0;
	if (!Read(request, text) || !JsonUInt(text, "schema_version", schema) || !JsonString(text, "phase", phase) || !JsonString(text, "action", action) || !JsonString(text, "nonce", nonce) || !JsonString(text, "process_run_id", run_id) || !JsonUInt(text, "pid", pid) || !JsonUInt(text, "window_number", window) || !JsonUInt(text, "seq", sequence) || !JsonCursorCoordinate(text, "before_x", before_x) || !JsonCursorCoordinate(text, "before_y", before_y) || !JsonCursorCoordinate(text, "probe_x", probe_x) || !JsonCursorCoordinate(text, "probe_y", probe_y) || !JsonCursorCoordinate(text, "restored_x", restored_x) || !JsonCursorCoordinate(text, "restored_y", restored_y) || schema != 1 || phase != "focus" || action != "witness-restored-cursor" || nonce != d.nonce || run_id != d.run_id || pid != d.pid || window != d.window_number || sequence != d.sequence || (before_x == probe_x && before_y == probe_y) || restored_x != before_x || restored_y != before_y || !IsCurrentCursorCoordinate(restored_x, restored_y)) { Fail("cursor-witness-invalid"); return; }
	if (!Atomic(request, "{\"consumed\":true}\n") || !Advance(World3DLifecycleFocusStep::CursorRoundTrip) || !AppendJournal("cursor-roundtrip", "CGEventCreate", "exact-restored-cursor", 0, &before_x, &before_y, &probe_x, &probe_y, &restored_x, &restored_y) || !Advance(World3DLifecycleFocusStep::KeyDispatched)) { Fail("cursor-witness-consume"); return; }
	d.state = ProbeState::AwaitRequest;
	if (!AppendJournal("post-dispatch-hotkey", "OpenTTD::HandleKeypress", "handled", keycode) || !WriteHook("key-dispatched", "OpenTTD::HandleKeypress", "handled", keycode)) { Fail("output"); return; }
	if (d.sequence == d.cycles) { if (!Advance(World3DLifecycleFocusStep::Terminal, d.mode == "renderer-failure")) return; AppendJournal("cleanup", "World3DLifecycleFocusProbe"); AppendJournal("terminal", "World3DLifecycleFocusProbe"); _exit_game = true; }
}

void World3DLifecycleFocusProbe::WitnessFailure(const char *reason, bool capture_released)
{
	ProbeData &d = Data();
	if (d.state == ProbeState::Dormant || d.phase != World3DLifecycleFocusPhase::Focus) return;
	const std::string detail = SanitizeWorld3DLifecycleFocusFailureReason(reason == nullptr ? "" : reason);
	Fail(World3DLifecycleFocusUnexpectedRendererFailureCode(capture_released), detail.c_str());
}
World3DLifecycleFocusProbe &GetWorld3DLifecycleFocusProbe() { static World3DLifecycleFocusProbe probe; return probe; }
