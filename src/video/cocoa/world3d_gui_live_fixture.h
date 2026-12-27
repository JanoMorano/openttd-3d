/* Platform-neutral W02-011 live GUI-frame fixture contract. */
#ifndef WORLD3D_GUI_LIVE_FIXTURE_H
#define WORLD3D_GUI_LIVE_FIXTURE_H

#include "world3d_gui_frame_capture.h"

#include <cstdint>
#include <string>
#include <string_view>

struct World3DGuiLiveFixtureValidation {
	bool baseline_valid;
	bool baseline_full_frame;
	bool update_valid;
	bool update_partial_frame;
	bool metadata_equal;
	bool host_view_stable;
	bool window_count_grew;
	bool changed_inside_dirty;
	bool unchanged_outside_dirty;
	bool padding_identical;
	bool dirty_transition_valid;
};

struct World3DGuiLiveFixture {
	World3DGuiFrameCapture baseline;
	World3DGuiFrameCapture update;
	uint64_t host_view_identity;
	uint64_t update_host_view_identity;
	uint32_t pre_update_gui_window_count;
	uint32_t post_update_gui_window_count;
	uint32_t baseline_host_window_count;
	uint32_t update_host_window_count;
	std::string event_path_claim;
	World3DGuiLiveFixtureValidation validation;
};

enum class World3DGuiLiveFixtureState : uint8_t {
	NeedBaseline,
	BaselineStabilizing,
	BaselineReady,
	BaselineCaptured,
	BaselineQuiescing,
	BaselineReadyForUpdate,
	NeedUpdate,
	Complete,
	Failed,
};

class World3DGuiLiveFixtureProbe {
public:
	bool BeginBaselineStabilization();
	bool ArmBaselineCapture();
	bool CaptureBaseline(const World3DGuiFrameCapture &baseline, uint64_t host_view_identity, uint32_t host_window_count);
	bool BeginBaselineQuiescence();
	bool ArmGuiUpdate(uint32_t pre_update_gui_window_count, uint32_t post_update_gui_window_count);
	bool CaptureUpdate(const World3DGuiFrameCapture &update, uint64_t host_view_identity, uint32_t host_window_count);
	void Tick();
	bool HasTimedOut(uint32_t max_ticks) const;

	World3DGuiLiveFixtureState GetState() const { return this->state; }
	uint32_t GetPhaseTickCount() const { return this->phase_tick_count; }
	const World3DGuiLiveFixture &GetFixture() const { return this->fixture; }

private:
	World3DGuiLiveFixture fixture{};
	World3DGuiLiveFixtureState state = World3DGuiLiveFixtureState::NeedBaseline;
	uint32_t phase_tick_count = 0;
};

World3DGuiLiveFixtureValidation ValidateWorld3DGuiLiveFixture(const World3DGuiLiveFixture &fixture);
bool IsValidWorld3DGuiLiveFixture(const World3DGuiLiveFixture &fixture);
bool IsWorld3DGuiLiveFixtureProbeEnabled();
World3DGuiLiveFixtureProbe &GetWorld3DGuiLiveFixtureProbe();
[[noreturn]] void FailWorld3DGuiCaptureProbe(std::string_view diagnostic);
bool WriteWorld3DGuiLiveFixture(const std::string &path, const World3DGuiLiveFixture &fixture);
bool ReadWorld3DGuiLiveFixture(const std::string &path, World3DGuiLiveFixture &fixture);

#endif
