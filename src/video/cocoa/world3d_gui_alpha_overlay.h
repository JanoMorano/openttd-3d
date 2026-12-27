/* Platform-neutral W02-011 admission-only paired-matte overlay contract. */
#ifndef WORLD3D_GUI_ALPHA_OVERLAY_H
#define WORLD3D_GUI_ALPHA_OVERLAY_H

#include "world3d_gui_frame_capture.h"

#include <array>

constexpr uint32_t WORLD3D_GUI_ALPHA_OVERLAY_MAX_ALPHA_CANDIDATES = 5;
constexpr size_t WORLD3D_GUI_ALPHA_OVERLAY_MATTE_LUT_BYTES = 256u * 256u * 256u * sizeof(uint16_t);

/* The output is premultiplied sRGB RGBA8 for this W02 admission probe only.
 * It deliberately does not define the production colour-space policy; that is
 * owned by W05/W26. */
struct World3DGuiAlphaOverlay {
	uint32_t width = 0, height = 0, pitch = 0;
	World3DGuiCaptureRect dirty{};
	uint64_t generation = 0;
	std::vector<uint8_t> black_bgra;
	std::vector<uint8_t> white_bgra;
	std::vector<uint8_t> premultiplied_rgba;
	uint8_t max_matte_residual = 0;
	std::array<uint32_t, 256> alpha_histogram{};
	uint64_t block_probes = 0; ///< Actual reconstruction block classifications, for bounded-work diagnostics.
	uint32_t matte_width = 0, matte_height = 0, matte_pitch = 0; ///< Zero means mattes share the output extent; otherwise original GUI canvas.
	bool black_reused_as_rgba = false; ///< Runtime validates black first, then consumes its allocation as output.
};

/* Converts exact OpenTTD 32bpp ComposeColourRGBA black/white mattes. Both
 * sources are pitched BGRA8 with untouched row padding. */
bool ReconstructWorld3DGuiAlphaOverlay(World3DGuiFrameCapture black, World3DGuiFrameCapture white, World3DGuiAlphaOverlay &overlay);
/** Fresh observer-owned mattes: validate bounds/padding before moving, without artifact self-hashes. */
bool ReconstructWorld3DGuiAlphaOverlay(const World3DGuiFrameCaptureInput &input, std::vector<uint8_t> &&black, std::vector<uint8_t> &&white, World3DGuiAlphaOverlay &overlay, std::vector<uint8_t> &&recycled_rgba = {}, bool reuse_black_as_rgba = false);
bool ValidateWorld3DGuiAlphaOverlay(const World3DGuiAlphaOverlay &overlay);

#endif
