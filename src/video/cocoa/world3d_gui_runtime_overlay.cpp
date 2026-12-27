/* Platform-neutral W02-015 paired-matte runtime overlay collector. */
#include "world3d_gui_runtime_overlay.h"
#include "../../world3d/backend/coordinates.h"
#include "../../blitter/base.hpp"
#include "../../gfx_type.h"

#include <algorithm>
#include <limits>

namespace {
/* The two owned mattes move through validation into the three-plane overlay. */
constexpr size_t MAX_RUNTIME_OVERLAY_TRANSIENT_BYTES = 128u * 1024u * 1024u * 3u;

bool ValidRect(const World3DGuiCaptureRect &rect, uint32_t width, uint32_t height)
{
	return rect.left >= 0 && rect.top >= 0 && rect.left < rect.right && rect.top < rect.bottom && rect.right <= static_cast<int>(width) && rect.bottom <= static_cast<int>(height);
}

bool ValidInput(const World3DGuiRuntimeOverlayBeginInput &input, size_t &bytes)
{
	if (input.blitter == nullptr || input.screen_bgra == nullptr || (reinterpret_cast<uintptr_t>(input.screen_bgra) & 3u) != 0 || input.width == 0 || input.height == 0 || input.pitch < input.width || !World3D::Backend::GuiCanvasCoordinates({input.logical_width, input.logical_height, input.drawable_width, input.drawable_height}, input.width, input.height) || input.generation == 0 || !ValidRect(input.dirty, input.width, input.height)) return false;
	if (input.pitch > std::numeric_limits<size_t>::max() / input.height / 4u) return false;
	bytes = static_cast<size_t>(input.pitch) * input.height * 4u;
	return true;
}

void ExpandOverlay(World3DGuiAlphaOverlay &overlay, uint32_t drawable_width, uint32_t drawable_height)
{
	auto &pixels = overlay.premultiplied_rgba;
	const uint32_t width = overlay.width, height = overlay.height;
	/* Compact source row padding first, then grow backwards without a second physical plane. */
	for (uint32_t y = 0; y < height; ++y) for (uint32_t x = 0; x < width * 4u; ++x)
		pixels[size_t(y) * width * 4u + x] = pixels[size_t(y) * overlay.pitch * 4u + x];
	pixels.resize(size_t(drawable_width) * drawable_height * 4u);
	for (uint32_t y = drawable_height; y-- > 0;) for (uint32_t x = drawable_width; x-- > 0;) {
		const size_t source = (size_t(uint64_t(y) * height / drawable_height) * width + uint64_t(x) * width / drawable_width) * 4u;
		const size_t destination = (size_t(y) * drawable_width + x) * 4u;
		for (size_t c = 0; c < 4; ++c) pixels[destination + c] = pixels[source + c];
	}
	const auto dirty = World3D::Backend::ToDrawableRect({overlay.dirty.left, overlay.dirty.top, overlay.dirty.right - overlay.dirty.left, overlay.dirty.bottom - overlay.dirty.top}, {width, height, drawable_width, drawable_height});
	overlay.matte_width = width; overlay.matte_height = height; overlay.matte_pitch = overlay.pitch;
	overlay.width = overlay.pitch = drawable_width; overlay.height = drawable_height;
	overlay.dirty = {dirty.left, dirty.top, dirty.left + dirty.width, dirty.top + dirty.height};
}

void InitialiseMatte(std::vector<uint8_t> &pixels, uint32_t width, uint32_t height, uint32_t pitch, bool white)
{
	for (uint32_t y = 0; y < height; ++y) for (uint32_t x = 0; x < width; ++x) {
		const size_t offset = (static_cast<size_t>(y) * pitch + x) * 4u;
		std::fill_n(pixels.data() + offset, 3u, white ? 255u : 0u);
		pixels[offset + 3] = 255;
	}
	StampWorld3DGuiFramePaddingSentinel(pixels.data(), width, height, pitch, 4);
}
}

World3DGuiRuntimeOverlayCollector::~World3DGuiRuntimeOverlayCollector()
{
	this->CloseOwnedObserver();
}

