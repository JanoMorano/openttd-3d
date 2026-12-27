/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "progress_presenter.h"
#include "menu_presenter.h"
namespace World3D::UI {
namespace {
bool CanCancel(const Frontend::GenerationProgress &p) { return !p.finished && !p.aborted && !p.error; }
Backend::Status AddProgressText(UiScene &scene, const TextRun &run, uint32_t id, UiRect rect, float z, float height)
{
	const auto built = BuildTextMesh(run, 1, 1.5f); if (!built) return built.GetError();
	if (!built.Value().mesh) return Backend::Error(Backend::ErrorCategory::MissingResource, "copied progress text is empty");
	auto mesh = *built.Value().mesh; const auto &bounds = mesh.bounds;
	const float w = bounds.max.x - bounds.min.x, h = bounds.max.y - bounds.min.y;
	const float lines = 1 + std::count(run.text.begin(), run.text.end(), '\n');
	const float scale = std::min({height * lines / h, rect.width / std::max(w, float(run.width)), rect.height / h});
	Scene::RenderTransform transform; transform.scale = {scale, scale, 1};
	transform.translation = {rect.x + (rect.width - w * scale) / 2 - bounds.min.x * scale,
		float(scene.camera.extent.logical_height) - rect.y - (rect.height - h * scale) / 2 - bounds.max.y * scale, z};
	const auto world = Scene::BuildRenderBounds(bounds, transform);
	if (!world) return Backend::Error(Backend::ErrorCategory::InvalidData, "progress text bounds invalid");
	const auto index = scene.meshes.size(); scene.meshes.push_back({"progress_text_" + std::to_string(id), std::move(mesh)});
	scene.elements.push_back({id, index, rect, transform, world->world, {}, false, false, false, UiControlKind::Decoration});
	return Backend::Status::Ok();
}
}
Backend::Result<UiScene> ProgressPresenter::Present(const Frontend::GenerationProgress &p) const
{
	if (p.ticket == 0 || p.stage >= 13 || p.percent > 100 || p.completed > p.total || (p.finished && p.aborted) ||
		(this->scale != 1 && this->scale != 2) || this->extent.logical_width < 640 || this->extent.logical_height < 400 || this->stamp.world_epoch != 0)
		return Backend::Error(Backend::ErrorCategory::InvalidData, "invalid copied progress view");
	const float w = this->extent.logical_width, h = this->extent.logical_height;
	const uint32_t action = CanCancel(p) ? 601 : 602;
	const bool focus = this->focused == 0 || this->focused == action;
	const std::vector<UiControl> controls{
		{600, "panel", {UiAnchor::TopLeft, 32, 32, w - 64, h - 64, 0, 6}, true, false, true, UiControlKind::Panel},
		{action, "button", {UiAnchor::TopLeft, w / 2 - 140, h - 90, 280, 36, float(focus ? 18 : 12), 8}, true, focus, false, UiControlKind::Button, 600}};
	const auto built = BuildUiScene(this->pack, this->extent, this->stamp, controls); if (!built) return built.GetError(); auto scene = built.Value();
	for (auto &e : scene.elements) {
		ReflowMenuBevel(scene.meshes[e.mesh_index].descriptor, e.logical_bounds);
		if (e.id == action) for (auto &colour : scene.meshes[e.mesh_index].descriptor.colours) for (size_t c = 0; c < 3; ++c)
			colour[c] *= focus ? 1 : this->hovered == action ? 0.95f : 0.78f;
	}
	const auto heading = AddProgressText(scene, this->text.heading, 10600, {48, 56, w - 96, 54}, 12, 22 * this->scale); if (!heading) return heading.GetError();
	if (!p.error && !p.aborted) {
		const auto percent = AddProgressText(scene, this->text.percent, 10601, {48, 132, w - 96, 42}, 12, 22 * this->scale); if (!percent) return percent.GetError();
		const auto counts = AddProgressText(scene, this->text.counts, 10602, {48, 184, w - 96, 36}, 12, 16 * this->scale); if (!counts) return counts.GetError();
	}
	if (!this->text.notice.text.empty()) {
		const auto notice = AddProgressText(scene, this->text.notice, 10603, {48, 236, w - 96, 48}, 12, 12 * this->scale); if (!notice) return notice.GetError();
	}
	const auto label = AddProgressText(scene, this->text.action, 10604, {w / 2 - 128, h - 87, 256, 30}, 29, 16 * this->scale); if (!label) return label.GetError();
	return scene;
}
std::optional<ProgressIntent> ProgressPresenter::Resolve(const Frontend::GenerationProgress &p, const UiAction &action)
{
	if (p.ticket == 0) return {};
	const bool cancel = CanCancel(p); const uint32_t id = cancel ? 601 : 602;
	if ((action.kind == UiActionKind::Activate && action.target == id) || (action.kind == UiActionKind::Cancel && action.target == 600))
		return cancel ? ProgressIntent::Cancel : ProgressIntent::Menu;
	return {};
}
}
