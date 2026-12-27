/* Platform-neutral W02-011 single-pass GUI matte observer. */
#include "world3d_gui_matte_observer.h"
#include "world3d_gui_parallel_rows.h"

#include "../../blitter/base.hpp"
#include "../../gfx_func.h"

#include <algorithm>
#include <array>
#include <limits>

namespace {
constexpr size_t MAX_MATTE_BYTES = 256u * 1024u * 1024u;
constexpr size_t MAX_ANIMATED_MATTE_BYTES = 384u * 1024u * 1024u;

struct ObserverState {
	World3DGuiMatteObserverConfig config{};
	bool valid = false;
	uint32_t mirrored_operations = 0;
	uint32_t rejected_operations = 0;
	World3DGuiMatteObserverRejection first_rejection = World3DGuiMatteObserverRejection::None;
	uint32_t suppression_depth = 0;
};

ObserverState &GetState()
{
	static ObserverState state;
	return state;
}

bool IsAligned(const void *pointer)
{
	return (reinterpret_cast<uintptr_t>(pointer) & 3u) == 0;
}

bool ValidRect(const World3DGuiCaptureRect &rect, uint32_t width, uint32_t height)
{
	return rect.left >= 0 && rect.top >= 0 && rect.left < rect.right && rect.top < rect.bottom && rect.right <= static_cast<int>(width) && rect.bottom <= static_cast<int>(height);
}

bool IsInsideDirty(const World3DGuiCaptureRect &dirty, uint32_t left, uint32_t top, uint32_t width, uint32_t height)
{
	const uint32_t right = static_cast<uint32_t>(dirty.right);
	const uint32_t bottom = static_cast<uint32_t>(dirty.bottom);
	return left >= static_cast<uint32_t>(dirty.left) && top >= static_cast<uint32_t>(dirty.top) && left <= right && top <= bottom && width <= right - left && height <= bottom - top;
}

void Reject(ObserverState &state, World3DGuiMatteObserverRejection rejection)
{
	state.valid = false;
	++state.rejected_operations;
	if (state.first_rejection == World3DGuiMatteObserverRejection::None) state.first_rejection = rejection;
}

bool ValidConfig(const World3DGuiMatteObserverConfig &config)
{
	if (config.blitter == nullptr || config.screen_bgra == nullptr || !IsAligned(config.screen_bgra) || !IsAligned(config.black_bgra.data()) || !IsAligned(config.white_bgra.data()) || !config.caller_is_main_thread || config.width == 0 || config.height == 0 || config.pitch < config.width || config.generation == 0 || !ValidRect(config.dirty, config.width, config.height)) return false;
	if (config.pitch > std::numeric_limits<size_t>::max() / config.height / 4u) return false;
	const size_t bytes = static_cast<size_t>(config.pitch) * config.height * 4u;
	if (bytes > MAX_MATTE_BYTES / 2u || config.black_bgra.size() != bytes || config.white_bgra.size() != bytes) return false;
	if (config.blitter->GetName() == "32bpp-simple" && config.blitter->UsePaletteAnimation() == Blitter::PaletteAnimation::None) return true;
	if (config.blitter->GetName() != "32bpp-anim" || config.blitter->UsePaletteAnimation() != Blitter::PaletteAnimation::Blitter || _screen_disable_anim ||
		_screen.dst_ptr != config.screen_bgra || _screen.width <= 0 || _screen.height <= 0 || _screen.pitch <= 0 ||
		uint32_t(_screen.width) != config.width || uint32_t(_screen.height) != config.height || uint32_t(_screen.pitch) != config.pitch ||
		config.animation_pitch < config.width || config.animation_pitch > std::numeric_limits<int>::max() || config.animation_pitch > std::numeric_limits<size_t>::max() / config.height / sizeof(uint16_t)) return false;
	const size_t count = size_t(config.animation_pitch) * config.height;
	if (config.black_animation.size() != count || config.white_animation.size() != count ||
		(reinterpret_cast<uintptr_t>(config.black_animation.data()) % alignof(uint16_t)) != 0 || (reinterpret_cast<uintptr_t>(config.white_animation.data()) % alignof(uint16_t)) != 0 ||
		count * sizeof(uint16_t) > MAX_ANIMATED_MATTE_BYTES / 2u - bytes) return false;
	const std::array<std::pair<const void *, size_t>, 5> planes{{{config.screen_bgra, bytes}, {config.black_bgra.data(), bytes}, {config.white_bgra.data(), bytes}, {config.black_animation.data(), count * sizeof(uint16_t)}, {config.white_animation.data(), count * sizeof(uint16_t)}}};
	for (size_t i = 0; i < planes.size(); ++i) for (size_t j = i + 1; j < planes.size(); ++j) {
		const auto a = reinterpret_cast<uintptr_t>(planes[i].first), b = reinterpret_cast<uintptr_t>(planes[j].first);
		if (a >= b ? a - b < planes[j].second : b - a < planes[i].second) return false;
	}
	return true;
}

void InitialiseMattes(const World3DGuiMatteObserverConfig &config)
{
	if (config.blitter->GetName() == "32bpp-anim") for (uint32_t y = 0; y < config.height; ++y) {
		std::fill_n(config.black_animation.data() + size_t(y) * config.animation_pitch, config.width, uint16_t{0});
		std::fill_n(config.white_animation.data() + size_t(y) * config.animation_pitch, config.width, uint16_t{0});
	}
	const size_t row_bytes = static_cast<size_t>(config.dirty.right - config.dirty.left) * 4u;
	const int rows = config.dirty.bottom - config.dirty.top;
	const size_t bands = World3DGuiBandCount(uint64_t(rows) * (config.dirty.right - config.dirty.left), rows);
	auto work = [&](size_t band) { for (int y = config.dirty.top + int(rows * band / bands), end = config.dirty.top + int(rows * (band + 1) / bands); y < end; ++y) {
		const size_t pixel = (static_cast<size_t>(y) * config.pitch + config.dirty.left) * 4u;
		auto *black = config.black_bgra.data() + pixel;
		std::fill_n(config.white_bgra.data() + pixel, row_bytes, 255);
		for (size_t x = 0; x < row_bytes; x += 4) {
			black[x] = 0; black[x + 1] = 0; black[x + 2] = 0; black[x + 3] = 255;
		}
	} };
	ForEachWorld3DGuiBand(bands, work);
}

class ScopedAnimationTarget {
public:
	ScopedAnimationTarget(const World3DGuiMatteObserverConfig &config, std::span<uint8_t> rgb, std::span<uint16_t> animation) :
		blitter(*config.blitter), screen(_screen), previous{animation.data(), int(config.width), int(config.height), int(config.animation_pitch)}, active(this->blitter.ExchangeAnimationTarget(this->previous))
	{
		if (this->active) _screen.dst_ptr = rgb.data();
	}
	~ScopedAnimationTarget() noexcept
	{
		if (this->active) {
			this->blitter.ExchangeAnimationTarget(this->previous);
			_screen = this->screen;
		}
	}
	bool IsActive() const { return this->active; }
	ScopedAnimationTarget(const ScopedAnimationTarget &) = delete;
	ScopedAnimationTarget &operator=(const ScopedAnimationTarget &) = delete;

private:
	Blitter &blitter;
	DrawPixelInfo screen;
	Blitter::AnimationTarget previous;
	bool active;
};
}