const char *World3DGuiRuntimeOverlayErrorName(World3DGuiRuntimeOverlayError error)
{
	switch (error) {
		case World3DGuiRuntimeOverlayError::None: return "None";
		case World3DGuiRuntimeOverlayError::NotMainThread: return "NotMainThread";
		case World3DGuiRuntimeOverlayError::AlreadyCollecting: return "AlreadyCollecting";
		case World3DGuiRuntimeOverlayError::ExternalObserverActive: return "ExternalObserverActive";
		case World3DGuiRuntimeOverlayError::InvalidInput: return "InvalidInput";
		case World3DGuiRuntimeOverlayError::AllocationTooLarge: return "AllocationTooLarge";
		case World3DGuiRuntimeOverlayError::AllocationFailed: return "AllocationFailed";
		case World3DGuiRuntimeOverlayError::ObserverBeginFailed: return "ObserverBeginFailed";
		case World3DGuiRuntimeOverlayError::GenerationChanged: return "GenerationChanged";
		case World3DGuiRuntimeOverlayError::ExtentChanged: return "ExtentChanged";
		case World3DGuiRuntimeOverlayError::ObserverRejected: return "ObserverRejected";
		case World3DGuiRuntimeOverlayError::NoMirroredOperations: return "NoMirroredOperations";
		case World3DGuiRuntimeOverlayError::CaptureFailed: return "CaptureFailed";
		case World3DGuiRuntimeOverlayError::ReconstructionFailed: return "ReconstructionFailed";
	}
	return "Unknown";
}

std::string DescribeWorld3DGuiRuntimeOverlayStatus(const World3DGuiRuntimeOverlayStatus &status)
{
	return "error=" + std::string(World3DGuiRuntimeOverlayErrorName(status.error)) +
		" mirrored_operations=" + std::to_string(status.mirrored_operations) +
		" rejected_operations=" + std::to_string(status.rejected_operations) +
		" first_rejection=" + World3DGuiMatteObserverRejectionName(status.first_rejection) +
		" end={collection_active=" + std::to_string(status.collection_active_at_end) +
		" observer_owned=" + std::to_string(status.observer_owned_at_end) +
		" observer_active_before_close=" + std::to_string(status.observer_active_before_close) +
		" observer_active_after_close=" + std::to_string(status.observer_active_after_close) +
		" main_thread=" + std::to_string(status.end_on_main_thread) +
		" generation_matches_begin=" + std::to_string(status.generation_matches_begin) +
		" extent_matches_begin=" + std::to_string(status.extent_matches_begin) + "}";
}

void World3DGuiRuntimeOverlayCollector::ClearCollection()
{
	this->begin = {};
	this->collecting = false;
	this->collecting_animated = false;
	this->owns_observer = false;
}

World3DGuiRuntimeOverlayStatus World3DGuiRuntimeOverlayCollector::CloseOwnedObserver()
{
	if (!this->owns_observer) return {};
	const World3DGuiMatteObserverResult result = EndWorld3DGuiMatteObserver();
	this->owns_observer = false;
	return {result.valid ? World3DGuiRuntimeOverlayError::None : World3DGuiRuntimeOverlayError::ObserverRejected, result.mirrored_operations, result.rejected_operations, result.first_rejection};
}

