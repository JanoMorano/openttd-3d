/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "world_input.h"

namespace World3D::Frontend {
void WorldInput::QueueFrame(SceneStamp stamp, const CameraFrame &camera, std::shared_ptr<const std::vector<PresentedPickTriangle>> source)
{
	this->stamp = {}; this->queued_stamp = stamp; this->queued_camera = camera; this->queued_source = std::move(source);
}
bool WorldInput::CommitPresented(SceneStamp stamp)
{
	if (!this->queued_camera || stamp.surface_generation != this->queued_stamp.surface_generation ||
		stamp.scene_revision != this->queued_stamp.scene_revision || stamp.world_epoch != this->queued_stamp.world_epoch) return false;
	const auto camera = *this->queued_camera; auto source = std::move(this->queued_source);
	this->queued_camera.reset(); this->queued_stamp = {};
	return this->PresentFrame(stamp, camera, std::move(source));
}
bool WorldInput::PresentFrame(SceneStamp stamp, const CameraFrame &camera, std::shared_ptr<const std::vector<PresentedPickTriangle>> source)
{
	if (!source || !camera.extent.IsValid() || camera.surface_generation != stamp.surface_generation ||
		!stamp.surface_generation || !stamp.scene_revision || !stamp.world_epoch ||
		!ScreenPointToRay(camera.matrices, camera.extent.drawable_width, camera.extent.drawable_height, 0, 0)) {
		this->Reset(); return false;
	}
	if (source != this->source && !this->Present(stamp, *source)) return false;
	this->stamp = stamp; this->camera = camera; this->source = std::move(source); return true;
}
std::optional<Picking::PickResult> WorldInput::PickPresented(const UI::UiInputResult &input, SceneStamp stamp) const
{
	if (!this->camera || !input.world) return {};
	const auto &point = input.world->point; const auto extent = this->camera->extent;
	if (!std::isfinite(point.x) || !std::isfinite(point.y) || point.x < 0 || point.y < 0 ||
		point.x >= extent.logical_width || point.y >= extent.logical_height) return {};
	const auto pixel = Backend::ToDrawable(point, extent);
	const auto ray = ScreenPointToRay(this->camera->matrices, extent.drawable_width, extent.drawable_height, pixel.x, pixel.y);
	return ray ? this->PickPresented(*ray, input, stamp) : std::nullopt;
}
bool WorldInput::Present(SceneStamp next, std::span<const PresentedPickTriangle> source)
{
	this->Reset();
	if (!next.surface_generation || !next.scene_revision || !next.world_epoch) return false;
	std::vector<PresentedPickTriangle> triangles;
	std::vector<Bounds3> bounds;
	for (const auto &triangle : source) {
		if (!triangle.key.IsValid() || triangle.layer > Picking::PickLayer::Gizmo) return false;
		for (Vec3 point : triangle.positions) if (!IsFinite(point)) return false;
		const auto [a, b, c] = triangle.positions;
		const double nx = (double(b.y) - a.y) * (double(c.z) - a.z) - (double(b.z) - a.z) * (double(c.y) - a.y);
		const double ny = (double(b.z) - a.z) * (double(c.x) - a.x) - (double(b.x) - a.x) * (double(c.z) - a.z);
		const double nz = (double(b.x) - a.x) * (double(c.y) - a.y) - (double(b.y) - a.y) * (double(c.x) - a.x);
		if (std::hypot(nx, ny, nz) == 0) return false;
		if (!triangle.visible) continue;
		Bounds3 box{a, a};
		for (Vec3 p : {b, c}) {
			box.min = {std::min(box.min.x, p.x), std::min(box.min.y, p.y), std::min(box.min.z, p.z)};
			box.max = {std::max(box.max.x, p.x), std::max(box.max.y, p.y), std::max(box.max.z, p.z)};
		}
		triangles.push_back(triangle); bounds.push_back(box);
	}
	auto index = Picking::PickBvh::Build(bounds); if (!index) return false;
	this->triangles = std::move(triangles); this->index = std::move(*index); this->stamp = next;
	return true;
}

std::optional<Picking::PickResult> WorldInput::PickPresented(const Ray3 &ray, const UI::UiInputResult &input, SceneStamp current) const
{
	if (!this->stamp.world_epoch || current.surface_generation != this->stamp.surface_generation ||
		current.scene_revision != this->stamp.scene_revision || current.world_epoch != this->stamp.world_epoch ||
		input.consumed || input.cancel_world || input.pointer_over_ui || input.action || !input.world || !Picking::ValidPickRay(ray)) return {};
	const auto &event = *input.world;
	if (!std::isfinite(event.point.x) || !std::isfinite(event.point.y)) return {};
	if (event.kind != UI::UiEventKind::Move &&
		((event.kind != UI::UiEventKind::Down && event.kind != UI::UiEventKind::Up) || event.button != UI::UiButton::Left)) return {};
	if (this->camera) {
		const auto extent = this->camera->extent;
		if (event.point.x < 0 || event.point.y < 0 || event.point.x >= extent.logical_width || event.point.y >= extent.logical_height) return {};
		const auto pixel = Backend::ToDrawable(event.point, extent);
		const auto expected = ScreenPointToRay(this->camera->matrices, extent.drawable_width, extent.drawable_height, pixel.x, pixel.y);
		const auto same = [](Vec3 a, Vec3 b) { return a.x == b.x && a.y == b.y && a.z == b.z; };
		if (!expected || !same(ray.origin, expected->origin) || !same(ray.direction, expected->direction)) return {};
	}
	std::vector<Picking::PickCandidate> candidates;
	for (uint32_t i : this->index.Query(ray)) {
		const auto &triangle = this->triangles[i]; const auto &p = triangle.positions;
		if (const auto hit = Picking::RayTriangle(ray, p[0], p[1], p[2])) {
			if (this->camera) {
				const std::array<double, 4> point{hit->point.x, hit->point.y, hit->point.z, 1};
				std::array<double, 4> view{}, clip{};
				for (size_t r = 0; r < 4; ++r) for (size_t c = 0; c < 4; ++c) view[r] += this->camera->matrices.view.values[c * 4 + r] * point[c];
				for (size_t r = 0; r < 4; ++r) for (size_t c = 0; c < 4; ++c) clip[r] += this->camera->matrices.projection.values[c * 4 + r] * view[c];
				if (clip[3] <= 0 || clip[2] < 0 || clip[2] > clip[3] || std::abs(clip[0]) > clip[3] || std::abs(clip[1]) > clip[3]) continue;
			}
			candidates.push_back({{triangle.key, triangle.layer, hit->distance, hit->point, hit->normal, triangle.tile, triangle.subobject}, true});
		}
	}
	return Picking::SelectPick(candidates, {Backend::PointerConsumer::World});
}

void WorldInput::Reset()
{
	this->stamp = {}; this->triangles.clear(); this->index = {}; this->camera.reset(); this->source.reset();
	this->queued_stamp = {}; this->queued_camera.reset(); this->queued_source.reset();
}
}
