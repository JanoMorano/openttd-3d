/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_COCOA_LANDSCAPE_RUNTIME_H
#define WORLD3D_COCOA_LANDSCAPE_RUNTIME_H
#include "../../world3d/landscape/landscape_scene.h"
#include "../../world3d/picking/terrain_inspection.h"
#include "../../world3d/picking/inspection_proxy_scene.h"
#include "../../world3d/picking/inspection_input.h"
#include "../../world3d/ui/construction_presenter.h"
class World3DRuntimeOwner;
struct World3DInspectionFeedback {
	std::optional<World3D::Picking::PickResult> hover;
	std::optional<World3D::Picking::InspectionTooltip> tooltip;
	std::optional<World3D::Picking::PickBound> selected;
	bool highlighted=false;
};
/** Resources attached to the existing Cocoa compositor; never owns a window. */
class World3DLandscapeRuntime {
public:
	World3DLandscapeRuntime(World3DRuntimeOwner &,const World3D::Backend::SurfaceExtent &,std::shared_ptr<const World3D::Snapshot::WorldSnapshot>);
	~World3DLandscapeRuntime();
	World3D::Backend::Status Prepare(std::shared_ptr<const World3D::Snapshot::WorldSnapshot>,const World3D::CameraMatrices &,bool inspection=false);
	World3D::Backend::Status Commit();
	World3D::Landscape::LandscapeSceneStats Statistics() const;
	uint64_t Epoch() const;
	bool MatchesSource(const World3D::Snapshot::WorldSnapshot &) const;
	bool ReadyForPresent() const;
	void CaptureInspection(World3D::Picking::TerrainInspectionFrame);
	std::vector<World3D::Picking::InspectionProxyView> InspectionProxies() const;
	std::optional<World3D::Picking::PickResult> PickScene(World3D::Backend::DrawablePoint,const World3D::Backend::SurfaceExtent &,uint32_t,uint32_t,uint64_t,
		const std::shared_ptr<const World3D::Snapshot::WorldSnapshot> &,bool under=false) const;
	void UpdateInput(uint64_t,World3D::Picking::InspectionInputFrame,const World3D::Backend::PointerCaptureController &,const World3D::Backend::SurfaceExtent &,uint32_t,uint32_t,uint64_t,const std::shared_ptr<const World3D::Snapshot::WorldSnapshot> &);
	void ToggleHover();
	std::optional<World3D::RenderObjectKey> Navigate(World3D::Picking::SelectionAction);
	const World3D::Picking::TerrainInspectionFrame &InspectionFrame() const;
	World3DInspectionFeedback InspectionFeedback() const;
	const std::optional<World3D::UI::ConstructionPreview> &ConstructionPreview() const;
	void SelectScene(const World3D::Picking::PickResult &,bool);
	std::optional<World3D::Bounds3> SelectionBounds() const;
	std::optional<World3D::Picking::PickTile> InspectTerrain(World3D::Backend::DrawablePoint,const World3D::Backend::SurfaceExtent &,uint32_t,uint32_t,uint64_t,
		const std::shared_ptr<const World3D::Snapshot::WorldSnapshot> &,bool under=false);
private:
	struct Impl;std::unique_ptr<Impl> impl;
};
#endif
