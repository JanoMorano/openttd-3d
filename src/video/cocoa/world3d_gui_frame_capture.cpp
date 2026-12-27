/* Platform-neutral test seam for the W02-011 Cocoa GUI frame capture. */
#include "world3d_gui_frame_capture.h"

#include <algorithm>
#include <limits>

namespace {

uint64_t HashBytes(const uint8_t *data, size_t size)
{
	uint64_t hash = 1469598103934665603ULL;
	for (size_t i = 0; i < size; ++i) hash = (hash ^ data[i]) * 1099511628211ULL;
	return hash;
}

uint64_t HashPadding(const World3DGuiFrameCapture &capture)
{
	uint64_t hash = 1469598103934665603ULL;
	for (uint32_t y = 0; y < capture.height; ++y) {
		const auto offset = (static_cast<size_t>(y) * capture.pitch + capture.width) * 4u;
		hash = (hash ^ HashBytes(capture.bgra.data() + offset, static_cast<size_t>(capture.pitch - capture.width) * 4u)) * 1099511628211ULL;
	}
	return hash;
}

uint8_t PaddingSentinel(uint32_t row, uint32_t pixel, uint32_t byte)
{
	return static_cast<uint8_t>(0xA5u ^ (row * 29u) ^ (pixel * 17u) ^ (byte * 11u));
}

bool HasPaddingSentinel(const uint8_t *bgra, uint32_t width, uint32_t height, uint32_t pitch)
{
	for (uint32_t y = 0; y < height; ++y) for (uint32_t x = width; x < pitch; ++x) for (uint32_t byte = 0; byte < 4; ++byte) {
		if (bgra[(static_cast<size_t>(y) * pitch + x) * 4u + byte] != PaddingSentinel(y, x, byte)) return false;
	}
	return true;
}

bool ValidMetadata(const World3DGuiFrameCapture &capture)
{
	if (capture.width == 0 || capture.height == 0 || capture.pitch < capture.width || capture.bytes_per_pixel != 4 || capture.logical_width == 0 || capture.logical_height == 0 || capture.drawable_width == 0 || capture.drawable_height == 0 || capture.view_generation == 0) return false;
	if (capture.dirty.left < 0 || capture.dirty.top < 0 || capture.dirty.left >= capture.dirty.right || capture.dirty.top >= capture.dirty.bottom || capture.dirty.right > static_cast<int>(capture.width) || capture.dirty.bottom > static_cast<int>(capture.height)) return false;
	if (capture.full_frame != (capture.dirty.left == 0 && capture.dirty.top == 0 && capture.dirty.right == static_cast<int>(capture.width) && capture.dirty.bottom == static_cast<int>(capture.height))) return false;
	if (capture.pitch > std::numeric_limits<size_t>::max() / capture.height / 4u) return false;
	return true;
}

bool Valid(const World3DGuiFrameCapture &capture)
{
	return ValidMetadata(capture) && capture.bgra.size() == static_cast<size_t>(capture.pitch) * capture.height * 4u && HasPaddingSentinel(capture.bgra.data(), capture.width, capture.height, capture.pitch);
}

} // namespace

bool CaptureWorld3DGuiFrame(const World3DGuiFrameCaptureInput &input, World3DGuiFrameCapture &capture)
{
	if (input.bgra == nullptr) return false;
	capture = {input.width, input.height, input.pitch, input.bytes_per_pixel, input.logical_width, input.logical_height, input.drawable_width, input.drawable_height, input.view_generation, input.dirty, input.full_frame, 0, 0, {}};
	if (!ValidMetadata(capture)) return false;
	if (!HasPaddingSentinel(input.bgra, input.width, input.height, input.pitch)) return false;
	capture.bgra.assign(input.bgra, input.bgra + static_cast<size_t>(input.pitch) * input.height * 4u);
	capture.payload_hash = HashBytes(capture.bgra.data(), capture.bgra.size());
	capture.padding_hash = HashPadding(capture);
	return ValidateWorld3DGuiFrameCapture(capture);
}

