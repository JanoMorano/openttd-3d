#ifndef WORLD3D_PRODUCTION_CYCLE_VALIDATION_H
#define WORLD3D_PRODUCTION_CYCLE_VALIDATION_H

#include "world3d_production_cycle_probe.h"
#include "world3d_runtime_owner.h"

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string_view>

struct W02_015_FrameValidator {
	uint32_t mask = 0;
	uint64_t snapshot = 0;
	bool complete = false;
	bool Observe(World3DProductionFrameWitness event, uint64_t current_snapshot)
	{
		const uint32_t bit = 1u << static_cast<uint32_t>(event);
		if (event == World3DProductionFrameWitness::Begin) { if (this->mask != 0 || current_snapshot == 0) return false; this->mask = bit; this->snapshot = current_snapshot; this->complete = false; return true; }
		if (this->mask != bit - 1u || this->snapshot != current_snapshot) return false;
		this->mask |= bit; if (event == World3DProductionFrameWitness::End) { this->mask = 0; this->complete = true; } return true;
	}
};

inline bool W02_015_SameSnapshot(const World3DProductionSnapshot &a, const World3DProductionSnapshot &b)
{
	return a.map_seal == b.map_seal && a.main_window_identity == b.main_window_identity && a.main_viewport_identity == b.main_viewport_identity && a.screen_identity == b.screen_identity && a.view_identity == b.view_identity && a.vehicle_hash == b.vehicle_hash && a.gui_hash == b.gui_hash && a.map_width == b.map_width && a.map_height == b.map_height && a.vehicle_count == b.vehicle_count && a.gui_count == b.gui_count && a.generation == b.generation;
}
inline bool W02_015_ValidSnapshot(const World3DProductionSnapshot &base, const World3DProductionSnapshot &previous, const World3DProductionSnapshot &current)
{
	return current.map_width == 512 && current.map_height == 512 && current.tick > 0 && current.map_seal && current.main_window_identity && current.main_viewport_identity && current.screen_identity && current.view_identity && current.generation && current.tick >= previous.tick && W02_015_SameSnapshot(base, current);
}
inline bool W02_015_SamePresent(const World3DRuntimeFrameWitness &a, const World3DRuntimeFrameWitness &b)
{
	return a.generation == b.generation && a.root_identity == b.root_identity && a.render_system_identity == b.render_system_identity && a.workspace_identity == b.workspace_identity && a.readback_workspace_identity == b.readback_workspace_identity && a.overlay_identity == b.overlay_identity && a.native_window_identity == b.native_window_identity && a.host_view_identity == b.host_view_identity && a.engine == b.engine && a.render_system == b.render_system && a.workspace == b.workspace && a.renderer_children == b.renderer_children && a.native_windows == b.native_windows && a.active == b.active;
}
inline bool W02_015_ValidPresent(const World3DRuntimeFrameWitness &w, const World3DRuntimeFrameWitness &base, uint64_t cycle, uint64_t generation, uint64_t host, bool frame_complete)
{
	return frame_complete && w.generation == generation && w.host_view_identity == host && w.upload_sequence == cycle && w.render_sequence == cycle && w.present_sequence == cycle && w.engine && w.render_system && w.workspace && w.native_windows == 1 && w.active == 1 && W02_015_SamePresent(base, w);
}
struct W02_015_ClassicValidator { uint32_t width = 0, height = 0, pitch = 0; uint64_t layer = 0, content = 0, generation = 0; bool queued = false; bool Complete(uint32_t w, uint32_t h, uint32_t p, uint64_t l, uint64_t c, uint64_t g) { if (!this->queued || !w || !h || p < w || !l || !c) return false; if (!this->layer) { this->width=w; this->height=h; this->pitch=p; this->layer=l; this->content=c; this->generation=g; return true; } return this->width==w && this->height==h && this->pitch==p && this->layer==l && this->content==c && this->generation==g; } };
inline bool W02_015_ValidCleanup(const World3DRuntimeCleanupWitness &w, uint32_t native_windows)
{
	return w.generation == 0 && w.upload_sequence == 100 && w.render_sequence == 100 && w.present_sequence == 100 && w.root_identity == 0 && w.render_system_identity == 0 && w.workspace_identity == 0 && w.readback_workspace_identity == 0 && w.overlay_identity == 0 && w.native_window_identity == 0 && w.host_view_identity == 0 && w.engine == 0 && w.render_system == 0 && w.workspace == 0 && w.renderer_children == 0 && w.active == 0 && w.native_windows == native_windows && w.destroy_completed == 1 && w.library_close_completed == 1;
}
inline bool W02_015_TimedOut(std::chrono::steady_clock::duration total, std::chrono::steady_clock::duration state) { return total > std::chrono::seconds(240) || state > std::chrono::seconds(5); }
/** Observed production facts; no field is a policy default. */
struct W02_015_Admission {
	bool exact_gate, core_phase, exact_cycles, exact_timeout, package_requested, exit_on_complete;
	bool absolute_paths, descendant, exact_bundle, exact_executable, normal_game, owner;
	bool inactive, one_window, stable_adapter, opengfx;
};
inline bool W02_015_ValidAdmission(const W02_015_Admission &a)
{
	return a.exact_gate && a.core_phase && a.exact_cycles && a.exact_timeout && a.package_requested && a.exit_on_complete &&
		a.absolute_paths && a.descendant && a.exact_bundle && a.exact_executable && a.normal_game && a.owner &&
		a.inactive && a.one_window && a.stable_adapter && a.opengfx;
}

/** Screenshot evidence is physical-window evidence, never a semantic buffer proof. */
struct W02_015_WindowVisibility {
	bool attached, visible, on_screen, key, main, miniaturized, app_active, active_window, frontmost;
};
inline bool W02_015_ValidScreenshotVisibility(const W02_015_WindowVisibility &v)
{
	return v.attached && v.visible && v.on_screen && v.key && v.main && !v.miniaturized && v.app_active && v.active_window && v.frontmost;
}
inline bool W02_015_CoreDisruption(std::string_view event) { return event == "NSWindowDidResizeNotification" || event == "NSWindowWillMiniaturizeNotification" || event == "NSWindowDidDeminiaturizeNotification" || event == "NSWindowDidEnterFullScreenNotification" || event == "NSWindowDidExitFullScreenNotification" || event == "NSViewDidChangeBackingProperties"; }
inline bool W02_015_AtomicWrite(const std::filesystem::path &path, std::string_view text)
{
	const auto tmp = path.string() + ".tmp"; { std::ofstream out(tmp, std::ios::binary | std::ios::trunc); if (!out) return false; out.write(text.data(), text.size()); out.flush(); if (!out) return false; } std::error_code rename_error; std::filesystem::rename(tmp, path, rename_error); if (rename_error) { std::error_code ignored; std::filesystem::remove(tmp, ignored); return false; } return true;
}
#endif
