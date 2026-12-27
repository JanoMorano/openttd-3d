/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "input.h"
#include "../picking/ray_geometry.h"
namespace World3D::UI {
namespace {
bool Same(Frontend::SceneStamp a, Frontend::SceneStamp b)
{
	return a.surface_generation == b.surface_generation && a.scene_revision == b.scene_revision && a.world_epoch == b.world_epoch;
}
bool Focusable(const UiElement &element)
{
	return element.enabled && element.kind != UiControlKind::Decoration && element.kind != UiControlKind::Panel;
}
std::optional<Ray3> PointerRay(const UiScene &scene, Backend::LogicalPoint point)
{
	const auto extent = scene.camera.extent;
	const auto pixel = Backend::ToDrawable(point, extent);
	return ScreenPointToRay(scene.camera.matrices, extent.drawable_width, extent.drawable_height, pixel.x, pixel.y);
}
float SliderValue(const UiScene &scene, const UiElement &element, Backend::LogicalPoint point)
{
	const auto ray = PointerRay(scene, point);
	if (!ray || ray->direction.z == 0) return 0;
	const auto &bounds = element.world_bounds;
	const double t = (bounds.max.z - ray->origin.z) / ray->direction.z;
	return std::clamp(float((ray->origin.x + t * ray->direction.x - bounds.min.x) / (bounds.max.x - bounds.min.x)), 0.0f, 1.0f);
}
}
const UiElement *UiInputRouter::Element(uint32_t id) const
{
	if (!this->scene || id == 0) return nullptr;
	for (const auto &element : this->scene->elements) if (element.id == id) return &element;
	return nullptr;
}
bool UiInputRouter::Eligible(const UiElement &element) const
{
	return Focusable(element) && (this->modal == 0 || element.id == this->modal || element.modal_scope == this->modal);
}
const UiElement *UiInputRouter::Hit(Backend::LogicalPoint point) const
{
	const auto ray = PointerRay(*this->scene, point); if (!ray) return nullptr;
	const UiElement *nearest = nullptr; double distance = INFINITY;
	for (const auto &element : this->scene->elements) {
		if (element.kind == UiControlKind::Decoration || (this->modal != 0 && element.id != this->modal && element.modal_scope != this->modal)) continue;
		const auto hit = Picking::RayBoundsEntry(*ray, element.world_bounds);
		if (hit && *hit < distance) { nearest = &element; distance = *hit; }
	}
	return nearest;
}
void UiInputRouter::Reset()
{
	this->scene.reset(); this->pointer.reset(); this->modal = this->focused = this->hovered = this->pressed = 0;
	this->held_keys.clear(); this->world_buttons.clear(); this->active = true;
}
bool UiInputRouter::Present(std::shared_ptr<const UiScene> next)
{
	if (!next || next->stamp.surface_generation == 0 || next->stamp.scene_revision == 0 || !next->camera.extent.IsValid()) { this->Reset(); return true; }
	const bool changed = !this->scene || next->stamp.surface_generation != this->scene->stamp.surface_generation || next->stamp.world_epoch != this->scene->stamp.world_epoch;
	const auto *old_focus = this->Element(this->focused);
	const uint32_t old_text = old_focus && old_focus->kind == UiControlKind::TextField ? old_focus->id : 0;
	uint32_t modal = 0; float depth = -INFINITY;
	for (const auto &element : next->elements) if (element.modal && element.world_bounds.max.z > depth) { modal = element.id; depth = element.world_bounds.max.z; }
	const bool cancel = changed || modal != this->modal;
	if (changed) { this->held_keys.clear(); this->pointer.reset(); this->pressed = this->focused = 0; }
	if (cancel) { this->world_buttons.clear(); this->pressed = 0; }
	this->scene = std::move(next); this->modal = modal; this->hovered = 0;
	if (this->pointer) { const auto *hit = this->Hit(*this->pointer); this->hovered = hit ? hit->id : 0; }
	const auto *focus = this->Element(this->focused);
	if (!focus || !this->Eligible(*focus)) {
		this->focused = 0;
		for (const auto &element : this->scene->elements) if (element.focused && this->Eligible(element)) { this->focused = element.id; break; }
		if (this->focused == 0) for (const auto &element : this->scene->elements) if (this->Eligible(element)) { this->focused = element.id; break; }
	}
	const auto *pressed = this->Element(this->pressed);
	if (!pressed || !this->Eligible(*pressed)) this->pressed = 0;
	const auto *current = this->Element(this->focused);
	const bool text_changed = current && current->kind == UiControlKind::TextField && old_text != current->id;
	if (text_changed) this->world_buttons.clear();
	return cancel || text_changed;
}
UiInputResult UiInputRouter::Route(const UiInputEvent &event, Frontend::SceneStamp stamp)
{
	UiInputResult result;
	if (event.kind == UiEventKind::FocusLost) {
		this->active = false; this->pressed = this->hovered = 0; this->pointer.reset(); this->held_keys.clear(); this->world_buttons.clear();
		result.cancel_world = true; return result;
	}
	if (!this->scene || !Same(stamp, this->scene->stamp)) return result;
	if (event.kind == UiEventKind::FocusGained) { this->active = true; return result; }
	if (!this->active) return result;
	const auto forward = [&]() {
		if (this->modal == 0 && stamp.world_epoch != 0) { result.consumed = false; result.world = event; }
		return result;
	};
	const auto set_focus = [&](uint32_t id) {
		if (id == this->focused) return;
		this->focused = id;
		const auto *element = this->Element(id);
		if (element && element->kind == UiControlKind::TextField) { result.cancel_world = true; this->world_buttons.clear(); }
	};
	if (event.kind == UiEventKind::KeyDown || event.kind == UiEventKind::KeyUp) {
		const bool down = event.kind == UiEventKind::KeyDown;
		const bool first = down ? this->held_keys.insert(event.native_key).second : this->held_keys.erase(event.native_key) != 0;
		const auto *focus = this->Element(this->focused);
		if (event.key == UiKey::Tab) {
			if (down) {
				std::vector<uint32_t> ids; for (const auto &element : this->scene->elements) if (this->Eligible(element)) ids.push_back(element.id);
				const auto found = std::find(ids.begin(), ids.end(), this->focused);
				if (!ids.empty()) {
					const auto index = found == ids.end() ? 0 : size_t(found - ids.begin());
					set_focus(ids[(index + (event.shift ? ids.size() - 1 : 1)) % ids.size()]);
				}
			}
			return result;
		}
		if (event.key == UiKey::Escape || event.key == UiKey::Enter) {
			if (down && first && !event.repeat) {
				if (event.key == UiKey::Escape) result.action = UiAction{UiActionKind::Cancel, this->modal};
				else if (focus && this->Eligible(*focus)) result.action = UiAction{focus->kind == UiControlKind::TextField ? UiActionKind::Edit : UiActionKind::Activate, focus->id, event.key};
			}
			return result;
		}
		if (focus && (focus->kind == UiControlKind::TextField || focus->kind == UiControlKind::Slider)) {
			if (down && event.key != UiKey::Other && event.key != UiKey::None) result.action = UiAction{UiActionKind::Edit, focus->id, event.key};
			return result;
		}
		return forward();
	}
	if (event.kind == UiEventKind::Text) {
		const auto *focus = this->Element(this->focused);
		if (focus && focus->kind == UiControlKind::TextField && !event.text.empty() && event.text.size() <= 4096)
			result.action = UiAction{UiActionKind::Text, focus->id, UiKey::None, event.text};
		return result;
	}
	const auto extent = this->scene->camera.extent;
	const bool finite = std::isfinite(event.point.x) && std::isfinite(event.point.y);
	const bool inside = finite && event.point.x >= 0 && event.point.y >= 0 && event.point.x < extent.logical_width && event.point.y < extent.logical_height;
	this->pointer = inside ? std::optional(event.point) : std::nullopt;
	const auto *hit = inside ? this->Hit(event.point) : nullptr;
	this->hovered = hit ? hit->id : 0;
	result.pointer_over_ui = hit != nullptr;
	// Deliver captured navigation releases, but preserve current HUD occlusion for construction.
	if (event.kind == UiEventKind::Up && this->world_buttons.erase(event.button) != 0) return forward();
	if (event.kind == UiEventKind::Up && event.button == UiButton::Left) {
		const auto *pressed = this->Element(this->pressed); this->pressed = 0;
		if (pressed) {
			if (hit && hit->id == pressed->id && this->Eligible(*pressed) && pressed->kind != UiControlKind::Slider) result.action = UiAction{UiActionKind::Activate, pressed->id};
			return result;
		}
	}
	if (!this->world_buttons.empty()) {
		if (inside && event.kind == UiEventKind::Down && event.button != UiButton::None) this->world_buttons.insert(event.button);
		return inside ? forward() : result;
	}
	const auto *pressed = this->Element(this->pressed);
	if (pressed && event.kind == UiEventKind::Move) {
		if (finite && pressed->kind == UiControlKind::Slider) result.action = UiAction{UiActionKind::Adjust, pressed->id, UiKey::None, {}, SliderValue(*this->scene, *pressed, event.point)};
		return result;
	}
	if (!inside) return result;
	if (hit) {
		if (event.kind == UiEventKind::Down && event.button == UiButton::Left && this->Eligible(*hit)) {
			set_focus(hit->id); this->pressed = hit->id;
			if (hit->kind == UiControlKind::Slider) result.action = UiAction{UiActionKind::Adjust, hit->id, UiKey::None, {}, SliderValue(*this->scene, *hit, event.point)};
		}
		return result;
	}
	if (event.kind == UiEventKind::Down && this->modal == 0 && stamp.world_epoch != 0 && event.button != UiButton::None) this->world_buttons.insert(event.button);
	return forward();
}
}
