/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_PROGRESS_PRESENTER_H
#define WORLD3D_UI_PROGRESS_PRESENTER_H
#include "input.h"
#include "text_mesh.h"
namespace World3D::UI {
struct ProgressText { TextRun heading, percent, counts, action, notice; };
enum class ProgressIntent { Cancel, Menu };
class ProgressPresenter {
public:
	ProgressPresenter(const Content::VoxelPack &pack, const ProgressText &text, Backend::SurfaceExtent extent,
		Frontend::SceneStamp stamp, uint8_t scale = 1, uint32_t focused = 0, uint32_t hovered = 0) :
		pack(pack), text(text), extent(extent), stamp(stamp), scale(scale), focused(focused), hovered(hovered) {}
	Backend::Result<UiScene> Present(const Frontend::GenerationProgress &) const;
	static std::optional<ProgressIntent> Resolve(const Frontend::GenerationProgress &, const UiAction &);
private:
	const Content::VoxelPack &pack;
	const ProgressText &text;
	Backend::SurfaceExtent extent;
	Frontend::SceneStamp stamp;
	uint8_t scale;
	uint32_t focused, hovered;
};
}
#endif
