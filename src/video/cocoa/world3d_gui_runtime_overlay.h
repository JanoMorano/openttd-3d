/* Platform-neutral W02-015 paired-matte runtime overlay collector. */
#ifndef WORLD3D_GUI_RUNTIME_OVERLAY_H
#define WORLD3D_GUI_RUNTIME_OVERLAY_H

#include "world3d_gui_alpha_overlay.h"
#include "world3d_gui_matte_observer.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

struct World3DGuiPaletteSample {
	std::array<uint8_t, 1024> rgba{};
	uint64_t graphics_epoch = 0, palette_revision = 0;
};

enum class World3DGuiRuntimeOverlayError : uint8_t {
	None,
	NotMainThread,
	AlreadyCollecting,
	ExternalObserverActive,
	InvalidInput,
	AllocationTooLarge,
	AllocationFailed,
	ObserverBeginFailed,
	GenerationChanged,
	ExtentChanged,
	ObserverRejected,
	NoMirroredOperations,
	CaptureFailed,
	ReconstructionFailed,
};

struct World3DGuiRuntimeOverlayBeginInput {
	Blitter *blitter = nullptr;
	uint8_t *screen_bgra = nullptr;
	uint32_t width = 0, height = 0, pitch = 0;
	uint32_t logical_width = 0, logical_height = 0;
	uint32_t drawable_width = 0, drawable_height = 0;
	uint64_t generation = 0;
	World3DGuiCaptureRect dirty{};
	bool caller_is_main_thread = false;
	uint64_t graphics_epoch = 0;
};

struct World3DGuiRuntimeOverlayEndInput {
	uint32_t logical_width = 0, logical_height = 0;
	uint32_t drawable_width = 0, drawable_height = 0;
	uint64_t generation = 0;
	bool caller_is_main_thread = false;
	uint64_t graphics_epoch = 0;
};

struct World3DGuiRuntimeOverlayPublication {
	uint64_t serial = 0;
	World3DGuiAlphaOverlay overlay;
	uint64_t graphics_epoch = 0, palette_revision = 0;
};

struct World3DGuiRuntimeOverlayStatus {
	World3DGuiRuntimeOverlayError error = World3DGuiRuntimeOverlayError::None;
	uint32_t mirrored_operations = 0;
	uint32_t rejected_operations = 0;
	World3DGuiMatteObserverRejection first_rejection = World3DGuiMatteObserverRejection::None;
	/* End snapshots are diagnostic facts only; they never relax publication. */
	bool collection_active_at_end = false;
	bool observer_owned_at_end = false;
	bool observer_active_before_close = false;
	bool observer_active_after_close = false;
	bool end_on_main_thread = false;
	bool generation_matches_begin = false;
	bool extent_matches_begin = false;
};

/* Test-only friend keeps terminal-serial overflow reachable without exposing a
 * production mutator. */
struct World3DGuiRuntimeOverlayCollectorTestAccess;

const char *World3DGuiRuntimeOverlayErrorName(World3DGuiRuntimeOverlayError error);
std::string DescribeWorld3DGuiRuntimeOverlayStatus(const World3DGuiRuntimeOverlayStatus &status);

class World3DGuiRuntimeOverlayCollector {
public:
	~World3DGuiRuntimeOverlayCollector();
	World3DGuiRuntimeOverlayCollector() = default;
	World3DGuiRuntimeOverlayCollector(const World3DGuiRuntimeOverlayCollector &) = delete;
	World3DGuiRuntimeOverlayCollector &operator=(const World3DGuiRuntimeOverlayCollector &) = delete;
	World3DGuiRuntimeOverlayCollector(World3DGuiRuntimeOverlayCollector &&) = delete;
	World3DGuiRuntimeOverlayCollector &operator=(World3DGuiRuntimeOverlayCollector &&) = delete;

	World3DGuiRuntimeOverlayStatus Begin(const World3DGuiRuntimeOverlayBeginInput &input);
	World3DGuiRuntimeOverlayStatus End(const World3DGuiRuntimeOverlayEndInput &input);
	World3DGuiRuntimeOverlayStatus FinalizeAnimated(Blitter *current_blitter, const World3DGuiPaletteSample &palette, const World3DGuiRuntimeOverlayEndInput &input);
	World3DGuiRuntimeOverlayStatus Cancel(bool caller_is_main_thread);
	World3DGuiRuntimeOverlayStatus Reset(bool caller_is_main_thread);
	std::optional<World3DGuiRuntimeOverlayPublication> Consume(bool caller_is_main_thread, World3DGuiRuntimeOverlayError &error);
	/** Return consumed, already-presented image storage; Begin/End reset its pixels. */
	bool Recycle(World3DGuiRuntimeOverlayPublication &&publication, bool caller_is_main_thread);

	bool IsCollecting() const { return this->collecting; }
	bool IsPending() const { return this->pending.has_value(); }
	uint64_t PublicationSerial() const { return this->publication_serial; }

private:
	friend struct World3DGuiRuntimeOverlayCollectorTestAccess;
	void ClearCollection();
	World3DGuiRuntimeOverlayStatus CloseOwnedObserver();
	World3DGuiRuntimeOverlayStatus Publish(const World3DGuiRuntimeOverlayBeginInput &saved, World3DGuiRuntimeOverlayStatus status, uint64_t palette_revision = 0);

	World3DGuiRuntimeOverlayBeginInput begin{};
	std::optional<World3DGuiRuntimeOverlayBeginInput> pending;
	std::vector<uint8_t> black_bgra;
	std::vector<uint8_t> white_bgra;
	std::vector<uint16_t> black_animation;
	std::vector<uint16_t> white_animation;
	std::vector<uint8_t> recycled_rgba;
	std::optional<World3DGuiRuntimeOverlayPublication> publication;
	uint64_t publication_serial = 0;
	bool collecting = false;
	bool collecting_animated = false;
	bool owns_observer = false;
};

#endif /* WORLD3D_GUI_RUNTIME_OVERLAY_H */
