/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "hover_presenter.h"
namespace World3D::UI {
size_t InfoPageRows(Backend::SurfaceExtent extent, uint8_t scale)
{
	if (!extent.IsValid() || (scale != 1 && scale != 2)) return 0;
	const double space = double(extent.logical_height) - 172*scale;
	return space < 24*scale ? 0 : std::min<size_t>(10, size_t(space/(24*scale)));
}
Backend::Status AppendInfoPanel(UiScene &scene, const Content::VoxelPack &pack, const InfoPanelText &text, uint8_t scale, size_t first_row)
{
	const size_t capacity = InfoPageRows(scene.camera.extent, scale);
	if (!scene.world_hud || !capacity || text.rows.size() > 128 || first_row > text.rows.size() ||
		std::any_of(scene.elements.begin(), scene.elements.end(), [](auto &e) { return e.id == InfoPanelControl; }))
		return Backend::Failure(Backend::ErrorCategory::InvalidData, "invalid or duplicate information panel");
	const size_t row_count = std::min(capacity, text.rows.size() - first_row);
	const float s = scale, width = std::min(400*s, scene.camera.extent.logical_width - 64*s);
	const float x = scene.camera.extent.logical_width - 16*s - width, y = 64*s;
	const float height = std::min((100 + 24*row_count)*s, scene.camera.extent.logical_height - y - 16*s);
	const std::array<UiControl, 2> controls{{
		{InfoPanelControl, "panel", {UiAnchor::TopLeft, x, y, width, height, 0, 8}, true, false, false, UiControlKind::Panel},
		{InfoCloseControl, "button", {UiAnchor::TopLeft, x+width-116*s, y+height-40*s, 100*s, 28*s, 12, 8}, true, false}}};
	const auto built = BuildUiScene(pack, scene.camera.extent, scene.stamp, controls); if (!built) return built.GetError();
	const size_t offset = scene.meshes.size();
	for (const auto &mesh : built.Value().meshes) scene.meshes.push_back(mesh);
	for (auto element : built.Value().elements) { element.mesh_index += offset; scene.elements.push_back(element); }
	auto result = AppendVoxelLabel(scene, text.title, 8110, {x+12*s, y+8*s, width-24*s, 28*s}, 9, 17*s); if (!result) return result;
	const float row_height = (height-92*s)/std::max<size_t>(1, row_count);
	for (size_t i = 0; i < row_count; ++i) {
		result = AppendVoxelLabel(scene, text.rows[first_row+i], 8120+i, {x+12*s, y+40*s+row_height*i, width-24*s, row_height}, 9, 14*s); if (!result) return result;
	}
	return AppendVoxelLabel(scene, text.close, 8111, {x+width-108*s, y+height-40*s, 84*s, 28*s}, 21, 14*s);
}
Backend::Status AppendVoxelLabel(UiScene &scene, const TextRun &run, uint32_t id, UiRect rect, float depth, float max_height)
{
	if (rect.width <= 0 || rect.height <= 0 || max_height <= 0) return Backend::Failure(Backend::ErrorCategory::InvalidData, "invalid voxel label rectangle");
	const auto built = BuildTextMesh(run, 1, 1.5f); if (!built) return built.GetError();
	if (!built.Value().mesh) return Backend::Status::Ok();
	auto mesh = *built.Value().mesh; const auto &b = mesh.bounds;
	const float width = b.max.x - b.min.x, height = b.max.y - b.min.y;
	const float scale = std::min({max_height / height, rect.width / std::max(width, float(run.width)), rect.height / height});
	Scene::RenderTransform transform; transform.scale = {scale, scale, 1};
	transform.translation = {rect.x - b.min.x * scale,
		float(scene.camera.extent.logical_height) - rect.y - (rect.height - height * scale) / 2 - b.max.y * scale, depth};
	const auto bounds = Scene::BuildRenderBounds(b, transform); if (!bounds) return Backend::Failure(Backend::ErrorCategory::InvalidData, "invalid voxel label bounds");
	const size_t index = scene.meshes.size(); scene.meshes.push_back({"hud_text_" + std::to_string(id), std::move(mesh)});
	scene.elements.push_back({id, index, rect, transform, bounds->world, {}, false, false, false, UiControlKind::Decoration});
	return Backend::Status::Ok();
}
Backend::Result<UiScene> BuildWorldHud(const Content::VoxelPack &pack, Backend::SurfaceExtent extent, Frontend::SceneStamp stamp,
	const TextRun &toggle, const std::optional<TextRun> &tooltip, uint8_t scale)
{
	if (!stamp.world_epoch || (scale != 1 && scale != 2)) return Backend::Error(Backend::ErrorCategory::InvalidData, "world HUD requires its world and scale");
	const float s = scale;
	std::vector<UiControl> controls{{HoverToggleControl, "button", {UiAnchor::TopLeft, 16*s, 16*s, 180*s, 32*s, 12, 8}, true, true}};
	if (tooltip) controls.push_back({8002, "panel", {UiAnchor::BottomLeft, 16*s, 16*s, std::min(320*s, extent.logical_width-32*s), 64*s, 0, 8}, true, false, false, UiControlKind::Decoration});
	auto built = BuildUiScene(pack, extent, stamp, controls); if (!built) return built.GetError(); auto scene = std::move(built.Value());
	scene.world_hud = true;
	const auto label = AppendVoxelLabel(scene, toggle, 8001, {24*s, 16*s, 164*s, 32*s}, 21, 14*s); if (!label) return label.GetError();
	if (tooltip) {
		const auto status = AppendVoxelLabel(scene, *tooltip, 8003, {24*s, extent.logical_height-72*s, std::min(304*s, extent.logical_width-48*s), 40*s}, 9, 14*s);
		if (!status) return status.GetError();
	}
	return scene;
}
void HoverPresenter::Observe(std::optional<Picking::PickResult> hit, uint64_t time)
{
	if (hit && !Picking::ValidPick(*hit)) hit.reset();
	if (!hit || !this->current || hit->key != this->current->key || time < this->last_time) this->since = time;
	this->current = std::move(hit); this->last_time = time;
}
void HoverPresenter::Reset() { this->current.reset(); this->since = this->last_time = 0; }
bool HoverPresenter::TooltipReady(uint64_t time) const { return this->current && time >= this->since && time - this->since >= 250; }
std::optional<Picking::HoverRenderItem> HoverPresenter::Tint(bool accessible) const { return Picking::BuildHoverHighlight(this->current, this->tint_enabled, accessible); }
}
