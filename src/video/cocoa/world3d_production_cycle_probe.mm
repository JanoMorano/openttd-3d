/* Physical, fail-closed controller for the W02-015 B4c packaged core run. */

#include "world3d_production_cycle_probe.h"

#include "cocoa_v.h"
#include "cocoa_wnd.h"
#include "world3d_cocoa_view_adapter.h"
#include "world3d_runtime_owner.h"
#include "world3d_production_cycle_validation.h"
#include "../../base_media_graphics.h"
#include "../../fileio_func.h"

#include <Cocoa/Cocoa.h>
#include <CommonCrypto/CommonDigest.h>

#include <chrono>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>
#include <unistd.h>

namespace {
enum class State : uint8_t { Unconfigured, Disabled, Admission, Post3D, Await3DKey, Await3DPresent, PostClassic, AwaitClassicKey, AwaitClassicQueue, AwaitClassicCompletion, AwaitShutdown, Accepted, Failed };
constexpr unsigned short kCocoaF3KeyCode = 0x63;
constexpr size_t kMaxArtifactBytes = 1024 * 1024;
struct ProbeState {
	State state = State::Unconfigured;
	std::filesystem::path root, output;
	std::string failure;
	uint32_t cycle = 0, keydowns = 0, frame_mask = 0;
	uint64_t frame_id = 0, active_frame = 0, snapshot_serial = 0, frame_snapshot = 0;
	uint64_t classic_layer = 0, classic_content = 0, classic_generation = 0;
	uint32_t classic_width = 0, classic_height = 0, classic_pitch = 0;
	uint64_t cocoa_window = 0, cocoa_host = 0;
	bool frame_complete = false, classic_queued = false, cleanup_seen = false;
	World3DProductionSnapshot latest{}, baseline{};
	bool baseline_set = false, present_baseline_set = false;
	World3DRuntimeFrameWitness present_baseline{};
	World3DRuntimeCleanupWitness cleanup{};
	W02_015_FrameValidator frame_validator{};
	W02_015_ClassicValidator classic_validator{};
	W02_015_Admission admission{};
	std::filesystem::path baseset;
	std::string base_graphics_json;
	std::chrono::steady_clock::time_point started{}, state_started{};
};
ProbeState &Data() { static ProbeState state; return state; }
bool ExactEnv(const char *name, const char *value) { const char *v = std::getenv(name); return v != nullptr && std::strcmp(v, value) == 0; }
bool ParseExact(const char *name, uint32_t expected) { const char *v = std::getenv(name); if (v == nullptr || *v == '\0') return false; char *end = nullptr; return std::strtoul(v, &end, 10) == expected && *end == '\0'; }
bool Descendant(const std::filesystem::path &root, const std::filesystem::path &path) { const auto r = path.lexically_relative(root); return !r.empty() && r.native().rfind("..", 0) != 0; }
bool TimedOut(const ProbeState &s) { const auto now = std::chrono::steady_clock::now(); return W02_015_TimedOut(now - s.started, now - s.state_started); }
std::string Escape(std::string_view in) { std::string out; for (unsigned char c : in) { if (c == '"' || c == '\\') { out += '\\'; out += c; } else if (c >= 0x20) out += c; } return out; }
bool WriteAtomic(const std::filesystem::path &path, std::string_view text) { return text.size() <= kMaxArtifactBytes && W02_015_AtomicWrite(path, text); }
bool Append(const char *name, std::string_view line) {
	ProbeState &s = Data(); if (s.output.empty()) return false; const auto path = s.output / name; std::string text; std::ifstream in(path, std::ios::binary);
	if (in) { in.seekg(0, std::ios::end); const auto size = in.tellg(); if (size < 0 || static_cast<size_t>(size) > kMaxArtifactBytes - line.size() - 1) return false; in.seekg(0); text.resize(static_cast<size_t>(size)); in.read(text.data(), size); if (!in && !text.empty()) return false; }
	text.append(line); text.push_back('\n'); return WriteAtomic(path, text);
}
struct OpenGFXFile { const char *name; uintmax_t bytes; const char *sha256; };
constexpr std::array<OpenGFXFile, 6> kOpenGFXFiles{{
	{"ogfx1_base.grf", 2693610, "f8201e87c7210493aaf525993013dc94dd4b7a801c4bb27df47544786bf8eaa9"},
	{"ogfxc_arctic.grf", 287331, "17cf3be5a9410d6807347a13b5655cf534f3b10f19d1bb7a43080f7c226817ce"},
	{"ogfxe_extra.grf", 988215, "6472d934f15210dc4ad03acaad12d1e2717f4f5f836495cdd78bfc45fcbb0adb"},
	{"ogfxh_tropical.grf", 472020, "b9aa39877daccd417ee1b248010bc8891648accf1680d1443f58a8589189238c"},
	{"ogfxi_logos.grf", 249673, "20644db32d97b2e1d7d7d9b73b0484b904a86f9e91752d9fc5f86bebb7706e5a"},
	{"ogfxt_toyland.grf", 622079, "d01320fdcfc94cf4ef637ec72e892314dc5dc682b949e6957c3fb72cb9385986"},
}};
constexpr OpenGFXFile kOpenGFXDescriptor{"opengfx.obg", 10737, "e3ce8169ea9cf0fab624ad8b9b940684f3dfdf189f88bc79bbe62064fd3496d0"};
bool SHA256File(const std::filesystem::path &path, uintmax_t expected_bytes, const char *expected_hash)
{
	std::error_code error;
	if (std::filesystem::is_symlink(path, error) || !std::filesystem::is_regular_file(path, error) || std::filesystem::file_size(path, error) != expected_bytes || error) return false;
	std::ifstream input(path, std::ios::binary); if (!input) return false;
	CC_SHA256_CTX hash; CC_SHA256_Init(&hash); std::array<char, 4096> bytes{};
	while (input.read(bytes.data(), bytes.size()) || input.gcount() != 0) CC_SHA256_Update(&hash, bytes.data(), static_cast<CC_LONG>(input.gcount()));
	if (!input.eof()) return false; std::array<unsigned char, CC_SHA256_DIGEST_LENGTH> digest{}; CC_SHA256_Final(digest.data(), &hash);
	static constexpr char hex[] = "0123456789abcdef"; std::string actual; actual.reserve(digest.size() * 2);
	for (unsigned char byte : digest) { actual.push_back(hex[byte >> 4]); actual.push_back(hex[byte & 15]); }
	return actual == expected_hash;
}
bool VerifyOpenGFX(const std::filesystem::path &baseset, std::string &json)
{
	const GraphicsSet *set = BaseGraphics::GetUsedSet(); if (set == nullptr || set->name != "OpenGFX" || set->files.size() != kOpenGFXFiles.size()) return false;
	std::array<bool, kOpenGFXFiles.size()> seen{};
	for (const MD5File &item : set->files) {
		/* Base-set file names are relative to the baseset directory of the
		 * search path they were found in; resolve them exactly as OpenTTD opens
		 * them (W03-017), then require that origin to be the package. */
		std::error_code error; const std::filesystem::path origin = std::filesystem::path(item.filename).is_absolute() ? std::filesystem::path(item.filename) : std::filesystem::path(FioFindFullPath(Subdirectory::Baseset, item.filename));
		if (origin.empty() || !origin.is_absolute() || std::filesystem::is_symlink(origin, error)) return false; const std::filesystem::path path = std::filesystem::canonical(origin, error);
		if (error || path.parent_path() != baseset) return false;
		auto expected = std::find_if(kOpenGFXFiles.begin(), kOpenGFXFiles.end(), [&](const OpenGFXFile &entry) { return path.filename() == entry.name; });
		if (expected == kOpenGFXFiles.end() || seen[static_cast<size_t>(expected - kOpenGFXFiles.begin())] || !SHA256File(path, expected->bytes, expected->sha256)) return false;
		seen[static_cast<size_t>(expected - kOpenGFXFiles.begin())] = true;
	}
	for (bool value : seen) if (!value) return false;
	const std::filesystem::path descriptor = baseset / kOpenGFXDescriptor.name;
	if (!SHA256File(descriptor, kOpenGFXDescriptor.bytes, kOpenGFXDescriptor.sha256)) return false;
	json = "{\"descriptor_path\":\"" + Escape(descriptor.string()) + "\",\"descriptor_bytes\":" + std::to_string(kOpenGFXDescriptor.bytes) + ",\"descriptor_sha256\":\"" + kOpenGFXDescriptor.sha256 + "\",\"files\":[";
	for (size_t i = 0; i < kOpenGFXFiles.size(); ++i) { if (i != 0) json += ','; const auto &file = kOpenGFXFiles[i]; json += "{\"name\":\"" + std::string(file.name) + "\",\"path\":\"" + Escape((baseset / file.name).string()) + "\",\"bytes\":" + std::to_string(file.bytes) + ",\"sha256\":\"" + file.sha256 + "\"}"; }
	json += "]}"; return true;
}
bool Capture(NSWindow *window, const std::filesystem::path &path) {
	if (window == nil || [window windowNumber] == 0) return false;
	const NSArray<NSWindow *> *ordered = [NSApp orderedWindows];
	const W02_015_WindowVisibility visibility{
		[NSApp.windows containsObject:window], [window isVisible], window.screen != nil && ([window occlusionState] & NSWindowOcclusionStateVisible) != 0, [window isKeyWindow], [window isMainWindow], [window isMiniaturized],
		[NSApp isActive], [NSApp keyWindow] == window && [NSApp mainWindow] == window, ordered.count != 0 && ordered.firstObject == window};
	if (!W02_015_ValidScreenshotVisibility(visibility)) return false;
	CGImageRef image = CGWindowListCreateImage(CGRectNull, kCGWindowListOptionIncludingWindow, static_cast<CGWindowID>([window windowNumber]), kCGWindowImageBoundsIgnoreFraming); if (image == nullptr) return false;
	NSBitmapImageRep *bitmap = [[NSBitmapImageRep alloc] initWithCGImage:image]; CGImageRelease(image); if (bitmap == nil) return false;
	NSData *png = [bitmap representationUsingType:NSBitmapImageFileTypePNG properties:@{}]; [bitmap release]; if (png == nil) return false;
	NSError *error = nil; const bool ok = [png writeToURL:[NSURL fileURLWithPath:[NSString stringWithUTF8String:path.c_str()]] options:NSDataWritingAtomic error:&error]; return ok && error == nil;
}
}