World3DGuiRuntimeOverlayStatus World3DGuiRuntimeOverlayCollector::Begin(const World3DGuiRuntimeOverlayBeginInput &input)
{
	this->publication.reset();
	this->pending.reset();
	if (!input.caller_is_main_thread) return {World3DGuiRuntimeOverlayError::NotMainThread};
	if (this->collecting) return {World3DGuiRuntimeOverlayError::AlreadyCollecting};
	if (IsWorld3DGuiMatteObserverActive()) return {World3DGuiRuntimeOverlayError::ExternalObserverActive};
	size_t bytes = 0;
	if (!ValidInput(input, bytes)) return {World3DGuiRuntimeOverlayError::InvalidInput};
	const bool animated = input.blitter->GetName() == "32bpp-anim";
	if (animated && input.graphics_epoch == 0) return {World3DGuiRuntimeOverlayError::InvalidInput};
	if (bytes > MAX_RUNTIME_OVERLAY_TRANSIENT_BYTES / 3u || uint64_t(input.drawable_width) * input.drawable_height > MAX_RUNTIME_OVERLAY_TRANSIENT_BYTES / 3u / 4u) return {World3DGuiRuntimeOverlayError::AllocationTooLarge};
	const size_t output_bytes = size_t(input.drawable_width) * input.drawable_height * 4u;
	const size_t animation_count = animated ? size_t(input.width) * input.height : 0;
	const size_t animation_bytes = animation_count * sizeof(uint16_t) * 2u;
	const size_t black_capacity = std::max(bytes, output_bytes);
	if (animated && black_capacity + bytes + animation_bytes > MAX_RUNTIME_OVERLAY_TRANSIENT_BYTES) return {World3DGuiRuntimeOverlayError::AllocationTooLarge};
	const bool replace_animated_storage = animated && (this->black_bgra.capacity() != black_capacity || this->white_bgra.capacity() != bytes || this->recycled_rgba.capacity() != 0);
	const bool discard_animated_storage = !animated && (!this->black_animation.empty() || !this->white_animation.empty());
	if (replace_animated_storage || discard_animated_storage || (this->black_bgra.size() != bytes && this->black_bgra.size() != output_bytes) || this->white_bgra.size() != bytes) {
		/* Release every old plane before allocating a different-sized frame. */
		this->black_bgra = std::vector<uint8_t>{};
		this->white_bgra = std::vector<uint8_t>{};
		this->recycled_rgba = std::vector<uint8_t>{};
	}
	if (this->black_animation.capacity() != animation_count || this->white_animation.capacity() != animation_count) {
		this->black_animation = std::vector<uint16_t>{};
		this->white_animation = std::vector<uint16_t>{};
	}
	try {
		/* Black becomes RGBA in place; reserve the final drawable before aux
		 * allocation so expansion cannot overlap a geometric vector growth. */
		if (animated && this->black_bgra.capacity() != black_capacity) this->black_bgra.resize(black_capacity);
		this->black_bgra.resize(bytes);
		this->white_bgra.resize(bytes);
		this->black_animation.resize(animation_count);
		this->white_animation.resize(animation_count);
	} catch (const std::bad_alloc &) {
		this->black_bgra.clear();
		this->white_bgra.clear();
		return {World3DGuiRuntimeOverlayError::AllocationFailed};
	}
	if (input.dirty.left == 0 && input.dirty.top == 0 && input.dirty.right == int(input.width) && input.dirty.bottom == int(input.height)) {
		/* The observer initializes every pixel of a full dirty frame itself. */
		StampWorld3DGuiFramePaddingSentinel(this->black_bgra.data(), input.width, input.height, input.pitch, 4);
		StampWorld3DGuiFramePaddingSentinel(this->white_bgra.data(), input.width, input.height, input.pitch, 4);
	} else {
		InitialiseMatte(this->black_bgra, input.width, input.height, input.pitch, false);
		InitialiseMatte(this->white_bgra, input.width, input.height, input.pitch, true);
	}
	if (!BeginWorld3DGuiMatteObserver({input.blitter, input.screen_bgra, input.width, input.height, input.pitch, input.generation, input.dirty, this->black_bgra, this->white_bgra, true, this->black_animation, this->white_animation, animated ? input.width : 0})) return {World3DGuiRuntimeOverlayError::ObserverBeginFailed};
	this->begin = input;
	this->collecting = true;
	this->collecting_animated = animated;
	this->owns_observer = true;
	return {};
}

