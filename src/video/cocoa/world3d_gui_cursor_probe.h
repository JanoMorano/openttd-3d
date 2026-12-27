/* Platform-neutral W02-011 physical cursor probe contract. */
#ifndef WORLD3D_GUI_CURSOR_PROBE_H
#define WORLD3D_GUI_CURSOR_PROBE_H

#include "world3d_gui_frame_capture.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct World3DGuiCursorFrame {
	uint32_t width;
	uint32_t height;
	uint32_t pitch;
	uint32_t bytes_per_pixel;
	uint64_t payload_hash;
	uint64_t padding_hash;
	std::vector<uint8_t> bgra;
};

struct World3DGuiCursorProbeValidation {
	bool before_valid;
	bool after_valid;
	bool expected_origin;
	bool before_cursor_hidden;
	bool after_cursor_visible;
	bool cursor_rect_exact;
	bool changed_only_inside_cursor_rect;
	bool padding_identical;
	bool source_alpha_composited;
	bool same_borrowed_adapter;
};

struct World3DGuiCursorProbeFixture {
	World3DGuiCursorFrame before;
	World3DGuiCursorFrame after;
	World3DGuiCaptureRect cursor_rect;
	int32_t cursor_hotspot_x;
	int32_t cursor_hotspot_y;
	bool before_cursor_visible;
	bool after_cursor_visible;
	uint64_t before_adapter_view;
	uint64_t before_adapter_generation;
	uint64_t after_adapter_view;
	uint64_t after_adapter_generation;
	uint64_t paint_adapter_view;
	uint64_t before_host_view_identity;
	uint64_t after_host_view_identity;
	uint64_t host_view_identity;
	uint64_t host_view_generation;
	uint32_t host_window_count;
	uint32_t logical_width;
	uint32_t logical_height;
	uint32_t drawable_width;
	uint32_t drawable_height;
	std::string origin_filename;
	std::array<uint8_t, 4> grfid;
	std::array<uint8_t, 16> production_data_section_md5;
	std::string event_path_claim;
	World3DGuiCursorProbeValidation validation;
};

class World3DGuiCursorProbe {
public:
	bool CaptureBefore(const uint8_t *bgra, uint32_t width, uint32_t height, uint32_t pitch, World3DGuiCaptureRect cursor_rect, bool cursor_visible, uint64_t adapter_view, uint64_t adapter_generation, uint64_t host_view_identity, std::string origin_filename, std::array<uint8_t, 4> grfid, std::array<uint8_t, 16> production_data_section_md5);
	bool CaptureAfter(const uint8_t *bgra, uint32_t width, uint32_t height, uint32_t pitch, World3DGuiCaptureRect cursor_rect, bool cursor_visible, uint64_t adapter_view, uint64_t adapter_generation, uint64_t host_view_identity);
	bool Finalize(uint64_t paint_adapter_view, uint64_t host_view_identity, uint64_t host_view_generation, uint32_t host_window_count, uint32_t logical_width, uint32_t logical_height, uint32_t drawable_width, uint32_t drawable_height);

	bool NeedsCapture() const;
	bool IsReadyToWrite() const;
	const World3DGuiCursorProbeFixture &GetFixture() const { return this->fixture; }

private:
	enum class State : uint8_t { NeedBefore, NeedAfter, ReadyToWrite, Complete, Failed };
	World3DGuiCursorProbeFixture fixture{};
	State state = State::NeedBefore;
};

bool IsWorld3DGuiCursorProbeEnabled();
World3DGuiCursorProbe &GetWorld3DGuiCursorProbe();
bool ValidateWorld3DGuiCursorProbeFixture(const World3DGuiCursorProbeFixture &fixture);
bool IsValidWorld3DGuiCursorProbeFixture(const World3DGuiCursorProbeFixture &fixture);
bool WriteWorld3DGuiCursorProbeFixture(const std::string &path, const World3DGuiCursorProbeFixture &fixture);
bool ReadWorld3DGuiCursorProbeFixture(const std::string &path, World3DGuiCursorProbeFixture &fixture);

#endif
