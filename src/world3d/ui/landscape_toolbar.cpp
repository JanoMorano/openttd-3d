/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "landscape_toolbar.h"
namespace World3D::UI {
bool LandscapeToolbar::Route(const UiInputResult &input, bool editor)
{
	using Frontend::LandscapeTool;
	if (input.cancel_world || (input.action && input.action->kind == UiActionKind::Cancel && input.action->target == 0)) {
		const bool changed = this->tool.kind != LandscapeTool::None; this->Reset(); return changed;
	}
	unsigned selected = 0;
	if (input.action && input.action->kind == UiActionKind::Activate && input.action->target > LandscapeToolControl && input.action->target <= LandscapeToolControl+8)
		selected = input.action->target-LandscapeToolControl;
	if (!input.consumed && input.world) {
		const auto &e = *input.world;
		if (e.kind == UiEventKind::KeyDown && !e.repeat && !e.shift && !e.control && !e.alt && !e.command && e.text.size() == 1 && e.text[0] >= '1' && e.text[0] <= '8') selected = e.text[0]-'0';
	}
	if (!selected || (!editor && selected >= unsigned(LandscapeTool::River))) return false;
	this->tool.kind = this->tool.kind == LandscapeTool(selected) ? LandscapeTool::None : LandscapeTool(selected);
	return true;
}
Backend::Status AppendLandscapeToolbar(UiScene &scene, const Content::VoxelPack &pack, const LandscapeToolbar &toolbar,
	std::span<const TextRun> labels, bool editor, uint8_t scale)
{
	if (!scene.world_hud || labels.size() != 8 || (scale != 1 && scale != 2) ||
		std::any_of(scene.elements.begin(),scene.elements.end(),[](const auto &e) { return e.id > LandscapeToolControl && e.id <= LandscapeToolControl+8; }))
		return Backend::Failure(Backend::ErrorCategory::InvalidData,"invalid or duplicate landscape toolbar");
	const float s = scale, gap = 4*s, x = 16*s, y = 64*s;
	const float width = (std::min(480*s,scene.camera.extent.logical_width-32*s)-3*gap)/4;
	std::array<UiControl,8> controls;
	for (unsigned i=0; i<8; ++i) controls[i] = {LandscapeToolControl+i+1,"button",
		{UiAnchor::TopLeft,x+(i%4)*(width+gap),y+(i/4)*36*s,width,32*s,12,8},
		editor || i<6, unsigned(toolbar.Current().kind)==i+1};
	auto built = BuildUiScene(pack,scene.camera.extent,scene.stamp,controls); if (!built) return built.GetError();
	for (auto &element : built.Value().elements) {
		const float shade = !element.enabled ? .42f : element.focused ? 1.f : .72f;
		auto mesh = built.Value().meshes[element.mesh_index]; mesh.model = "landscape_button_"+std::to_string(element.id);
		for (auto &colour : mesh.descriptor.colours) for (size_t c=0; c<3; ++c) colour[c] *= shade;
		element.mesh_index = built.Value().meshes.size(); built.Value().meshes.push_back(std::move(mesh));
	}
	for (unsigned i=0; i<8; ++i) {
		const auto &l = controls[i].layout;
		const auto result = AppendVoxelLabel(built.Value(),labels[i],8401+i,{l.x+6*s,l.y,l.width-12*s,l.height},21,14*s); if (!result) return result;
	}
	const auto offset = scene.meshes.size();
	for (auto &mesh : built.Value().meshes) scene.meshes.push_back(std::move(mesh));
	for (auto element : built.Value().elements) { element.mesh_index += offset; scene.elements.push_back(std::move(element)); }
	return Backend::Status::Ok();
}
}
