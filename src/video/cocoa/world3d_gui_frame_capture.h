/* Platform-neutral test seam for the W02-011 Cocoa GUI frame capture. */
#ifndef WORLD3D_GUI_FRAME_CAPTURE_H
#define WORLD3D_GUI_FRAME_CAPTURE_H

#include <cstddef>
#include <cstdint>
#include <vector>

struct World3DGuiCaptureRect {
	int left;
	int top;
	int right;
	int bottom;
};

struct World3DGuiFrameCaptureInput {
	const uint8_t *bgra;
	uint32_t width;
	uint32_t height;
	uint32_t pitch;
	uint32_t bytes_per_pixel;
	uint32_t logical_width;
	uint32_t logical_height;
	uint32_t drawable_width;
	uint32_t drawable_height;
	uint64_t view_generation;
	World3DGuiCaptureRect dirty;
	bool full_frame;
};

struct World3DGuiFrameCapture {
	uint32_t width;
	uint32_t height;
	uint32_t pitch;
	uint32_t bytes_per_pixel;
	uint32_t logical_width;
	uint32_t logical_height;
	uint32_t drawable_width;
	uint32_t drawable_height;
	uint64_t view_generation;
	World3DGuiCaptureRect dirty;
	bool full_frame;
	uint64_t payload_hash;
	uint64_t padding_hash;
	std::vector<uint8_t> bgra;
};

bool CaptureWorld3DGuiFrame(const World3DGuiFrameCaptureInput &input, World3DGuiFrameCapture &capture);
/** Validates and takes the exact owned input allocation instead of copying it. */
bool CaptureWorld3DGuiFrame(const World3DGuiFrameCaptureInput &input, World3DGuiFrameCapture &capture, std::vector<uint8_t> &&owned);
bool ValidateWorld3DGuiFrameCapture(const World3DGuiFrameCapture &capture);
/** Validate a bounded live input before taking ownership; no stored hash exists yet. */
bool ValidateWorld3DGuiFrameCaptureInput(const World3DGuiFrameCaptureInput &input, size_t bytes);
bool StampWorld3DGuiFramePaddingSentinel(uint8_t *bgra, uint32_t width, uint32_t height, uint32_t pitch, uint32_t bytes_per_pixel);
bool ValidateWorld3DGuiDirtyTransition(const World3DGuiFrameCapture &before, const World3DGuiFrameCapture &after);

#endif