World3DGuiRuntimeOverlayStatus World3DGuiRuntimeOverlayCollector::End(const World3DGuiRuntimeOverlayEndInput &input)
{
	this->publication.reset();
	if (!this->collecting) return {World3DGuiRuntimeOverlayError::InvalidInput};
	const bool generation_matches_begin = input.generation == this->begin.generation;
	const bool extent_matches_begin = input.logical_width == this->begin.logical_width && input.logical_height == this->begin.logical_height && input.drawable_width == this->begin.drawable_width && input.drawable_height == this->begin.drawable_height;
	const bool observer_owned_at_end = this->owns_observer;
	const bool observer_active_before_close = IsWorld3DGuiMatteObserverActive();
	const auto annotate = [&](World3DGuiRuntimeOverlayStatus status) {
		status.collection_active_at_end = true;
		status.observer_owned_at_end = observer_owned_at_end;
		status.observer_active_before_close = observer_active_before_close;
		status.end_on_main_thread = input.caller_is_main_thread;
		status.generation_matches_begin = generation_matches_begin;
		status.extent_matches_begin = extent_matches_begin;
		return status;
	};
	if (!input.caller_is_main_thread) {
		auto result = annotate(this->CloseOwnedObserver());
		result.observer_active_after_close = IsWorld3DGuiMatteObserverActive();
		this->ClearCollection();
		result.error = World3DGuiRuntimeOverlayError::NotMainThread;
		return result;
	}
	if (!generation_matches_begin) NotifyWorld3DGuiMatteObserverGeneration(input.generation);
	World3DGuiRuntimeOverlayStatus status = annotate(this->CloseOwnedObserver());
	status.observer_active_after_close = IsWorld3DGuiMatteObserverActive();
	World3DGuiRuntimeOverlayBeginInput saved = this->begin;
	const bool animated = this->collecting_animated;
	this->ClearCollection();
	/* Every post-close failure returns this one complete end snapshot. */
	const auto fail = [&](World3DGuiRuntimeOverlayError error) { status.error = error; return status; };
	if (input.generation != saved.generation) return fail(World3DGuiRuntimeOverlayError::GenerationChanged);
	if (!extent_matches_begin) return fail(World3DGuiRuntimeOverlayError::ExtentChanged);
	if (status.error != World3DGuiRuntimeOverlayError::None || status.rejected_operations != 0) return fail(World3DGuiRuntimeOverlayError::ObserverRejected);
	if (status.mirrored_operations == 0) return fail(World3DGuiRuntimeOverlayError::NoMirroredOperations);
	if (animated) {
		if (input.graphics_epoch != saved.graphics_epoch) return fail(World3DGuiRuntimeOverlayError::InvalidInput);
		this->pending = saved;
		return status;
	}
	return this->Publish(saved, status);
}

World3DGuiRuntimeOverlayStatus World3DGuiRuntimeOverlayCollector::Publish(const World3DGuiRuntimeOverlayBeginInput &saved, World3DGuiRuntimeOverlayStatus status, uint64_t palette_revision)
{
	const auto fail = [&](World3DGuiRuntimeOverlayError error) { status.error = error; return status; };
	try {
		const bool full_frame = saved.dirty.left == 0 && saved.dirty.top == 0 && saved.dirty.right == static_cast<int>(saved.width) && saved.dirty.bottom == static_cast<int>(saved.height);
		const World3DGuiFrameCaptureInput capture{this->black_bgra.data(), saved.width, saved.height, saved.pitch, 4, saved.logical_width, saved.logical_height, saved.drawable_width, saved.drawable_height, saved.generation, saved.dirty, full_frame};
		auto white_input = capture;
		white_input.bgra = this->white_bgra.data();
		if (!ValidateWorld3DGuiFrameCaptureInput(capture, this->black_bgra.size()) || !ValidateWorld3DGuiFrameCaptureInput(white_input, this->white_bgra.size())) return fail(World3DGuiRuntimeOverlayError::CaptureFailed);
		World3DGuiAlphaOverlay overlay;
		if (!ReconstructWorld3DGuiAlphaOverlay(capture, std::move(this->black_bgra), std::move(this->white_bgra), overlay, std::move(this->recycled_rgba), true) || !ValidateWorld3DGuiAlphaOverlay(overlay)) return fail(World3DGuiRuntimeOverlayError::ReconstructionFailed);
		if (saved.width != saved.drawable_width || saved.height != saved.drawable_height) ExpandOverlay(overlay, saved.drawable_width, saved.drawable_height);
		if (!ValidateWorld3DGuiAlphaOverlay(overlay)) return fail(World3DGuiRuntimeOverlayError::ReconstructionFailed);
		if (this->publication_serial == std::numeric_limits<uint64_t>::max()) return fail(World3DGuiRuntimeOverlayError::AllocationTooLarge);
		this->publication = World3DGuiRuntimeOverlayPublication{++this->publication_serial, std::move(overlay), palette_revision != 0 ? saved.graphics_epoch : 0, palette_revision};
	} catch (const std::bad_alloc &) {
		return fail(World3DGuiRuntimeOverlayError::AllocationFailed);
	}
	return status;
}

