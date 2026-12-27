#include "../stdafx.h"
#include "../video/cocoa/world3d_lifecycle_focus_probe_validation.h"

#include "../3rdparty/catch2/catch.hpp"

TEST_CASE("W02-013/014 lifecycle-focus admission and frame rejection")
{
	World3DLifecycleFocusAdmission admission{true, true, true, true, true, true, true};
	CHECK(IsWorld3DLifecycleFocusAdmissionValid(admission));
	admission.output_descendant = false;
	CHECK_FALSE(IsWorld3DLifecycleFocusAdmissionValid(admission));
	World3DLifecycleFocusFrame zero{};
	CHECK(IsWorld3DLifecycleFocusFrameValid(zero));
	zero.presented = true;
	CHECK_FALSE(IsWorld3DLifecycleFocusFrameValid(zero));

	World3DLifecycleFocusFrame restored{7, 7, 800, 600, 1600, 1200, true, false, true, true, true, true};
	CHECK(IsWorld3DLifecycleFocusFrameValid(restored));
	restored.overlay_generation = 6;
	CHECK_FALSE(IsWorld3DLifecycleFocusFrameValid(restored));
	CHECK(ParseWorld3DLifecycleFocusPhase("focus") == World3DLifecycleFocusPhase::Focus);
	CHECK(ParseWorld3DLifecycleFocusPhase("wrong") == World3DLifecycleFocusPhase::Disabled);
	World3DLifecycleFocusWindowCensus census{1, 1, 0, 0, 42, 42};
	CHECK(IsWorld3DLifecycleFocusWindowCensusValid(census));
	census.cg_ogre_windows = 1;
	CHECK_FALSE(IsWorld3DLifecycleFocusWindowCensusValid(census));
	World3DLifecycleFocusW02014NativeFailureWitness native{7, 9, 11, 13, 13, 1, 1, 1, 1, 1, 1};
	CHECK(IsWorld3DLifecycleFocusW02014NativeFailureWitnessComplete(native));
	native.device_registry_id_after = 14;
	CHECK_FALSE(IsWorld3DLifecycleFocusW02014NativeFailureWitnessComplete(native));
	native.device_registry_id_after = 13;
	native.complete = 0;
	CHECK_FALSE(IsWorld3DLifecycleFocusW02014NativeFailureWitnessComplete(native));

	World3DLifecycleFocusRun recoverable{};
	CHECK(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::Admitted));
	for (uint32_t cycle = 0; cycle < 75; cycle++) {
		CHECK(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::ViewportPoint));
		CHECK(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::ArmRequested));
		CHECK(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::Dragged));
		CHECK(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::Locked));
		CHECK(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::Captured));
		CHECK(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::Cause));
		CHECK(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::Released));
		CHECK_FALSE(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::Failure));
		CHECK(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::MouseUpDispatched));
		CHECK(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::CursorRoundTrip));
		CHECK(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::KeyDispatched));
	}
	CHECK(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::Terminal));
	CHECK_FALSE(AdvanceWorld3DLifecycleFocusRun(recoverable, World3DLifecycleFocusStep::Terminal));

	World3DLifecycleFocusRun failure{World3DLifecycleFocusRunKind::RendererFailureOne};
	CHECK(AdvanceWorld3DLifecycleFocusRun(failure, World3DLifecycleFocusStep::Admitted));
	for (auto step : {World3DLifecycleFocusStep::ViewportPoint, World3DLifecycleFocusStep::ArmRequested, World3DLifecycleFocusStep::Dragged, World3DLifecycleFocusStep::Locked, World3DLifecycleFocusStep::Captured, World3DLifecycleFocusStep::Cause, World3DLifecycleFocusStep::Released}) CHECK(AdvanceWorld3DLifecycleFocusRun(failure, step));
	CHECK_FALSE(AdvanceWorld3DLifecycleFocusRun(failure, World3DLifecycleFocusStep::MouseUpDispatched));
	CHECK(AdvanceWorld3DLifecycleFocusRun(failure, World3DLifecycleFocusStep::Failure));
	for (auto step : {World3DLifecycleFocusStep::MouseUpDispatched, World3DLifecycleFocusStep::CursorRoundTrip, World3DLifecycleFocusStep::KeyDispatched}) CHECK(AdvanceWorld3DLifecycleFocusRun(failure, step));
	CHECK_FALSE(AdvanceWorld3DLifecycleFocusRun(failure, World3DLifecycleFocusStep::Terminal));
	CHECK(AdvanceWorld3DLifecycleFocusRun(failure, World3DLifecycleFocusStep::Terminal, true));
}

