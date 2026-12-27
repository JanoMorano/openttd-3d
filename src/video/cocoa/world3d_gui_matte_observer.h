/* Platform-neutral W02-011 single-pass GUI matte observer. */
#ifndef WORLD3D_GUI_MATTE_OBSERVER_H
#define WORLD3D_GUI_MATTE_OBSERVER_H

#include "world3d_gui_frame_capture.h"

#include <cstdint>
#include <functional>
#include <span>

class Blitter;
struct Palette;

struct World3DGuiMatteObserverConfig {
	Blitter *blitter = nullptr;
	uint8_t *screen_bgra = nullptr;
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t pitch = 0;
	uint64_t generation = 0;
	World3DGuiCaptureRect dirty{};
	std::span<uint8_t> black_bgra{};
	std::span<uint8_t> white_bgra{};
	bool caller_is_main_thread = false;
	std::span<uint16_t> black_animation{};
	std::span<uint16_t> white_animation{};
	uint32_t animation_pitch = 0;
};

enum class World3DGuiMatteObserverRejection : uint8_t {
	None,
	CopyFromBuffer,
	ScrollBuffer,
	MapDestination,
	GenerationChanged,
	ReplayFailed,
};

struct World3DGuiMatteObserverResult {
	bool valid = false;
	uint32_t mirrored_operations = 0;
	uint32_t rejected_operations = 0;
	World3DGuiMatteObserverRejection first_rejection = World3DGuiMatteObserverRejection::None;
};

const char *World3DGuiMatteObserverRejectionName(World3DGuiMatteObserverRejection rejection);
bool BeginWorld3DGuiMatteObserver(const World3DGuiMatteObserverConfig &config);
World3DGuiMatteObserverResult EndWorld3DGuiMatteObserver();
bool IsWorld3DGuiMatteObserverActive();
bool ShouldMirrorWorld3DGuiMatteObserver();
void NotifyWorld3DGuiMatteObserverGeneration(uint64_t generation);
void RejectWorld3DGuiMatteObserverOperation(World3DGuiMatteObserverRejection rejection);

/* Maps a production destination plus its operation rectangle into both mattes.
 * A rejected map invalidates the active observer rather than risking a partial
 * capture. The returned pointers correspond to real_destination itself. */
bool MapWorld3DGuiMatteObserverDestination(void *real_destination, int x, int y, int width, int height, int stride, void *&black_destination, void *&white_destination);
void MirrorWorld3DGuiMatteObserverOperation(Blitter &blitter, void *real_destination, int x, int y, int width, int height, int stride, const std::function<void(void *)> &operation);
bool RecolourWorld3DGuiMatteBuffers(const World3DGuiMatteObserverConfig &config, const Palette &palette);

class World3DGuiMatteObserverScope {
public:
	explicit World3DGuiMatteObserverScope(const World3DGuiMatteObserverConfig &config) : active(BeginWorld3DGuiMatteObserver(config)) {}
	~World3DGuiMatteObserverScope() { if (this->active) this->End(); }
	World3DGuiMatteObserverScope(const World3DGuiMatteObserverScope &) = delete;
	World3DGuiMatteObserverScope &operator=(const World3DGuiMatteObserverScope &) = delete;

	bool IsActive() const { return this->active; }
	World3DGuiMatteObserverResult End();

private:
	bool active = false;
};

class World3DGuiMatteObserverSuppressionScope {
public:
	World3DGuiMatteObserverSuppressionScope();
	~World3DGuiMatteObserverSuppressionScope();
	World3DGuiMatteObserverSuppressionScope(const World3DGuiMatteObserverSuppressionScope &) = delete;
	World3DGuiMatteObserverSuppressionScope &operator=(const World3DGuiMatteObserverSuppressionScope &) = delete;

private:
	bool active = false;
};

#endif /* WORLD3D_GUI_MATTE_OBSERVER_H */
