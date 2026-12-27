/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "menu_presenter.h"
#include "../../table/strings.h"
namespace World3D::UI {
namespace {
constexpr std::array<bool, 6> ALLOWED{true, false, false, false, true, true};
constexpr std::array<StringID, 6> LABELS{STR_V2_M1_LANDSCAPE_PREVIEW, STR_V2_M1_FULL_GAME_LATER, STR_V2_M1_LOAD_LATER,
	STR_V2_M1_MULTIPLAYER_LATER, STR_V2_M1_SETTINGS, STR_V2_M1_QUIT};
constexpr std::array<StringID, 6> REASONS{STR_V2_M1_UNAVAILABLE, STR_V2_M1_FULL_GAME_REASON, STR_V2_M1_LOAD_REASON,
	STR_V2_M1_MULTIPLAYER_REASON, STR_V2_M1_UNAVAILABLE, STR_V2_M1_UNAVAILABLE};
Backend::Error Invalid(std::string message) { return {Backend::ErrorCategory::InvalidData, std::move(message)}; }

/** Reflow the pinned M1 pack's one-cell bevel, not its complete geometry scale. */
void ReflowBevel(Scene::MeshDescriptor &mesh, UiRect rect)
{
	constexpr float cell = 0.125f, border = 8;
	const auto remap = [](float value, float low, float high, float length) {
		const float range = high - low, edge = border * range / length;
		if (value <= low + cell) return low + (value - low) * edge / cell;
		if (value >= high - cell) return high - (high - value) * edge / cell;
		return low + edge + (value - low - cell) * (range - 2 * edge) / (range - 2 * cell);
	};
	for (auto &point : mesh.positions) {
		point.x = remap(point.x, mesh.bounds.min.x, mesh.bounds.max.x, rect.width);
		point.y = remap(point.y, mesh.bounds.min.y, mesh.bounds.max.y, rect.height);
	}
}

Backend::Status AppendText(UiScene &scene, const std::map<StringID, TextRun> &texts, StringID id,
	uint32_t element_id, UiRect rect, float depth, float max_pixel_size, std::array<float, 4> colour)
{
	const auto found = texts.find(id);
	if (found == texts.end()) return Backend::Error(Backend::ErrorCategory::MissingResource, "copied localized menu text missing");
	auto text = BuildTextMesh(found->second, 1, 2.5f, colour); if (!text) return text.GetError();
	if (!text.Value().mesh) return Backend::Error(Backend::ErrorCategory::MissingResource, "menu label has no glyph geometry");
	auto mesh = std::move(*text.Value().mesh); const auto &box = mesh.bounds;
	const float width = box.max.x - box.min.x, height = box.max.y - box.min.y;
	const float pixel_size = std::min({max_pixel_size, rect.width / std::max(width, float(found->second.width)), rect.height / std::max(height, float(found->second.height))});
	Scene::RenderTransform transform;
	transform.scale = {pixel_size, pixel_size, 1};
	transform.translation = {rect.x + (rect.width - width * pixel_size) / 2 - box.min.x * pixel_size,
		float(scene.camera.extent.logical_height) - rect.y - (rect.height - height * pixel_size) / 2 - box.max.y * pixel_size, depth};
	const auto bounds = Scene::BuildRenderBounds(box, transform); if (!bounds) return Invalid("menu text transform invalid");
	const auto index = scene.meshes.size(); scene.meshes.push_back({"menu_text_" + std::to_string(element_id), std::move(mesh)});
	scene.elements.push_back({element_id, index, rect, transform, bounds->world, {}, false, false, false, UiControlKind::Decoration});
	return Backend::Status::Ok();
}
Backend::Status PoseDiorama(UiScene &scene, const Content::VoxelPack &pack, UiRect slot)
{
	const auto &island = *std::find_if(pack.models.begin(), pack.models.end(), [](const auto &m) { return m.id == "menu_island"; });
	const auto &tree = *std::find_if(pack.models.begin(), pack.models.end(), [](const auto &m) { return m.id == "menu_tree"; });
	if (!island.anchors.contains("tree") || !tree.anchors.contains("root")) return Backend::Error(Backend::ErrorCategory::MissingResource, "menu diorama attachment anchor missing");
	const auto a = island.anchors.at("tree"), b = tree.anchors.at("root"); const Vec3 offset{a.x - b.x, a.y - b.y, a.z - b.z};
	const Bounds3 group{island.bounds.min, {std::max(island.bounds.max.x, tree.bounds.max.x + offset.x),
		std::max(island.bounds.max.y, tree.bounds.max.y + offset.y), std::max(island.bounds.max.z, tree.bounds.max.z + offset.z)}};
	Scene::RenderTransform pose; pose.rotation = {0.3696438f, -0.2391176f, 0.0990458f, 0.8923991f}; // Y(-30) * X(45).
	const auto rotated = Scene::BuildRenderBounds(group, pose); if (!rotated) return Invalid("menu diorama rotation invalid");
	const auto &r = rotated->world;
	const float scale = std::min({slot.width / (r.max.x - r.min.x), slot.height / (r.max.y - r.min.y),
		scene.view.position.z * 0.32f / (r.max.z - r.min.z)});
	pose.scale = {scale, scale, scale};
	// Behind the control plane: no near-perspective expansion can clip the island.
	pose.translation = {slot.x + (slot.width - (r.max.x - r.min.x) * scale) / 2 - r.min.x * scale,
		float(scene.camera.extent.logical_height) - slot.y - slot.height + (slot.height - (r.max.y - r.min.y) * scale) / 2 - r.min.y * scale,
		-12 - r.max.z * scale};
	const auto group_matrix = Scene::BuildObjectMatrix(pose); if (!group_matrix) return Invalid("menu diorama pose invalid");
	for (auto &element : scene.elements) if (element.id == 10 || element.id == 11) {
		const auto &model = element.id == 10 ? island : tree; auto transform = pose;
		if (element.id == 11) transform.translation = *Scene::TransformPoint(*group_matrix, offset);
		const auto bounds = Scene::BuildRenderBounds(model.bounds, transform); const auto matrix = Scene::BuildObjectMatrix(transform);
		if (!bounds || !matrix) return Invalid("menu model pose invalid");
		element.transform = transform; element.world_bounds = bounds->world; element.anchors.clear();
		for (const auto &[name, point] : model.anchors) element.anchors.emplace(name, *Scene::TransformPoint(*matrix, point));
		auto &mesh = scene.meshes[element.mesh_index].descriptor;
		for (size_t i = 0; i < mesh.colours.size(); ++i) {
			const auto normal = mesh.normals[i]; const float shade = normal.y > 0 ? 1 : normal.z > 0 ? 0.82f : normal.x > 0 ? 0.65f : 0.55f;
			for (size_t c = 0; c < 3; ++c) mesh.colours[i][c] *= shade;
		}
	}
	return Backend::Status::Ok();
}
}
MenuState::MenuState()
{
	for (size_t i = 0; i < this->entries.size(); ++i) this->entries[i] = {ALLOWED[i], REASONS[i]};
}
void ReflowMenuBevel(Scene::MeshDescriptor &mesh, UiRect rect) { ReflowBevel(mesh, rect); }
std::array<MenuItem, 6> MenuPresenter::Items(Frontend::Phase phase, const MenuState &state)
{
	std::array<MenuItem, 6> items;
	for (size_t i = 0; i < items.size(); ++i) {
		const bool enabled = phase == Frontend::Phase::Menu && ALLOWED[i] && state.entries[i].enabled;
		items[i] = {200 + uint32_t(i), LABELS[i], enabled, enabled ? INVALID_STRING_ID : state.entries[i].reason == INVALID_STRING_ID ? REASONS[i] : state.entries[i].reason};
	}
	return items;
}
std::vector<StringID> MenuPresenter::RequiredTextIds()
{
	std::vector<StringID> ids{STR_V2_M1_TITLE, STR_V2_M1_DESCRIPTION};
	ids.insert(ids.end(), LABELS.begin(), LABELS.end()); ids.insert(ids.end(), REASONS.begin(), REASONS.end());
	std::sort(ids.begin(), ids.end()); ids.erase(std::unique(ids.begin(), ids.end()), ids.end()); return ids;
}
std::optional<MenuIntent> MenuPresenter::Resolve(Frontend::Phase phase, const MenuState &state, const UiAction &action)
{
	if (action.kind != UiActionKind::Activate) return {};
	for (const auto &item : Items(phase, state)) if (item.enabled && item.id == action.target) {
		if (item.id == MenuControlId(MenuChoice::Preview)) return MenuIntent::OpenPreview;
		if (item.id == MenuControlId(MenuChoice::Settings)) return MenuIntent::OpenSettings;
		if (item.id == MenuControlId(MenuChoice::Quit)) return MenuIntent::Quit;
	}
	return {};
}
Backend::Result<UiScene> MenuPresenter::Present(Frontend::Phase phase, const MenuState &state) const
{
	if (this->extent.logical_width < 640 || this->extent.logical_height < 400 || this->stamp.world_epoch != 0) return Invalid("M1 menu requires 640x400 logical content and no live world epoch");
	const auto items = Items(phase, state);
	uint32_t focus = 0;
	for (const auto &item : items) if (item.enabled && item.id == state.focused) focus = item.id;
	if (focus == 0) for (const auto &item : items) if (item.enabled) { focus = item.id; break; }
	const float w = this->extent.logical_width, h = this->extent.logical_height;
	const float margin = std::clamp(std::min(w, h) * 0.04f, 12.0f, 32.0f);
	const float board_w = std::min(w * (this->ui_scale == 1 ? 0.46f : 0.56f), 480.0f * this->ui_scale), board_h = std::min(h - 2 * margin, 600.0f);
	const float board_x = w - margin - board_w, board_y = (h - board_h) / 2;
	std::vector<UiControl> controls{{100, "panel", {UiAnchor::TopLeft, board_x, board_y, board_w, board_h, 0, 10}, true, false, false, UiControlKind::Panel},
		{10, "menu_island", {UiAnchor::TopLeft, margin, board_y + 80, board_x - 2 * margin, board_h - 100, 0, 12}, false, false, false, UiControlKind::Decoration},
		{11, "menu_tree", {UiAnchor::TopLeft, margin, board_y + 80, 40, 60, 0, 12}, false, false, false, UiControlKind::Decoration}};
	for (size_t i = 0; i < items.size(); ++i) {
		const auto &item = items[i]; const bool focused = item.id == focus;
		const float depth = item.enabled ? 18 + (focused ? 6 : 0) + (item.id == state.hovered ? 2 : 0) : 12;
		controls.push_back({item.id, "button", {UiAnchor::TopLeft, board_x + 24, board_y + board_h * (0.05f + 0.125f * i), board_w - 48, board_h * 0.10f, depth, 12}, item.enabled, focused});
	}
	const auto built = BuildUiScene(this->pack, this->extent, this->stamp, controls); if (!built) return built.GetError(); auto scene = built.Value();
	for (const auto &element : scene.elements) if (element.id == 100 || element.id == 200) ReflowBevel(scene.meshes[element.mesh_index].descriptor, element.logical_bounds);
	const auto posed = PoseDiorama(scene, this->pack, {margin, board_y + 100, board_x - 2 * margin, board_h - 130}); if (!posed) return posed.GetError();
	const auto title = AppendText(scene, this->text, STR_V2_M1_TITLE, 101, {margin, board_y + 20, board_x - 2 * margin, 60}, 18, 3.5f * this->ui_scale, {0.9f, 0.95f, 0.95f, 1});
	if (!title) return title.GetError();
	for (const auto &item : items) {
		auto &element = *std::find_if(scene.elements.begin(), scene.elements.end(), [&](const auto &e) { return e.id == item.id; });
		const float shade = item.enabled ? element.focused ? 1 : item.id == state.hovered ? 0.95f : 0.82f : item.id == state.hovered ? 0.52f : 0.42f;
		auto mesh = scene.meshes[element.mesh_index]; mesh.model = "menu_button_" + std::to_string(item.id);
		for (auto &colour : mesh.descriptor.colours) for (size_t c = 0; c < 3; ++c) colour[c] *= shade;
		element.mesh_index = scene.meshes.size(); scene.meshes.push_back(std::move(mesh));
		const auto rect = element.logical_bounds;
		const float z = element.world_bounds.max.z + 2;
		const auto label = AppendText(scene, this->text, item.label, 10000 + item.id, {rect.x + 12, rect.y + rect.height * 0.2f, rect.width - 24, rect.height * 0.55f},
			z, 2 * this->ui_scale, item.enabled ? std::array<float, 4>{1, 1, 1, 1} : std::array<float, 4>{0.62f, 0.68f, 0.70f, 1});
		if (!label) return label.GetError();
	}
	StringID explanation = state.notice == INVALID_STRING_ID ? STR_V2_M1_DESCRIPTION : state.notice;
	for (const auto &item : items) if (!item.enabled && item.id == state.hovered) explanation = item.reason;
	const auto footer = AppendText(scene, this->text, explanation, 102, {board_x + 24, board_y + board_h * 0.82f, board_w - 48, board_h * 0.13f}, 14, 1.3f * this->ui_scale, {0.78f, 0.85f, 0.85f, 1});
	if (!footer) return footer.GetError();
	return scene;
}
}