TEST_CASE("W02-014 Lifecycle focus PID accepts only the LaunchServices self token")
{
	uint64_t bound_pid = 0;
	CHECK(ResolveWorld3DLifecycleFocusPid("self", 42, bound_pid));
	CHECK(bound_pid == 42);
	CHECK_FALSE(ResolveWorld3DLifecycleFocusPid("", 42, bound_pid));
	CHECK_FALSE(ResolveWorld3DLifecycleFocusPid("other", 42, bound_pid));
	CHECK_FALSE(ResolveWorld3DLifecycleFocusPid("42", 42, bound_pid));
	CHECK_FALSE(ResolveWorld3DLifecycleFocusPid("self", 0, bound_pid));
}

TEST_CASE("W02-014 focus admission requires a bound Ctrl+F3 inactive-to-active keyDown")
{
	CHECK(IsWorld3DLifecycleFocusAdmissionKeyDownValid(true, false, true, 42, 42, 7, 123, "nonce-0123456789", "run-id-0123456789"));
	CHECK_FALSE(IsWorld3DLifecycleFocusAdmissionKeyDownValid(false, false, true, 42, 42, 7, 123, "nonce-0123456789", "run-id-0123456789"));
	CHECK_FALSE(IsWorld3DLifecycleFocusAdmissionKeyDownValid(true, true, true, 42, 42, 7, 123, "nonce-0123456789", "run-id-0123456789"));
	CHECK_FALSE(IsWorld3DLifecycleFocusAdmissionKeyDownValid(true, false, false, 42, 42, 7, 123, "nonce-0123456789", "run-id-0123456789"));
	CHECK_FALSE(IsWorld3DLifecycleFocusAdmissionKeyDownValid(true, false, true, 43, 42, 7, 123, "nonce-0123456789", "run-id-0123456789"));
	CHECK_FALSE(IsWorld3DLifecycleFocusAdmissionKeyDownValid(true, false, true, 42, 42, 0, 123, "nonce-0123456789", "run-id-0123456789"));
	CHECK_FALSE(IsWorld3DLifecycleFocusAdmissionKeyDownValid(true, false, true, 42, 42, 7, 0, "nonce-0123456789", "run-id-0123456789"));
	CHECK_FALSE(IsWorld3DLifecycleFocusAdmissionKeyDownValid(true, false, true, 42, 42, 7, 123, "short", "run-id-0123456789"));
	CHECK_FALSE(IsWorld3DLifecycleFocusAdmissionKeyDownValid(true, false, true, 42, 42, 7, 123, "nonce-0123456789", "short"));
}

