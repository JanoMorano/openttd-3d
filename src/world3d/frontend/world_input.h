/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_WORLD_INPUT_H
#define WORLD3D_FRONTEND_WORLD_INPUT_H
#include "../ui/input.h"
#include "../picking/pick_bvh.h"

namespace World3D::Frontend {
/** Exact world-space facet from the displayed mesh, with owned semantic metadata. */
struct PresentedPickTriangle {
	std::array<Vec3, 3> positions;
	RenderObjectKey key;
	Picking::PickLayer layer = Picking::PickLayer::Terrain;
	Picking::PickTile tile;
	uint32_t subobject = 0;
	bool visible = true;
};

/** Render-owner CPU picking. Publication is admitted only after native Present succeeds. */
class WorldInput {
public:
	bool Present(SceneStamp, std::span<const PresentedPickTriangle>);
	bool PresentFrame(SceneStamp, const CameraFrame &, std::shared_ptr<const std::vector<PresentedPickTriangle>>);
	void QueueFrame(SceneStamp, const CameraFrame &, std::shared_ptr<const std::vector<PresentedPickTriangle>>);
	bool CommitPresented(SceneStamp);
	std::optional<Picking::PickResult> PickPresented(const Ray3 &, const UI::UiInputResult &, SceneStamp) const;
	std::optional<Picking::PickResult> PickPresented(const UI::UiInputResult &, SceneStamp) const;
	void Reset(); ///< Owner calls on camera/surface/world/focus retirement, before any further input.
private:
	SceneStamp stamp{};
	std::vector<PresentedPickTriangle> triangles;
	Picking::PickBvh index;
	std::optional<CameraFrame> camera;
	std::shared_ptr<const std::vector<PresentedPickTriangle>> source;
	SceneStamp queued_stamp{};
	std::optional<CameraFrame> queued_camera;
	std::shared_ptr<const std::vector<PresentedPickTriangle>> queued_source;
};
}
#endif