const char *World3DGuiMatteObserverRejectionName(World3DGuiMatteObserverRejection rejection)
{
	switch (rejection) {
		case World3DGuiMatteObserverRejection::None: return "None";
		case World3DGuiMatteObserverRejection::CopyFromBuffer: return "CopyFromBuffer";
		case World3DGuiMatteObserverRejection::ScrollBuffer: return "ScrollBuffer";
		case World3DGuiMatteObserverRejection::MapDestination: return "MapDestination";
		case World3DGuiMatteObserverRejection::GenerationChanged: return "GenerationChanged";
		case World3DGuiMatteObserverRejection::ReplayFailed: return "ReplayFailed";
	}
	return "Unknown";
}

bool BeginWorld3DGuiMatteObserver(const World3DGuiMatteObserverConfig &config)
{
	ObserverState &state = GetState();
	if (state.valid || state.config.screen_bgra != nullptr || !ValidConfig(config)) return false;
	state.config = config;
	state.valid = true;
	state.mirrored_operations = 0;
	state.rejected_operations = 0;
	state.suppression_depth = 0;
	InitialiseMattes(config);
	return true;
}

World3DGuiMatteObserverResult EndWorld3DGuiMatteObserver()
{
	ObserverState &state = GetState();
	World3DGuiMatteObserverResult result{state.valid && state.config.screen_bgra != nullptr, state.mirrored_operations, state.rejected_operations, state.first_rejection};
	state = {};
	return result;
}

bool IsWorld3DGuiMatteObserverActive()
{
	const ObserverState &state = GetState();
	return state.config.screen_bgra != nullptr;
}

bool ShouldMirrorWorld3DGuiMatteObserver()
{
	const ObserverState &state = GetState();
	return state.valid && state.suppression_depth == 0;
}

void NotifyWorld3DGuiMatteObserverGeneration(uint64_t generation)
{
	ObserverState &state = GetState();
	if (state.config.screen_bgra != nullptr && generation != state.config.generation) Reject(state, World3DGuiMatteObserverRejection::GenerationChanged);
}

void RejectWorld3DGuiMatteObserverOperation(World3DGuiMatteObserverRejection rejection)
{
	ObserverState &state = GetState();
	if (state.config.screen_bgra != nullptr && state.suppression_depth == 0) Reject(state, rejection);
}