TEST_CASE("W02-014 failure evidence preserves bounded sanitized detail")
{
	CHECK(SanitizeWorld3DLifecycleFocusFailureReason("Cocoa World3D overlay presentation failed") == "Cocoa World3D overlay presentation failed");
	CHECK(SanitizeWorld3DLifecycleFocusFailureReason("bad\nreason") == "bad?reason");
	CHECK(SanitizeWorld3DLifecycleFocusFailureReason("") == "unspecified");
	const std::string diagnostic = "candidate bridge present witness rejected: mask=0x000007ff before={generation=18446744073709551615 sequence=18446744073709551615 counts=4294967295/4294967295/4294967295/4294967295/4294967295/4294967295 identities=18446744073709551615/18446744073709551615/18446744073709551615/18446744073709551615/18446744073709551615/18446744073709551615/18446744073709551615} after={generation=18446744073709551615 sequence=18446744073709551615 counts=4294967295/4294967295/4294967295/4294967295/4294967295/4294967295 identities=18446744073709551615/18446744073709551615/18446744073709551615/18446744073709551615/18446744073709551615/18446744073709551615/18446744073709551615}";
	CHECK(diagnostic.size() <= kWorld3DLifecycleFocusMaximumFailureReasonBytes);
	CHECK(SanitizeWorld3DLifecycleFocusFailureReason(diagnostic) == diagnostic);
	const std::string worst_case(1163, 'x');
	CHECK(SanitizeWorld3DLifecycleFocusFailureReason(worst_case) == worst_case);
	CHECK(SanitizeWorld3DLifecycleFocusFailureReason(std::string(kWorld3DLifecycleFocusMaximumFailureReasonBytes + 1, 'x')).size() == kWorld3DLifecycleFocusMaximumFailureReasonBytes);
}

TEST_CASE("W02-014 renderer host presentation gate rejects hidden or detached hosts")
{
	CHECK(IsWorld3DRendererHostPresentationReady(true, true, false));
	CHECK_FALSE(IsWorld3DRendererHostPresentationReady(false, true, false));
	CHECK_FALSE(IsWorld3DRendererHostPresentationReady(true, false, false));
	CHECK_FALSE(IsWorld3DRendererHostPresentationReady(true, true, true));
}

TEST_CASE("W03-017 renderer host geometry gate rejects a host that does not cover its view")
{
	CHECK(DoesWorld3DRendererHostCoverView(0.0, 0.0, 800.0, 600.0, 800.0, 600.0));
	/* The defect this gate catches: the host built from the window's content
	 * rectangle in screen coordinates keeps its size but sits off the view. */
	CHECK_FALSE(DoesWorld3DRendererHostCoverView(1280.0, 942.0, 800.0, 600.0, 800.0, 600.0));
	CHECK_FALSE(DoesWorld3DRendererHostCoverView(0.0, 1.0, 800.0, 600.0, 800.0, 600.0));
	CHECK_FALSE(DoesWorld3DRendererHostCoverView(0.0, 0.0, 800.0, 599.0, 800.0, 600.0));
	CHECK_FALSE(DoesWorld3DRendererHostCoverView(0.0, 0.0, 801.0, 600.0, 800.0, 600.0));
	CHECK_FALSE(DoesWorld3DRendererHostCoverView(0.0, 0.0, 0.0, 0.0, 0.0, 0.0));
}

TEST_CASE("W02-014 renderer failure records pointer-capture release outcome")
{
	CHECK(std::string(World3DLifecycleFocusUnexpectedRendererFailureCode(true)) == "unexpected-renderer-failure");
	CHECK(std::string(World3DLifecycleFocusUnexpectedRendererFailureCode(false)) == "unexpected-renderer-failure-capture-release");
}