World3DGuiRuntimeOverlayStatus World3DGuiRuntimeOverlayCollector::FinalizeAnimated(Blitter *current_blitter, const World3DGuiPaletteSample &sample, const World3DGuiRuntimeOverlayEndInput &input)
{
	this->publication.reset();
	const auto saved = this->pending;
	this->pending.reset();
	if (!input.caller_is_main_thread) return {World3DGuiRuntimeOverlayError::NotMainThread};
	if (!saved || current_blitter == nullptr || current_blitter != saved->blitter || saved->graphics_epoch == 0 || input.graphics_epoch != saved->graphics_epoch || sample.graphics_epoch != saved->graphics_epoch || sample.palette_revision == 0) return {World3DGuiRuntimeOverlayError::InvalidInput};
	if (input.generation != saved->generation) return {World3DGuiRuntimeOverlayError::GenerationChanged};
	if (input.logical_width != saved->logical_width || input.logical_height != saved->logical_height || input.drawable_width != saved->drawable_width || input.drawable_height != saved->drawable_height) return {World3DGuiRuntimeOverlayError::ExtentChanged};
	Palette palette{};
	for (size_t i = 0; i < 256; ++i) palette.palette[i] = Colour(sample.rgba[4 * i], sample.rgba[4 * i + 1], sample.rgba[4 * i + 2], sample.rgba[4 * i + 3]);
	const World3DGuiMatteObserverConfig config{current_blitter, saved->screen_bgra, saved->width, saved->height, saved->pitch, saved->generation, saved->dirty, this->black_bgra, this->white_bgra, true, this->black_animation, this->white_animation, saved->width};
	if (!RecolourWorld3DGuiMatteBuffers(config, palette)) return {World3DGuiRuntimeOverlayError::CaptureFailed};
	this->black_animation = std::vector<uint16_t>{};
	this->white_animation = std::vector<uint16_t>{};
	return this->Publish(*saved, {}, sample.palette_revision);
}

World3DGuiRuntimeOverlayStatus World3DGuiRuntimeOverlayCollector::Cancel(bool caller_is_main_thread)
{
	this->publication.reset();
	this->pending.reset();
	World3DGuiRuntimeOverlayStatus status = this->CloseOwnedObserver();
	this->ClearCollection();
	if (!caller_is_main_thread) status.error = World3DGuiRuntimeOverlayError::NotMainThread;
	return status;
}

World3DGuiRuntimeOverlayStatus World3DGuiRuntimeOverlayCollector::Reset(bool caller_is_main_thread)
{
	auto status = this->Cancel(caller_is_main_thread);
	this->black_bgra = std::vector<uint8_t>{};
	this->white_bgra = std::vector<uint8_t>{};
	this->recycled_rgba = std::vector<uint8_t>{};
	this->black_animation = std::vector<uint16_t>{};
	this->white_animation = std::vector<uint16_t>{};
	return status;
}

std::optional<World3DGuiRuntimeOverlayPublication> World3DGuiRuntimeOverlayCollector::Consume(bool caller_is_main_thread, World3DGuiRuntimeOverlayError &error)
{
	if (!caller_is_main_thread) { error = World3DGuiRuntimeOverlayError::NotMainThread; return std::nullopt; }
	error = World3DGuiRuntimeOverlayError::None;
	if (!this->publication) return std::nullopt;
	auto result = std::move(this->publication);
	this->publication.reset();
	return result;
}

bool World3DGuiRuntimeOverlayCollector::Recycle(World3DGuiRuntimeOverlayPublication &&consumed, bool caller_is_main_thread)
{
	if (!caller_is_main_thread || this->collecting || this->pending || this->publication || consumed.serial != this->publication_serial || !ValidateWorld3DGuiAlphaOverlay(consumed.overlay)) return false;
	if (consumed.overlay.black_reused_as_rgba) {
		this->black_bgra = std::move(consumed.overlay.premultiplied_rgba);
		this->white_bgra = std::move(consumed.overlay.white_bgra);
		this->recycled_rgba = std::vector<uint8_t>{};
		return true;
	}
	this->black_bgra = std::move(consumed.overlay.black_bgra);
	this->white_bgra = std::move(consumed.overlay.white_bgra);
	this->recycled_rgba = std::move(consumed.overlay.premultiplied_rgba);
	return true;
}