bool CaptureWorld3DGuiFrame(const World3DGuiFrameCaptureInput &input, World3DGuiFrameCapture &capture, std::vector<uint8_t> &&owned)
{
	World3DGuiFrameCapture candidate{input.width, input.height, input.pitch, input.bytes_per_pixel, input.logical_width, input.logical_height, input.drawable_width, input.drawable_height, input.view_generation, input.dirty, input.full_frame, 0, 0, {}};
	if (!ValidMetadata(candidate) || input.bgra != owned.data() || owned.size() != static_cast<size_t>(input.pitch) * input.height * 4u) return false;
	if (!HasPaddingSentinel(owned.data(), input.width, input.height, input.pitch)) return false;
	candidate.bgra = std::move(owned);
	candidate.payload_hash = HashBytes(candidate.bgra.data(), candidate.bgra.size());
	candidate.padding_hash = HashPadding(candidate);
	if (!ValidateWorld3DGuiFrameCapture(candidate)) return false;
	capture = std::move(candidate);
	return true;
}

bool ValidateWorld3DGuiFrameCapture(const World3DGuiFrameCapture &capture)
{
	return Valid(capture) && capture.payload_hash == HashBytes(capture.bgra.data(), capture.bgra.size()) && capture.padding_hash == HashPadding(capture);
}

bool ValidateWorld3DGuiFrameCaptureInput(const World3DGuiFrameCaptureInput &input, size_t bytes)
{
	const World3DGuiFrameCapture metadata{input.width, input.height, input.pitch, input.bytes_per_pixel, input.logical_width, input.logical_height, input.drawable_width, input.drawable_height, input.view_generation, input.dirty, input.full_frame, 0, 0, {}};
	return input.bgra != nullptr && ValidMetadata(metadata) && bytes == static_cast<size_t>(input.pitch) * input.height * 4u && HasPaddingSentinel(input.bgra, input.width, input.height, input.pitch);
}

bool StampWorld3DGuiFramePaddingSentinel(uint8_t *bgra, uint32_t width, uint32_t height, uint32_t pitch, uint32_t bytes_per_pixel)
{
	if (bgra == nullptr || width == 0 || height == 0 || pitch < width || bytes_per_pixel != 4) return false;
	if (pitch > std::numeric_limits<size_t>::max() / height / 4u) return false;
	for (uint32_t y = 0; y < height; ++y) for (uint32_t x = width; x < pitch; ++x) for (uint32_t byte = 0; byte < 4; ++byte) bgra[(static_cast<size_t>(y) * pitch + x) * 4u + byte] = PaddingSentinel(y, x, byte);
	return true;
}

bool ValidateWorld3DGuiDirtyTransition(const World3DGuiFrameCapture &before, const World3DGuiFrameCapture &after)
{
	if (!ValidateWorld3DGuiFrameCapture(before) || !ValidateWorld3DGuiFrameCapture(after) || after.full_frame) return false;
	if (before.width != after.width || before.height != after.height || before.pitch != after.pitch || before.bytes_per_pixel != after.bytes_per_pixel || before.logical_width != after.logical_width || before.logical_height != after.logical_height || before.drawable_width != after.drawable_width || before.drawable_height != after.drawable_height || before.view_generation != after.view_generation) return false;
	bool changed_inside = false;
	for (uint32_t y = 0; y < after.height; ++y) for (uint32_t x = 0; x < after.width; ++x) {
		const auto offset = (static_cast<size_t>(y) * after.pitch + x) * 4u;
		const bool changed = !std::equal(before.bgra.begin() + offset, before.bgra.begin() + offset + 4u, after.bgra.begin() + offset);
		const bool inside = x >= static_cast<uint32_t>(after.dirty.left) && x < static_cast<uint32_t>(after.dirty.right) && y >= static_cast<uint32_t>(after.dirty.top) && y < static_cast<uint32_t>(after.dirty.bottom);
		if (changed && !inside) return false;
		changed_inside = changed_inside || changed;
	}
	for (uint32_t y = 0; y < after.height; ++y) {
		const auto offset = (static_cast<size_t>(y) * after.pitch + after.width) * 4u;
		if (!std::equal(before.bgra.begin() + offset, before.bgra.begin() + offset + static_cast<size_t>(after.pitch - after.width) * 4u, after.bgra.begin() + offset)) return false;
	}
	return changed_inside;
}
