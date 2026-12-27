/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "scene.h"
#include "camera.h"
#include "../../3rdparty/nlohmann/json.hpp"
#include <set>
namespace World3D::UI {
namespace {
using Json = nlohmann::json;
Backend::Error Invalid(std::string message) { return {Backend::ErrorCategory::InvalidData, std::move(message)}; }
void Require(bool condition) { if (!condition) throw std::runtime_error("invalid compiled UI voxel data"); }
bool Identifier(std::string_view value)
{
	return !value.empty() && value.size() <= 48 && value[0] >= 'a' && value[0] <= 'z' &&
		std::all_of(value.begin(), value.end(), [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; });
}
void Fields(const Json &value, std::initializer_list<std::string_view> names)
{
	Require(value.is_object() && value.size() == names.size());
	for (auto name : names) Require(value.contains(name));
}
uint32_t Integer(const Json &value, uint32_t low, uint32_t high)
{
	Require(value.is_number_integer() && value >= low && value <= high); return value.get<uint32_t>();
}
Vec3 Point(const Json &value)
{
	Require(value.is_array() && value.size() == 3);
	for (const auto &coordinate : value) Require(coordinate.is_number() && std::isfinite(coordinate.get<double>()) && std::abs(coordinate.get<double>()) <= 65536);
	return {value[0].get<float>(), value[1].get<float>(), value[2].get<float>()};
}
float Linear(uint8_t byte)
{
	const float value = float(byte) / 255; return value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
}
bool Inside(Vec3 point, Bounds3 bounds)
{
	return point.x >= bounds.min.x && point.y >= bounds.min.y && point.z >= bounds.min.z &&
		point.x <= bounds.max.x && point.y <= bounds.max.y && point.z <= bounds.max.z;
}
}

Backend::Result<Content::VoxelPack> ReadUiVoxelPack(std::string_view bytes)
{
	if (bytes.empty() || bytes.size() > 64 * 1024 * 1024 || bytes.find('\0') != std::string_view::npos) return Invalid("UI pack byte bound or NUL invalid");
	try {
		std::array<std::set<std::string>, 10> seen;
		const auto input = Json::parse(bytes, [&](int depth, Json::parse_event_t event, Json &value) {
			Require(depth >= 0 && depth < 8);
			if (event == Json::parse_event_t::object_start) seen[depth + 1].clear();
			if (event == Json::parse_event_t::key) Require(seen[depth].insert(value.get<std::string>()).second);
			return true;
		});
		Fields(input, {"schema_version", "pack_id", "canonical_source_sha256", "palette", "models"});
		Require(Integer(input["schema_version"], 1, 1) == 1 && input["pack_id"] == "m1");
		Content::VoxelPack pack; pack.canonical_source_sha256 = input["canonical_source_sha256"].get<std::string>();
		Require(pack.canonical_source_sha256.size() == 64 && pack.canonical_source_sha256.find_first_not_of("0123456789abcdef") == std::string::npos);
		const auto &palette = input["palette"], &models = input["models"];
		Require(palette.is_array() && !palette.empty() && palette.size() <= 64 && models.is_array() && !models.empty() && models.size() <= 32);
		std::set<std::string> palette_ids, model_ids;
		for (const auto &entry : palette) {
			Fields(entry, {"id", "rgba"}); const auto name = entry["id"].get<std::string>();
			Require(Identifier(name) && palette_ids.insert(name).second && entry["rgba"].is_array() && entry["rgba"].size() == 4);
			std::array<uint8_t, 4> colour{};
			for (size_t i = 0; i < 4; ++i) colour[i] = Integer(entry["rgba"][i], 0, 255);
			Require(colour[3] == 255); pack.palette.push_back({name, colour});
		}
		size_t total_cells = 0;
		for (const auto &entry : models) {
			Fields(entry, {"id", "voxel_count", "bounds", "anchors", "vertices", "indices"});
			Content::VoxelModel model; model.id = entry["id"].get<std::string>();
			Require(Identifier(model.id) && model_ids.insert(model.id).second);
			const size_t cells = Integer(entry["voxel_count"], 1, 16384); total_cells += cells; Require(total_cells <= 65536);
			Fields(entry["bounds"], {"min", "max"}); model.bounds = {Point(entry["bounds"]["min"]), Point(entry["bounds"]["max"])};
			const auto &low = model.bounds.min, &high = model.bounds.max;
			Require(low.x < high.x && low.y < high.y && low.z < high.z);
			Require(entry["anchors"].is_object() && entry["anchors"].size() <= 16);
			for (const auto &[name, value] : entry["anchors"].items()) {
				const auto point = Point(value); Require(Identifier(name) && Inside(point, model.bounds)); model.anchors.emplace(name, point);
			}
			const auto &vertices = entry["vertices"], &indices = entry["indices"];
			Require(vertices.is_array() && vertices.size() >= 24 && vertices.size() <= cells * 24);
			Require(indices.is_array() && indices.size() >= 36 && indices.size() <= cells * 36 && indices.size() % 3 == 0);
			Bounds3 observed{}; model.vertices.reserve(vertices.size()); model.indices.reserve(indices.size());
			for (const auto &vertex : vertices) {
				Require(vertex.is_array() && vertex.size() == 7);
				const Vec3 p = Point(Json::array({vertex[0], vertex[1], vertex[2]})), n = Point(Json::array({vertex[3], vertex[4], vertex[5]}));
				// Low-poly solids carry slanted face normals, which no float32 round trip lands exactly on one;
				// the bound still rejects a zero, denormalised or unnormalised normal.
				const float square = n.x * n.x + n.y * n.y + n.z * n.z;
				Require(Inside(p, model.bounds) && std::isfinite(square) && std::abs(square - 1) <= 1e-5f);
				if (model.vertices.empty()) observed = {p, p};
				observed.min = {std::min(observed.min.x, p.x), std::min(observed.min.y, p.y), std::min(observed.min.z, p.z)};
				observed.max = {std::max(observed.max.x, p.x), std::max(observed.max.y, p.y), std::max(observed.max.z, p.z)};
				model.vertices.push_back({p, n, static_cast<uint8_t>(Integer(vertex[6], 0, pack.palette.size() - 1))});
			}
			Require(observed.min.x == low.x && observed.min.y == low.y && observed.min.z == low.z && observed.max.x == high.x && observed.max.y == high.y && observed.max.z == high.z);
			for (const auto &index : indices) model.indices.push_back(Integer(index, 0, model.vertices.size() - 1));
			for (size_t i = 0; i < model.indices.size(); i += 3) {
				const auto &a = model.vertices[model.indices[i]], &b = model.vertices[model.indices[i + 1]], &c = model.vertices[model.indices[i + 2]];
				const Vec3 u{b.position.x - a.position.x, b.position.y - a.position.y, b.position.z - a.position.z};
				const Vec3 v{c.position.x - a.position.x, c.position.y - a.position.y, c.position.z - a.position.z};
				const Vec3 cross{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
				Require(cross.x * a.normal.x + cross.y * a.normal.y + cross.z * a.normal.z > 0);
			}
			pack.models.push_back(std::move(model));
		}
		return pack;
	} catch (const std::exception &) { return Invalid("UI voxel pack schema/geometry invalid"); }
}

Backend::Result<UiScene> BuildUiScene(const Content::VoxelPack &pack, Backend::SurfaceExtent extent, Frontend::SceneStamp stamp, std::span<const UiControl> controls)
{
	if (!extent.IsValid() || extent.logical_width > 16384 || extent.logical_height > 16384 ||
		stamp.surface_generation == 0 || stamp.scene_revision == 0 || controls.empty() || controls.size() > 256) return Invalid("UI scene extent/stamp/control count invalid");
	const auto fixed_camera = BuildFixedUiCamera(extent, stamp.surface_generation); if (!fixed_camera) return Invalid("UI camera invalid");
	UiScene scene; scene.stamp = stamp; scene.camera = fixed_camera->frame; scene.view = fixed_camera->view;
	const float width = extent.logical_width, height = extent.logical_height;
	std::set<uint32_t> ids; std::map<std::string, size_t> mesh_ids;
	for (const auto &control : controls) {
		const auto &l = control.layout;
		if (control.id == 0 || !ids.insert(control.id).second || l.width <= 0 || l.height <= 0 || l.thickness <= 0 ||
			l.depth < 0 || l.depth + l.thickness >= scene.view.position.z / 2) return Invalid("UI layout identity/size/depth invalid");
		for (float value : {l.x, l.y, l.width, l.height, l.depth, l.thickness}) if (!std::isfinite(value)) return Invalid("UI layout not finite");
		UiRect rect{l.x, l.y, l.width, l.height};
		switch (l.anchor) {
			case UiAnchor::TopLeft: break;
			case UiAnchor::TopRight: rect.x = width - l.x - l.width; break;
			case UiAnchor::BottomLeft: rect.y = height - l.y - l.height; break;
			case UiAnchor::BottomRight: rect.x = width - l.x - l.width; rect.y = height - l.y - l.height; break;
			case UiAnchor::Centre: rect.x += (width - l.width) / 2; rect.y += (height - l.height) / 2; break;
			default: return Invalid("UI anchor invalid");
		}
		if (rect.x < 0 || rect.y < 0 || rect.x + rect.width > width || rect.y + rect.height > height) return Invalid("UI layout outside surface");
		const auto model = std::find_if(pack.models.begin(), pack.models.end(), [&](const auto &m) { return m.id == control.model; });
		if (model == pack.models.end()) return Backend::Error(Backend::ErrorCategory::MissingResource, "UI voxel model missing");
		if (!mesh_ids.contains(model->id)) {
			Scene::MeshDescriptor mesh; mesh.bounds = model->bounds; mesh.indices = model->indices;
			for (const auto &v : model->vertices) {
				if (v.material >= pack.palette.size()) return Invalid("UI vertex palette reference invalid");
				const auto &c = pack.palette[v.material].srgb;
				mesh.positions.push_back(v.position); mesh.normals.push_back(v.normal); mesh.uv0.push_back({0, 0});
				mesh.colours.push_back({Linear(c[0]), Linear(c[1]), Linear(c[2]), 1}); mesh.company_mask.push_back(0);
			}
			if (!Scene::ValidateMeshDescriptor(mesh)) return Invalid("UI model mesh invalid");
			mesh_ids.emplace(model->id, scene.meshes.size()); scene.meshes.push_back({model->id, std::move(mesh)});
		}
		const auto &box = model->bounds;
		Scene::RenderTransform transform;
		transform.scale = {rect.width / (box.max.x - box.min.x), rect.height / (box.max.y - box.min.y), l.thickness / (box.max.z - box.min.z)};
		transform.translation = {rect.x - box.min.x * transform.scale.x, height - rect.y - rect.height - box.min.y * transform.scale.y, l.depth - box.min.z * transform.scale.z};
		const auto world = Scene::BuildRenderBounds(box, transform); if (!world) return Invalid("UI transformed bounds invalid");
		UiElement element{control.id, mesh_ids.at(model->id), rect, transform, world->world, {}, control.enabled, control.focused, control.modal};
		element.kind = control.kind; element.modal_scope = control.modal_scope;
		const auto matrix = Scene::BuildObjectMatrix(transform);
		for (const auto &[name, p] : model->anchors) element.anchors.emplace(name, *Scene::TransformPoint(*matrix, p));
		scene.elements.push_back(std::move(element));
	}
	return scene;
}

UiSceneResources::~UiSceneResources() { this->Clear(); }
Backend::Status UiSceneResources::Replace(const UiScene &scene)
{
	if (scene.stamp.surface_generation == 0 || scene.stamp.scene_revision == 0 || scene.elements.empty() || scene.meshes.empty()) return Invalid("UI resource scene empty or unstamped");
	if (scene.world_hud && (!scene.stamp.world_epoch || !AdmitFixedUiCamera(scene.camera, scene.camera.extent, scene.stamp.surface_generation))) return Invalid("world HUD camera invalid");
	for (const auto &mesh : scene.meshes) if (!Scene::ValidateMeshDescriptor(mesh.descriptor)) return Invalid("UI resource mesh invalid");
	for (const auto &element : scene.elements) if (element.mesh_index >= scene.meshes.size()) return Invalid("UI resource binding invalid");
	const auto clear = this->Clear(); if (!clear) return clear;
	const auto failure = [&](Backend::Error error) -> Backend::Status {
		const auto cleanup = this->Clear();
		return cleanup ? Backend::Status(error) : Backend::Status(Backend::Error(error.Category(), error.Message(), cleanup.GetError()));
	};
	Scene::MaterialDescriptor description; description.mode = Scene::MaterialMode::Emissive;
	description.cast_shadows = false; description.receive_shadows = false;
	const auto material = this->materials.Create(description); if (!material) return material.GetError(); this->material = material.Value();
	for (const auto &mesh : scene.meshes) {
		const auto created = this->meshes.Create(mesh.descriptor, false); if (!created) return failure(created.GetError()); this->mesh_handles.push_back(created.Value());
	}
	for (const auto &element : scene.elements) {
		const Backend::ObjectDescriptor descriptor{this->mesh_handles[element.mesh_index], this->material,
			{RenderObjectCategory::Object, element.id, scene.stamp.scene_revision}, element.transform,
			scene.world_hud ? Scene::RenderLayer::Selection : Scene::RenderLayer::OpaqueObjects};
		const auto created = this->objects.Create(descriptor); if (!created) return failure(created.GetError()); this->object_handles.push_back(created.Value());
	}
	return Backend::Status::Ok();
}
Backend::Status UiSceneResources::Clear()
{
	if (this->object_handles.empty() && this->mesh_handles.empty() && !this->material) return Backend::Status::Ok();
	const auto idle = this->fence.WaitIdle(); if (!idle) return idle;
	while (!this->object_handles.empty()) {
		const auto result = this->objects.Destroy(this->object_handles.back()); if (!result) return result; this->object_handles.pop_back();
	}
	while (!this->mesh_handles.empty()) {
		const auto result = this->meshes.Destroy(this->mesh_handles.back()); if (!result) return result; this->mesh_handles.pop_back();
	}
	if (this->material) { const auto result = this->materials.Destroy(this->material); if (!result) return result; this->material = {}; }
	return Backend::Status::Ok();
}
}
