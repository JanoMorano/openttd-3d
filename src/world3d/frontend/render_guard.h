/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file render_guard.h Monotonic witnesses; V2 never resets away Classic work. */
#ifndef WORLD3D_FRONTEND_RENDER_GUARD_H
#define WORLD3D_FRONTEND_RENDER_GUARD_H
#include "../backend/result.h"
#include <array>
#include <atomic>
#include <cstdint>

namespace World3D::Frontend {
enum class ClassicWork : uint8_t { WorldRaster, GuiRaster, GuiUpload, SystemSprites };
struct RenderTrace {
	std::array<uint64_t, 4> classic{};
	uint64_t native_ticks = 0, native_presents = 0;
	bool voxel_enabled = false;
};

class ClassicRenderGuard {
public:
	Backend::Status EnableVoxelMode(bool original_gui = false);
	bool VoxelEnabled() const { return this->enabled.load(); }
	bool OriginalGuiEnabled() const { return this->VoxelEnabled() && this->original_gui.load(); }
	bool VoxelUiEnabled() const { return this->VoxelEnabled() && !this->original_gui.load(); }
	bool RecordClassicWork(ClassicWork work);
	void RecordNativeTick() { ++this->ticks; }
	void RecordNativePresent() { ++this->presents; }
	RenderTrace Trace() const;
	Backend::Status CheckNoClassicWork() const;
	Backend::Status ValidateNativeRun() const;
private:
	std::atomic<bool> enabled{false};
	std::atomic<bool> original_gui{false};
	std::array<std::atomic<uint64_t>, 4> classic{};
	std::atomic<uint64_t> ticks{0}, presents{0};
};

ClassicRenderGuard &ProcessRenderGuard();
}
#endif
