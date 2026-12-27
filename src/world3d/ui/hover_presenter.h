/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_UI_HOVER_PRESENTER_H
#define WORLD3D_UI_HOVER_PRESENTER_H
#include "scene.h"
#include "text_mesh.h"
#include "../picking/hover_highlight.h"
namespace World3D::UI {
inline constexpr uint32_t HoverToggleControl = 8000;
inline constexpr uint32_t InfoPanelControl = 8100, InfoCloseControl = 8101;
struct InfoPanelText { TextRun title, close; std::vector<TextRun> rows; };
size_t InfoPageRows(Backend::SurfaceExtent, uint8_t scale);
Backend::Status AppendInfoPanel(UiScene &, const Content::VoxelPack &, const InfoPanelText &, uint8_t scale = 1, size_t first_row = 0);
Backend::Status AppendVoxelLabel(UiScene &, const TextRun &, uint32_t id, UiRect, float depth, float max_height = 14);
Backend::Result<UiScene> BuildWorldHud(const Content::VoxelPack &, Backend::SurfaceExtent,
	Frontend::SceneStamp, const TextRun &toggle, const std::optional<TextRun> &tooltip = {}, uint8_t scale = 1);
/** Copied identity and monotonic timing; no native queries or window ownership. */
class HoverPresenter {
public:
	void Observe(std::optional<Picking::PickResult>, uint64_t monotonic_ms);
	void Reset();
	void SetTintEnabled(bool enabled) { this->tint_enabled = enabled; }
	bool TintEnabled() const { return this->tint_enabled; }
	bool TooltipReady(uint64_t monotonic_ms) const;
	std::optional<Picking::HoverRenderItem> Tint(bool accessible = true) const;
	const std::optional<Picking::PickResult> &Current() const { return this->current; }
private:
	std::optional<Picking::PickResult> current;
	uint64_t since = 0, last_time = 0;
	bool tint_enabled = true;
};
}
#endif
