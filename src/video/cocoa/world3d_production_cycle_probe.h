/* Physical, fail-closed witness collector for the W02-015 B4c production run. */
#ifndef WORLD3D_PRODUCTION_CYCLE_PROBE_H
#define WORLD3D_PRODUCTION_CYCLE_PROBE_H

#include <cstdint>
#include <string>

class VideoDriver_Cocoa;
class World3DRuntimeOwner;

/** Snapshot sampled synchronously from UpdateWindows on the game thread. */
struct World3DProductionSnapshot {
	uint64_t tick = 0;
	uint64_t map_seal = 0;
	uint64_t main_window_identity = 0;
	uint64_t main_viewport_identity = 0;
	uint64_t screen_identity = 0;
	uint64_t view_identity = 0;
	uint64_t vehicle_hash = 0;
	uint64_t gui_hash = 0;
	uint32_t map_width = 0;
	uint32_t map_height = 0;
	uint32_t vehicle_count = 0;
	uint32_t gui_count = 0;
	uint64_t generation = 0;
};

enum class World3DProductionFrameWitness : uint8_t {
	Begin,
	RedrawScreenRect,
	DrawDirtyBlocks,
	NetworkDrawChatMessage,
	DrawMouseCursor,
	End,
};

/**
 * This object is deliberately observational.  Its only production action is
 * posting a Ctrl+F3 NSEvent to the existing Cocoa window; it never invokes a
 * World3D, delegate, view, or paint entry point itself.
 */
class World3DProductionCycleProbe {
public:
	void Tick(VideoDriver_Cocoa *driver, bool normal_game, bool package_admitted, bool world3d_active, bool miniaturized);
	void WitnessKeyDown(bool ctrl_f3, bool world3d_active);
	void WitnessUpdateWindows(const World3DProductionSnapshot &snapshot);
	void WitnessFrame(World3DProductionFrameWitness witness);
	void WitnessClassicQueued(bool miniaturized, bool world3d_active, uint32_t width, uint32_t height, uint32_t pitch, uint64_t generation);
	void WitnessClassicCompleted(bool miniaturized, bool world3d_active, uint32_t width, uint32_t height, uint32_t pitch, uint64_t layer_identity, uint64_t content_identity, uint64_t payload_hash);
	void WitnessPresentOwner(World3DRuntimeOwner *owner, uint64_t borrowed_host_identity, uint64_t generation);
	void WitnessShutdown(World3DRuntimeOwner *owner, bool shutdown_succeeded, uint64_t generation, uint64_t cocoa_window_identity);
	void WitnessAppKit(const char *notification);

	bool TakeFailure(std::string &error);
	bool ShouldExit() const;
	bool IsEnabled() const;

private:
	void Configure();
	void Fail(const char *code, const char *detail);
	void Complete();
	bool PostCtrlF3(VideoDriver_Cocoa *driver);
};

World3DProductionCycleProbe &GetWorld3DProductionCycleProbe();
bool IsWorld3DProductionCycleProbeEnabled();
bool World3DProductionCycleProbeSelfTest();

#endif /* WORLD3D_PRODUCTION_CYCLE_PROBE_H */