World3DProductionCycleProbe &GetWorld3DProductionCycleProbe() { static World3DProductionCycleProbe probe; return probe; }
bool IsWorld3DProductionCycleProbeEnabled() { return ExactEnv("OPENTTD_W02_015_B4C", "production-v1"); }
bool World3DProductionCycleProbe::IsEnabled() const { const State s = Data().state; return s != State::Unconfigured && s != State::Disabled; }
bool World3DProductionCycleProbe::ShouldExit() const { const State s = Data().state; return s == State::AwaitShutdown || s == State::Accepted || s == State::Failed; }

void World3DProductionCycleProbe::Fail(const char *code, const char *detail) {
	ProbeState &s = Data(); if (s.state == State::Failed || s.state == State::Accepted) return; s.failure = std::string(code) + ": " + detail; s.state = State::Failed;
	if (!s.output.empty()) WriteAtomic(s.output / "result.json", "{\"schema_version\":1,\"probe\":\"W02-015-B4c\",\"phase\":\"core\",\"status\":\"failed\",\"failure\":\"" + Escape(s.failure) + "\",\"cycles\":" + std::to_string(s.cycle) + "}\n");
}
void World3DProductionCycleProbe::Complete() {
	ProbeState &s = Data();
	if (!s.cleanup_seen || !s.baseline_set || s.latest.tick <= s.baseline.tick || !s.present_baseline_set || s.base_graphics_json.empty()) { this->Fail("B4C-CLEANUP", "shutdown witness, graphics witness, or final tick was rejected"); return; }
	s.state = State::Accepted; if (!WriteAtomic(s.output / "result.json", "{\"schema_version\":1,\"probe\":\"W02-015-B4c\",\"phase\":\"core\",\"status\":\"accepted\",\"cycles\":100,\"final_tick\":" + std::to_string(s.latest.tick) + ",\"base_graphics\":" + s.base_graphics_json + "}\n")) s.state = State::Failed;
}
void World3DProductionCycleProbe::Configure() {
	ProbeState &s = Data(); if (s.state != State::Unconfigured) return;
	s.admission.exact_gate = IsWorld3DProductionCycleProbeEnabled();
	if (!s.admission.exact_gate) { s.state = State::Disabled; return; }
	const char *root = std::getenv("ARTIFACT_ROOT"), *output = std::getenv("OUTPUT");
	s.admission.core_phase = ExactEnv("PHASE", "core"); s.admission.package_requested = ExactEnv("REQUIRE_PACKAGED", "1"); s.admission.exit_on_complete = ExactEnv("EXIT_ON_COMPLETE", "1"); s.admission.exact_cycles = ParseExact("CYCLES", 100); s.admission.exact_timeout = ParseExact("TIMEOUT_SECONDS", 240);
	if (!s.admission.core_phase || !s.admission.package_requested || !s.admission.exit_on_complete || !s.admission.exact_cycles || !s.admission.exact_timeout || root == nullptr || output == nullptr) { this->Fail("B4C-ADMISSION", "exact production environment was rejected"); return; }
	std::error_code error; const std::filesystem::path rp(root), op(output); s.admission.absolute_paths = rp.is_absolute() && op.is_absolute() && !op.filename().empty() && !std::filesystem::is_symlink(op, error); if (!s.admission.absolute_paths || error) { this->Fail("B4C-ADMISSION", "artifact paths were rejected"); return; }
	s.root = std::filesystem::canonical(rp, error); const auto parent = std::filesystem::canonical(op.parent_path(), error); s.admission.descendant = !error && s.root == "/Volumes/PROJECTS_FILES/SOURCE_CODE" && Descendant(s.root, parent) && Descendant(s.root, parent / op.filename()); if (!s.admission.descendant) { this->Fail("B4C-ADMISSION", "output escaped the artifact root"); return; }
	s.output = parent / op.filename(); std::filesystem::create_directory(s.output, error); if (error || !WriteAtomic(s.output / "driver.jsonl", "") || !WriteAtomic(s.output / "bridge.jsonl", "") || !WriteAtomic(s.output / "appkit.jsonl", "") || !WriteAtomic(s.output / "cycles.jsonl", "")) { this->Fail("B4C-WRITE", "artifact initialization failed"); return; }
	s.started = s.state_started = std::chrono::steady_clock::now(); s.state = State::Admission;
}
bool World3DProductionCycleProbe::PostCtrlF3(VideoDriver_Cocoa *driver) {
	if (driver == nullptr || driver->window == nil || ![NSThread isMainThread]) return false;
	NSEvent *event = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSMakePoint(0, 0) modifierFlags:NSEventModifierFlagControl timestamp:0 windowNumber:[driver->window windowNumber] context:nil characters:@"" charactersIgnoringModifiers:@"" isARepeat:NO keyCode:kCocoaF3KeyCode]; if (event == nil) return false; [NSApp postEvent:event atStart:NO]; return true;
}
void World3DProductionCycleProbe::Tick(VideoDriver_Cocoa *driver, bool normal_game, bool package_admitted, bool active, bool miniaturized) {
	this->Configure(); ProbeState &s = Data(); if (s.state == State::Disabled || s.state == State::Accepted || s.state == State::Failed) return;
	if (![NSThread isMainThread] || TimedOut(s)) { this->Fail(TimedOut(s) ? "B4C-TIMEOUT" : "B4C-ADMISSION", "controller thread or timeout was rejected"); return; }
	if (s.state != State::Admission) {
		NSUInteger windows = 0; for (NSWindow *window in NSApp.windows) if ([window isKindOfClass:[OTTD_CocoaWindow class]]) ++windows;
		const auto handle = GetWorld3DCocoaViewAdapter().GetHandle();
		if (driver == nullptr || reinterpret_cast<uintptr_t>(driver->window) != s.cocoa_window || reinterpret_cast<uintptr_t>(driver->world3d_renderer_host) != s.cocoa_host || handle.view != driver->cocoaview || handle.generation == 0 || (s.baseline_set && handle.generation != s.baseline.generation) || ![NSApp.windows containsObject:driver->window] || windows != 1) { this->Fail("B4C-IDENTITY-DRIFT", "frozen Cocoa window, host, or adapter drifted during core"); return; }
	}
	if (s.state == State::Admission) {
		/* W03-017: `-g SAVE` reaches a normal game only after the first frames;
		 * admission waits for it (bounded by the probe timeout) instead of
		 * rejecting the menu that precedes the load. */
		if (!normal_game) return;
		NSBundle *bundle = NSBundle.mainBundle; std::error_code error; const std::filesystem::path executable = bundle.executablePath == nil ? std::filesystem::path() : std::filesystem::canonical(std::string(bundle.executablePath.UTF8String), error); const std::filesystem::path expected = bundle.bundlePath == nil ? std::filesystem::path() : std::filesystem::canonical(std::string(bundle.bundlePath.UTF8String) + "/Contents/MacOS/openttd", error);
		const auto handle = GetWorld3DCocoaViewAdapter().GetHandle(); NSUInteger windows = 0; for (NSWindow *window in NSApp.windows) if ([window isKindOfClass:[OTTD_CocoaWindow class]]) ++windows;
		const NSString *bundle_name = bundle.bundlePath.lastPathComponent;
		s.admission.exact_bundle = bundle_name != nil && ([bundle_name isEqualToString:@"OpenTTD-debug.app"] || [bundle_name isEqualToString:@"OpenTTD-release.app"]);
		s.admission.exact_executable = !error && executable == expected;
		s.admission.normal_game = normal_game; s.admission.owner = package_admitted && driver != nullptr;
		s.admission.inactive = !active; s.admission.one_window = windows == 1;
		s.admission.stable_adapter = driver != nullptr && driver->window != nil && driver->world3d_renderer_host != nullptr && handle.view == driver->cocoaview && handle.generation != 0;
		const auto baseset = bundle.bundlePath == nil ? std::filesystem::path() : std::filesystem::canonical(std::string(bundle.bundlePath.UTF8String) + "/Contents/Resources/baseset", error);
		s.admission.opengfx = !error && VerifyOpenGFX(baseset, s.base_graphics_json);
		if (miniaturized || (driver != nullptr && [driver->window windowNumber] == 0) || !W02_015_ValidAdmission(s.admission)) {
			/* W03-017: name every rejected admission field, so a package run is diagnosable. */
			const auto &a = s.admission;
			std::string rejected = "packaged Cocoa admission was rejected:";
			const std::pair<const char *, bool> fields[] = {{"bundle", a.exact_bundle}, {"executable", a.exact_executable}, {"normal_game", a.normal_game}, {"owner", a.owner}, {"inactive", a.inactive}, {"one_window", a.one_window}, {"stable_adapter", a.stable_adapter}, {"opengfx", a.opengfx}, {"visible", !miniaturized && driver != nullptr && [driver->window windowNumber] != 0}};
			for (const auto &[name, ok] : fields) if (!ok) { rejected += ' '; rejected += name; }
			if (!a.opengfx) {
				const GraphicsSet *set = BaseGraphics::GetUsedSet();
				rejected += " (set=" + std::string(set == nullptr ? "none" : set->name) + " files=" + std::to_string(set == nullptr ? 0 : set->files.size()) + " baseset=" + Escape(baseset.string());
				if (set != nullptr && !set->files.empty()) rejected += " first=" + Escape(set->files.front().filename);
				rejected += ")";
			}
			this->Fail("B4C-PACKAGE", rejected.c_str()); return;
		}
		s.cocoa_window = reinterpret_cast<uintptr_t>(driver->window); s.cocoa_host = reinterpret_cast<uintptr_t>(driver->world3d_renderer_host); s.baseset = baseset;
		s.state = State::Post3D; s.state_started = std::chrono::steady_clock::now();
	}
	if (miniaturized) { this->Fail("B4C-MINIMIZE", "core run was miniaturized"); return; }
	if ((s.state == State::Post3D && !active) || (s.state == State::PostClassic && active)) {
		if (!this->PostCtrlF3(driver)) { this->Fail("B4C-KEYDOWN-ROUTE", "could not post Ctrl+F3 to the existing queue"); return; }
		s.state = s.state == State::Post3D ? State::Await3DKey : State::AwaitClassicKey; s.state_started = std::chrono::steady_clock::now();
	}
}
void World3DProductionCycleProbe::WitnessUpdateWindows(const World3DProductionSnapshot &snapshot) {
	ProbeState &s = Data(); if (s.state == State::Disabled || s.state == State::Unconfigured || s.state == State::Failed) return;
	if (!s.baseline_set) { if (snapshot.map_width != 512 || snapshot.map_height != 512 || snapshot.tick == 0 || snapshot.map_seal == 0 || snapshot.main_window_identity == 0 || snapshot.main_viewport_identity == 0 || snapshot.screen_identity == 0 || snapshot.view_identity == 0 || snapshot.generation == 0) { this->Fail("B4C-STATE-DRIFT", "live UpdateWindows snapshot was rejected"); return; } s.baseline = snapshot; s.baseline_set = true; } else if (!W02_015_ValidSnapshot(s.baseline, s.latest, snapshot)) { this->Fail("B4C-IDENTITY-DRIFT", "simulation or UI snapshot drifted"); return; }
	s.latest = snapshot; ++s.snapshot_serial;
}
void World3DProductionCycleProbe::WitnessKeyDown(bool ctrl_f3, bool active) {
	ProbeState &s = Data(); if (!ctrl_f3 || s.state == State::Disabled || s.state == State::Unconfigured) return; ++s.keydowns;
	if (s.state == State::Await3DKey && active) s.state = State::Await3DPresent; else if (s.state == State::AwaitClassicKey && !active) s.state = State::AwaitClassicQueue; else { this->Fail("B4C-KEYDOWN-ROUTE", "Ctrl+F3 route was rejected"); return; }
	s.state_started = std::chrono::steady_clock::now(); if (!Append("driver.jsonl", "{\"event\":\"keydown\",\"sequence\":" + std::to_string(s.keydowns) + "}")) this->Fail("B4C-WRITE", "driver artifact append failed");
}
void World3DProductionCycleProbe::WitnessFrame(World3DProductionFrameWitness witness) {
	ProbeState &s = Data(); if (s.state != State::Await3DPresent) return;
	if (!s.frame_validator.Observe(witness, s.snapshot_serial)) { this->Fail("B4C-ORDER", "frame order or snapshot binding was rejected"); return; }
	if (witness == World3DProductionFrameWitness::Begin) s.active_frame = ++s.frame_id;
	s.frame_complete = s.frame_validator.complete;
}
void World3DProductionCycleProbe::WitnessPresentOwner(World3DRuntimeOwner *owner, uint64_t host, uint64_t generation) {
	ProbeState &s = Data(); if (s.state != State::Await3DPresent) return; World3DRuntimeFrameWitness w{}; std::string error;
	if (owner == nullptr || !owner->GetLastPresentWitness(w, error) || (s.present_baseline_set ? !W02_015_ValidPresent(w, s.present_baseline, s.cycle + 1u, generation, host, s.frame_complete) : !W02_015_ValidPresent(w, w, s.cycle + 1u, generation, host, s.frame_complete))) { this->Fail("B4C-PRESENT-MISSING", "per-present owner witness was rejected"); return; }
	if (!s.present_baseline_set) { s.present_baseline = w; s.present_baseline_set = true; }
	if ((s.cycle == 0 || s.cycle == 99) && !Capture(reinterpret_cast<NSWindow *>(s.cocoa_window), s.output / (std::string("core-cycle-") + (s.cycle == 0 ? "001" : "100") + "-3d.png"))) { this->Fail("B4C-SCREENSHOT", "physical 3D window capture was unavailable"); return; }
	if (!Append("bridge.jsonl", "{\"cycle\":" + std::to_string(s.cycle + 1) + ",\"upload_sequence\":" + std::to_string(w.upload_sequence) + ",\"render_sequence\":" + std::to_string(w.render_sequence) + ",\"present_sequence\":" + std::to_string(w.present_sequence) + ",\"frame_id\":" + std::to_string(s.active_frame) + ",\"generation\":" + std::to_string(w.generation) + ",\"root_identity\":" + std::to_string(w.root_identity) + ",\"render_system_identity\":" + std::to_string(w.render_system_identity) + ",\"workspace_identity\":" + std::to_string(w.workspace_identity) + ",\"readback_workspace_identity\":" + std::to_string(w.readback_workspace_identity) + ",\"overlay_identity\":" + std::to_string(w.overlay_identity) + ",\"native_window_identity\":" + std::to_string(w.native_window_identity) + ",\"host_view_identity\":" + std::to_string(w.host_view_identity) + ",\"engine\":" + std::to_string(w.engine) + ",\"render_system\":" + std::to_string(w.render_system) + ",\"workspace\":" + std::to_string(w.workspace) + ",\"children\":" + std::to_string(w.renderer_children) + ",\"native_windows\":" + std::to_string(w.native_windows) + ",\"active\":" + std::to_string(w.active) + "}")) { this->Fail("B4C-WRITE", "bridge artifact append failed"); return; } s.state = State::PostClassic; s.state_started = std::chrono::steady_clock::now();
}
void World3DProductionCycleProbe::WitnessClassicQueued(bool miniaturized, bool active, uint32_t width, uint32_t height, uint32_t pitch, uint64_t generation) {
	ProbeState &s = Data(); if (s.state != State::AwaitClassicQueue) return; if (miniaturized || active || width == 0 || height == 0 || pitch < width || generation != s.latest.generation) { this->Fail("B4C-CLASSIC-PAINT-MISSING", "Classic queue was rejected"); return; } s.classic_queued = true; s.classic_validator.queued = true; s.state = State::AwaitClassicCompletion; s.state_started = std::chrono::steady_clock::now();
}
void World3DProductionCycleProbe::WitnessClassicCompleted(bool miniaturized, bool active, uint32_t width, uint32_t height, uint32_t pitch, uint64_t layer, uint64_t content, uint64_t hash) {
	ProbeState &s = Data(); if (s.state != State::AwaitClassicCompletion) return; if (!s.classic_queued || miniaturized || active || hash == 0 || !s.classic_validator.Complete(width, height, pitch, layer, content, s.latest.generation)) { this->Fail("B4C-CLASSIC-PAINT-MISSING", "post-flush Classic completion was rejected"); return; }
	if ((s.cycle == 0 || s.cycle == 99) && !Capture(reinterpret_cast<NSWindow *>(s.cocoa_window), s.output / (std::string("core-cycle-") + (s.cycle == 0 ? "001" : "100") + "-classic.png"))) { this->Fail("B4C-SCREENSHOT", "physical Classic window capture was unavailable"); return; }
	++s.cycle; if (!Append("cycles.jsonl", "{\"cycle\":" + std::to_string(s.cycle) + ",\"keydown_sequence\":" + std::to_string(s.keydowns) + ",\"frame_id\":" + std::to_string(s.active_frame) + ",\"tick\":" + std::to_string(s.latest.tick) + ",\"map_seal\":" + std::to_string(s.latest.map_seal) + ",\"map_width\":" + std::to_string(s.latest.map_width) + ",\"map_height\":" + std::to_string(s.latest.map_height) + ",\"generation\":" + std::to_string(s.latest.generation) + ",\"main_window_identity\":" + std::to_string(s.latest.main_window_identity) + ",\"viewport_identity\":" + std::to_string(s.latest.main_viewport_identity) + ",\"screen_identity\":" + std::to_string(s.latest.screen_identity) + ",\"view_identity\":" + std::to_string(s.latest.view_identity) + ",\"vehicle_count\":" + std::to_string(s.latest.vehicle_count) + ",\"vehicle_hash\":" + std::to_string(s.latest.vehicle_hash) + ",\"gui_count\":" + std::to_string(s.latest.gui_count) + ",\"gui_hash\":" + std::to_string(s.latest.gui_hash) + ",\"classic_layer_identity\":" + std::to_string(s.classic_validator.layer) + ",\"classic_content_identity\":" + std::to_string(s.classic_validator.content) + ",\"classic_width\":" + std::to_string(s.classic_validator.width) + ",\"classic_height\":" + std::to_string(s.classic_validator.height) + ",\"classic_pitch\":" + std::to_string(s.classic_validator.pitch) + ",\"classic_hash\":" + std::to_string(hash) + "}")) { this->Fail("B4C-WRITE", "cycle artifact append failed"); return; } if (s.cycle == 100) s.state = State::AwaitShutdown; else { s.state = State::Post3D; s.state_started = std::chrono::steady_clock::now(); }
}
void World3DProductionCycleProbe::WitnessShutdown(World3DRuntimeOwner *owner, bool ok, uint64_t generation, uint64_t cocoa_window) {
	ProbeState &s = Data(); if (s.state != State::AwaitShutdown) return; std::string error; if (!ok || owner == nullptr || !owner->GetLastCleanupWitness(s.cleanup, error) || generation == 0 || s.cocoa_window == 0 || cocoa_window != s.cocoa_window || !s.present_baseline_set || !W02_015_ValidCleanup(s.cleanup, s.present_baseline.native_windows)) { this->Fail("B4C-CLEANUP", "owner cleanup witness was rejected"); return; } s.cleanup_seen = true; if (!WriteAtomic(s.output / "cleanup.json", "{\"schema_version\":1,\"phase\":\"core\",\"status\":\"accepted\",\"cycles\":100,\"generation\":0,\"upload_sequence\":" + std::to_string(s.cleanup.upload_sequence) + ",\"render_sequence\":" + std::to_string(s.cleanup.render_sequence) + ",\"present_sequence\":" + std::to_string(s.cleanup.present_sequence) + ",\"root_identity\":0,\"render_system_identity\":0,\"workspace_identity\":0,\"readback_workspace_identity\":0,\"overlay_identity\":0,\"native_window_identity\":0,\"host_view_identity\":0,\"native_windows\":" + std::to_string(s.cleanup.native_windows) + ",\"engine\":0,\"render_system\":0,\"workspace\":0,\"children\":0,\"active\":0,\"destroy_completed\":" + std::to_string(s.cleanup.destroy_completed) + ",\"library_close_completed\":" + std::to_string(s.cleanup.library_close_completed) + "}\n")) { this->Fail("B4C-WRITE", "cleanup artifact write failed"); return; } this->Complete();
}
void World3DProductionCycleProbe::WitnessAppKit(const char *notification) { ProbeState &s = Data(); if (notification == nullptr || s.state == State::Unconfigured || s.state == State::Disabled || s.state == State::Accepted || s.state == State::Failed) return; if (W02_015_CoreDisruption(notification)) { this->Fail("B4C-RESIZE", "AppKit generation or presentation transition interrupted core"); return; } if (!Append("appkit.jsonl", "{\"event\":\"" + Escape(notification) + "\"}")) this->Fail("B4C-WRITE", "AppKit artifact append failed"); }
bool World3DProductionCycleProbe::TakeFailure(std::string &error) { ProbeState &s = Data(); if (s.state != State::Failed || s.failure.empty()) return false; error = s.failure; s.failure.clear(); return true; }