TEST_CASE("W02-014 native-fault arm request is schema-2 exact and process bound")
{
	World3DLifecycleFocusW02014ArmRequest request{2, 42, 123, 7, "W02-014", "arm-native-metal-next-drawable", "nonce", "run-id", "42:123"};
	CHECK(IsWorld3DLifecycleFocusW02014ArmRequestValid(request, "nonce", "run-id", 42, 123, 7));
	request.schema_version = 1;
	CHECK_FALSE(IsWorld3DLifecycleFocusW02014ArmRequestValid(request, "nonce", "run-id", 42, 123, 7));
	request.schema_version = 2;
	request.process_run_id = "other-run";
	CHECK_FALSE(IsWorld3DLifecycleFocusW02014ArmRequestValid(request, "nonce", "run-id", 42, 123, 7));
	request.process_run_id = "run-id";
	request.pid = 43;
	CHECK_FALSE(IsWorld3DLifecycleFocusW02014ArmRequestValid(request, "nonce", "run-id", 42, 123, 7));
	request.pid = 42;
	request.process_identity = "43:123";
	CHECK_FALSE(IsWorld3DLifecycleFocusW02014ArmRequestValid(request, "nonce", "run-id", 42, 123, 7));
	request.process_identity = "42:123";
	request.window_number = 8;
	CHECK_FALSE(IsWorld3DLifecycleFocusW02014ArmRequestValid(request, "nonce", "run-id", 42, 123, 7));

	const std::string valid = R"({"schema_version":2,"task":"W02-014","action":"arm-native-metal-next-drawable","nonce":"nonce","process_run_id":"run-id","pid":42,"process_start_time_ns":123,"process_identity":"42:123","window_number":7})";
	CHECK(HasExactWorld3DLifecycleFocusW02014ArmRequestKeys(valid));
	CHECK_FALSE(HasExactWorld3DLifecycleFocusW02014ArmRequestKeys(valid.substr(0, valid.size() - 1)));
	CHECK_FALSE(HasExactWorld3DLifecycleFocusW02014ArmRequestKeys(R"({"schema_version":2,"task":"W02-014","action":"arm-native-metal-next-drawable","nonce":"nonce","process_run_id":"run-id","pid":42,"process_start_time_ns":123,"process_identity":"42:123"})"));
	CHECK_FALSE(HasExactWorld3DLifecycleFocusW02014ArmRequestKeys(R"({"schema_version":2,"task":"W02-014","action":"arm-native-metal-next-drawable","nonce":"nonce","process_run_id":"run-id","pid":42,"process_start_time_ns":123,"process_identity":"42:123","window_number":7,"reason":"forged"})"));
	CHECK_FALSE(HasExactWorld3DLifecycleFocusW02014ArmRequestKeys(R"({"schema_version":2,"schema_version":2,"task":"W02-014","action":"arm-native-metal-next-drawable","nonce":"nonce","process_run_id":"run-id","pid":42,"process_start_time_ns":123,"process_identity":"42:123","window_number":7})"));
}

TEST_CASE("W02-014 Escape and Ctrl+F3 callback release precedes the following F1")
{
	for (const char *cause : {"escape", "mode-exit"}) {
		CAPTURE(cause);
		World3DLifecycleFocusRun run{};
		CHECK(AdvanceWorld3DLifecycleFocusRun(run, World3DLifecycleFocusStep::Admitted));
		CHECK(AdvanceWorld3DLifecycleFocusRun(run, World3DLifecycleFocusStep::ViewportPoint));
		CHECK(AdvanceWorld3DLifecycleFocusRun(run, World3DLifecycleFocusStep::ArmRequested));
		CHECK(AdvanceWorld3DLifecycleFocusRun(run, World3DLifecycleFocusStep::Dragged));
		CHECK(AdvanceWorld3DLifecycleFocusRun(run, World3DLifecycleFocusStep::Locked));
		CHECK(AdvanceWorld3DLifecycleFocusRun(run, World3DLifecycleFocusStep::Captured));
		/* HandleKeypress(Escape/Ctrl+F3) releases capture before a later F1. */
		CHECK(AdvanceWorld3DLifecycleFocusRun(run, World3DLifecycleFocusStep::Cause));
		CHECK(AdvanceWorld3DLifecycleFocusRun(run, World3DLifecycleFocusStep::Released));
		CHECK(AdvanceWorld3DLifecycleFocusRun(run, World3DLifecycleFocusStep::MouseUpDispatched));
		CHECK(AdvanceWorld3DLifecycleFocusRun(run, World3DLifecycleFocusStep::CursorRoundTrip));
		CHECK(AdvanceWorld3DLifecycleFocusRun(run, World3DLifecycleFocusStep::KeyDispatched));
	}
}
