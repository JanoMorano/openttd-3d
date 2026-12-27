/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */

/** @file win32_world3d.h The Windows video driver that shows the voxel world behind the original GUI. */

#ifndef VIDEO_WIN32_WORLD3D_H
#define VIDEO_WIN32_WORLD3D_H

#include "cocoa/world3d_runtime_owner.h"
#include "cocoa/world3d_landscape_runtime.h"
#include "cocoa/world3d_gui_runtime_overlay.h"
#include "win32_v.h"
#include <optional>

/**
 * GDI driver whose GUI pixels are composited over the Direct3D world.
 *
 * The world is presented to one child window covering the client area. The
 * child never takes input, and it is hidden whenever the plain GDI picture has
 * to show, such as after a renderer failure.
 */
class VideoDriver_Win32World3D : public VideoDriver_Win32GDI {
public:
	void Stop() override;
	void MainLoop() override;
	std::string_view GetName() const override { return "win32-voxel"; }

	bool CaptureComposedViewport(std::vector<Colour> &pixels, Dimension &size) override;
	bool InspectWorld3DTerrain(int x, int y) override;
	Point World3DPlacementPoint(int x, int y) override;
	bool FocusWorld3DSelection() override;
	bool NavigateWorld3DSelection(World3D::Picking::SelectionAction action) override;
	bool ToggleWorld3DHover() override;

	bool BeginOverlayCollection();
	bool IsOverlayCollecting() const;
	void EndOverlayCollection();

protected:
	void Paint() override;
	void CheckPaletteAnim() override;
	void InputLoop() override;
	bool AllocateBackingStore(int w, int h, bool force = false) override;
	bool FilterMessage(UINT msg, WPARAM wparam, LPARAM lparam) override;
	void PointerMoved() override;

private:
	HWND host = nullptr; ///< Child window the engine presents to.
	std::unique_ptr<World3DRuntimeOwner> owner;
	std::unique_ptr<World3DLandscapeRuntime> landscape;
	std::shared_ptr<const World3D::Snapshot::WorldSnapshot> landscape_source;
	std::optional<World3D::CameraMatrices> landscape_camera;
	std::unique_ptr<World3DGuiRuntimeOverlayCollector> overlay;
	std::optional<World3DGuiPaletteSample> gui_palette;
	std::optional<World3DRuntimeCamera> camera;
	uint64_t gui_palette_revision = 0;
	uint64_t palette_source_epoch = 0;
	uint64_t generation_ticket = 0;
	uint64_t generation_frame = 0;
	std::chrono::steady_clock::time_point navigation_time{};
	std::chrono::steady_clock::time_point log_start{};
	std::chrono::steady_clock::duration log_slowest{};
	uint32_t log_frames = 0;
	bool runtime_active = false;
	bool runtime_failed = false;
	bool runtime_pending = true; ///< The renderer has to be created before the next tick.
	bool frame_discarded = false;
	bool classic_redraw_pending = false;

	bool PrepareHost();
	World3D::Backend::SurfaceExtent Extent() const;
	void InitialiseRuntime();
	void ShutdownRuntime();
	void Synchronise();
	void Fail(std::string_view reason);
	void CancelOverlay();
	bool DiscardFrame();
	bool FinalizeOverlay();
	bool PresentOverlay();
	void LogFrame(std::chrono::steady_clock::time_point start);
	void RestoreClassic();
};

/** The factory for the driver; it is chosen by the voxel package only, never probed. */
class FVideoDriver_Win32World3D : public DriverFactoryBase {
public:
	FVideoDriver_Win32World3D() : DriverFactoryBase(Driver::Type::Video, 0, "win32-voxel", "Win32 Direct3D Voxel World Driver") {}
	std::unique_ptr<Driver> CreateInstance() const override { return std::make_unique<VideoDriver_Win32World3D>(); }
};

#endif /* VIDEO_WIN32_WORLD3D_H */