bool World3DProductionCycleProbeSelfTest()
{
	/* Deliberately pure: these are the validators production invokes above. */
	W02_015_FrameValidator frame; for (uint8_t event = 0; event != 6; ++event) if (!frame.Observe(static_cast<World3DProductionFrameWitness>(event), 1)) return false;
	W02_015_FrameValidator replay; if (!replay.Observe(World3DProductionFrameWitness::Begin, 1) || replay.Observe(World3DProductionFrameWitness::DrawDirtyBlocks, 1)) return false;
	World3DProductionSnapshot snapshot{101, 0x1000, 0x2000, 0x3000, 0x4000, 0x5000, 0x6000, 0x7000, 512, 512, 3, 4, 7};
	World3DProductionSnapshot stale_generation = snapshot; stale_generation.generation++;
	World3DProductionSnapshot identity_drift = snapshot; identity_drift.gui_hash++;
	if (!W02_015_ValidSnapshot(snapshot, snapshot, snapshot) || W02_015_ValidSnapshot(snapshot, snapshot, stale_generation) || W02_015_ValidSnapshot(snapshot, snapshot, identity_drift)) return false;
	World3DRuntimeFrameWitness present{7, 1, 1, 1, 1, 2, 3, 4, 5, 6, 7, 1, 1, 1, 1, 1, 1};
	World3DRuntimeFrameWitness host_mismatch = present; host_mismatch.host_view_identity++;
	if (!W02_015_ValidPresent(present, present, 1, 7, 7, true) || W02_015_ValidPresent(host_mismatch, present, 1, 7, 7, true)) return false;
	W02_015_ClassicValidator classic; classic.queued = true; if (!classic.Complete(800, 600, 800, 1, 2, 7) || classic.Complete(801, 600, 800, 1, 2, 7)) return false;
	if (W02_015_TimedOut(std::chrono::seconds(240), std::chrono::seconds(1)) || !W02_015_TimedOut(std::chrono::seconds(241), std::chrono::seconds(1))) return false;
	const auto path = std::filesystem::temp_directory_path() / ("w02-015-b4c-selftest-" + std::to_string(getpid()));
	const bool write_ok = WriteAtomic(path, "ok"); const bool write_failure = !WriteAtomic(path / "child", "no"); std::error_code error; std::filesystem::remove(path, error);
	const World3DRuntimeCleanupWitness cleanup{0, 100, 100, 100, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 1, 1};
	World3DRuntimeCleanupWitness bad_cleanup = cleanup; bad_cleanup.native_windows = 2;
	return write_ok && write_failure && W02_015_ValidCleanup(cleanup, 1) && !W02_015_ValidCleanup(bad_cleanup, 1);
}