bool MapWorld3DGuiMatteObserverDestination(void *real_destination, int x, int y, int width, int height, int stride, void *&black_destination, void *&white_destination)
{
	ObserverState &state = GetState();
	if (!ShouldMirrorWorld3DGuiMatteObserver()) return false;
	if (real_destination == nullptr || !IsAligned(real_destination) || width <= 0 || height <= 0 || stride != static_cast<int>(state.config.pitch)) {
		Reject(state, World3DGuiMatteObserverRejection::MapDestination);
		return false;
	}
	const uintptr_t base = reinterpret_cast<uintptr_t>(state.config.screen_bgra);
	const uintptr_t destination = reinterpret_cast<uintptr_t>(real_destination);
	const size_t bytes = static_cast<size_t>(state.config.pitch) * state.config.height * 4u;
	if (destination < base || destination - base >= bytes || (destination - base) % 4u != 0) {
		Reject(state, World3DGuiMatteObserverRejection::MapDestination);
		return false;
	}
	const size_t origin_pixel = (destination - base) / 4u;
	const size_t origin_x = origin_pixel % state.config.pitch;
	const size_t origin_y = origin_pixel / state.config.pitch;
	if (x < 0 || y < 0 || static_cast<uint64_t>(x) > std::numeric_limits<size_t>::max() - origin_x || static_cast<uint64_t>(y) > std::numeric_limits<size_t>::max() / state.config.pitch - origin_y) {
		Reject(state, World3DGuiMatteObserverRejection::MapDestination);
		return false;
	}
	const size_t left = origin_x + static_cast<size_t>(x);
	const size_t top = origin_y + static_cast<size_t>(y);
	if (left > state.config.width || top > state.config.height || static_cast<size_t>(width) > state.config.width - left || static_cast<size_t>(height) > state.config.height - top || !IsInsideDirty(state.config.dirty, static_cast<uint32_t>(left), static_cast<uint32_t>(top), static_cast<uint32_t>(width), static_cast<uint32_t>(height))) {
		Reject(state, World3DGuiMatteObserverRejection::MapDestination);
		return false;
	}
	const size_t offset = destination - base;
	black_destination = state.config.black_bgra.data() + offset;
	white_destination = state.config.white_bgra.data() + offset;
	++state.mirrored_operations;
	return true;
}

void MirrorWorld3DGuiMatteObserverOperation(Blitter &blitter, void *real_destination, int x, int y, int width, int height, int stride, const std::function<void(void *)> &operation)
{
	if (!ShouldMirrorWorld3DGuiMatteObserver()) return;
	ObserverState &state = GetState();
	const auto &config = state.config;
	if (&blitter != config.blitter || blitter.GetName() != "32bpp-anim" || _screen_disable_anim ||
		_screen.dst_ptr != config.screen_bgra || _screen.width != int(config.width) || _screen.height != int(config.height) || _screen.pitch != int(config.pitch)) {
		Reject(state, World3DGuiMatteObserverRejection::MapDestination);
		return;
	}
	void *black, *white;
	if (!MapWorld3DGuiMatteObserverDestination(real_destination, x, y, width, height, stride, black, white)) return;
	try {
		World3DGuiMatteObserverSuppressionScope suppress;
		{
			ScopedAnimationTarget target(config, config.black_bgra, config.black_animation);
			if (!target.IsActive()) { Reject(state, World3DGuiMatteObserverRejection::ReplayFailed); return; }
			operation(black);
		}
		{
			ScopedAnimationTarget target(config, config.white_bgra, config.white_animation);
			if (!target.IsActive()) { Reject(state, World3DGuiMatteObserverRejection::ReplayFailed); return; }
			operation(white);
		}
	} catch (...) {
		Reject(state, World3DGuiMatteObserverRejection::ReplayFailed);
		throw;
	}
}

bool RecolourWorld3DGuiMatteBuffers(const World3DGuiMatteObserverConfig &config, const Palette &palette)
{
	if (IsWorld3DGuiMatteObserverActive() || !ValidConfig(config) || config.blitter->GetName() != "32bpp-anim") return false;
	{
		ScopedAnimationTarget target(config, config.black_bgra, config.black_animation);
		if (!target.IsActive() || !config.blitter->RecolourAnimationTarget(palette)) return false;
	}
	{
		ScopedAnimationTarget target(config, config.white_bgra, config.white_animation);
		if (!target.IsActive() || !config.blitter->RecolourAnimationTarget(palette)) return false;
	}
	return true;
}

World3DGuiMatteObserverResult World3DGuiMatteObserverScope::End()
{
	if (!this->active) return {};
	this->active = false;
	return EndWorld3DGuiMatteObserver();
}

World3DGuiMatteObserverSuppressionScope::World3DGuiMatteObserverSuppressionScope()
{
	ObserverState &state = GetState();
	if (state.config.screen_bgra != nullptr) {
		++state.suppression_depth;
		this->active = true;
	}
}

World3DGuiMatteObserverSuppressionScope::~World3DGuiMatteObserverSuppressionScope()
{
	if (!this->active) return;
	ObserverState &state = GetState();
	if (state.suppression_depth != 0) --state.suppression_depth;
}
