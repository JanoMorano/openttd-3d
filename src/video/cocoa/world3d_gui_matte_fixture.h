/* Platform-neutral W02-011 single-pass matte fixture. */
#ifndef WORLD3D_GUI_MATTE_FIXTURE_H
#define WORLD3D_GUI_MATTE_FIXTURE_H

#include "world3d_gui_alpha_overlay.h"
#include "world3d_gui_matte_observer.h"

#include <string>

struct World3DGuiMatteFixtureMetadata {
	uint64_t host_view_identity = 0;
	uint64_t generation = 0;
	uint32_t host_window_count = 0;
	uint32_t logical_width = 0, logical_height = 0;
	uint32_t drawable_width = 0, drawable_height = 0;
	bool caller_is_main_thread = false;
};

struct World3DGuiMatteFixture {
	World3DGuiFrameCapture black;
	World3DGuiFrameCapture white;
	World3DGuiAlphaOverlay overlay;
	uint64_t screen_before_hash = 0;
	uint64_t screen_after_hash = 0;
	uint64_t host_view_identity = 0;
	uint64_t generation = 0;
	uint32_t host_window_count = 0;
	uint32_t window_count = 0;
	uint32_t help_window_count = 0;
	World3DGuiCaptureRect help_rect{};
	World3DGuiCaptureRect viewport_rect{};
	World3DGuiCaptureRect cursor_rect{};
	uint32_t mirrored_operations = 0;
	uint32_t rejected_operations = 0;
	bool screen_padding_unchanged = false;
	bool viewport_transparent = false;
	bool help_has_opaque = false;
	bool help_has_partial = false;
	bool cursor_has_partial = false;
	bool cursor_composites_without_halo = false;
	bool artifact_valid = false;
};

bool IsWorld3DGuiMatteFixtureProbeEnabled();
bool SetWorld3DGuiMatteFixtureMetadata(const World3DGuiMatteFixtureMetadata &metadata);
bool BeginWorld3DGuiMatteFixture(Blitter *blitter, uint8_t *screen_bgra, uint32_t width, uint32_t height, uint32_t pitch, uint32_t window_count, uint32_t help_window_count, World3DGuiCaptureRect help_rect, World3DGuiCaptureRect viewport_rect);
bool SetWorld3DGuiMatteFixtureCursorRect(World3DGuiCaptureRect cursor_rect);
bool EndWorld3DGuiMatteFixture(uint8_t *screen_bgra);
bool IsWorld3DGuiMatteFixtureActive();
bool IsWorld3DGuiMatteFixtureReady();
const World3DGuiMatteFixture &GetWorld3DGuiMatteFixture();
bool ValidateWorld3DGuiMatteFixture(const World3DGuiMatteFixture &fixture);
bool WriteWorld3DGuiMatteFixture(const std::string &path, const World3DGuiMatteFixture &fixture);
bool ReadWorld3DGuiMatteFixture(const std::string &path, World3DGuiMatteFixture &fixture);

#endif /* WORLD3D_GUI_MATTE_FIXTURE_H */
