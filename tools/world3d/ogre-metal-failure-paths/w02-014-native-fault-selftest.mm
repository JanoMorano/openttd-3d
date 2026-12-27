#import <Cocoa/Cocoa.h>

#include "../../../src/video/cocoa/world3d_runtime_owner.h"

#include <cstdio>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>
#include <unistd.h>

namespace World3D {
void SetRendererAvailable(bool) {}
void ReportRendererFailure(std::string_view) {}
}

static bool Require(bool value, const char *what)
{
	if (!value) std::fprintf(stderr, "W02-014 selftest: %s\n", what);
	return value;
}

int main(int argc, char **argv)
{
	@autoreleasepool {
		const std::filesystem::path result = std::filesystem::path(argv[0]).parent_path().parent_path() / "Resources" / "native-fault-selftest-result.log";
		std::freopen(result.c_str(), "w", stdout);
		std::freopen(result.c_str(), "a", stderr);
		std::printf("pid=%d start=%.6f\n", getpid(), [[NSDate date] timeIntervalSince1970]);
		[NSApplication sharedApplication];
		NSWindow *window = [[NSWindow alloc] initWithContentRect:NSMakeRect(0, 0, 96, 96)
			styleMask:NSWindowStyleMaskTitled backing:NSBackingStoreBuffered defer:NO];
		NSView *view = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 96, 96)];
		[window setContentView:view];
		[window makeKeyAndOrderFront:nil];
		[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:0.05]];
		const NSRect backing = [view convertRectToBacking:view.bounds];
		const uint32_t drawable_width = static_cast<uint32_t>(backing.size.width);
		const uint32_t drawable_height = static_cast<uint32_t>(backing.size.height);
		if (!Require(drawable_width != 0 && drawable_height != 0, "borrowed view has no backing extent")) return 1;

		std::string error;
		World3DRuntimeOwner owner;
		if (!Require(owner.Initialise(argv[0], reinterpret_cast<uintptr_t>(view), {96, 96}, {drawable_width, drawable_height}, 71, error), error.c_str())) return 1;
		if (!Require(owner.SetActive(true, error), error.c_str())) return 1;
		if (!Require(!owner.ArmW02014OneShotFault({72, 1, 0x1234}, error), "wrong generation arm accepted")) return 1;
		if (!Require(!owner.ArmW02014OneShotFault({71, 2, 0x1234}, error), "wrong sequence arm accepted")) return 1;
		if (!Require(owner.ArmW02014OneShotFault({71, 1, 0x1234}, error), error.c_str())) return 1;
		if (!Require(!owner.ArmW02014OneShotFault({71, 1, 0x1234}, error), "one-shot replay arm accepted")) return 1;

		std::vector<uint8_t> pixels(static_cast<size_t>(drawable_width) * drawable_height * 4u, 0xffu);
		const World3DRuntimeOverlay overlay{pixels.data(), drawable_width, drawable_height, {0, 0, drawable_width, drawable_height}, 71};
		if (!Require(!owner.Present(overlay, error), "armed present unexpectedly succeeded")) return 1;
		World3DRuntimeW02014FailureWitness witness{};
		if (!Require(owner.GetLastW02014FailureWitness(witness, error), error.c_str())) return 1;
		if (!Require(witness.generation == 71 && witness.present_sequence == 1 && witness.token_digest == 0x1234 &&
			witness.render_one_frame_entered == 1 && witness.next_drawable_call_delta == 1 &&
			witness.next_drawable_returned_nil == 1 && witness.device_restored == 1 && witness.frame_aborted == 1 &&
			witness.complete == 1 && witness.device_registry_id_before != 0 && witness.device_registry_id_before == witness.device_registry_id_after,
			"native retained witness incomplete")) return 1;
		std::printf("witness generation=%llu sequence=%llu token=%llu entered=%u delta=%u nil=%u restored=%u aborted=%u complete=%u registry_before=%llu registry_after=%llu\n",
			static_cast<unsigned long long>(witness.generation), static_cast<unsigned long long>(witness.present_sequence), static_cast<unsigned long long>(witness.token_digest),
			witness.render_one_frame_entered, witness.next_drawable_call_delta, witness.next_drawable_returned_nil, witness.device_restored, witness.frame_aborted, witness.complete,
			static_cast<unsigned long long>(witness.device_registry_id_before), static_cast<unsigned long long>(witness.device_registry_id_after));
		std::printf("W02-014 native fault selftest passed: Metal nextDrawable returned nil and device was restored\n");
		return 0;
	}
}
