/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "world_presenter.h"
#include "../coordinate.h"
#include "../landscape/chunk_input.h"
#include "../landscape/chunk_visibility.h"
namespace World3D::Frontend {
WorldPresenter::~WorldPresenter() = default;
Backend::Status WorldPresenter::Refresh(std::shared_ptr<const Snapshot::WorldSnapshot> root, const CameraFrame &camera)
{
	using namespace Backend;
	const auto admitted=this->thread.Admit("refresh live world"); if (!admitted) return admitted;
	if (!this->scene || !this->root || !root || root->schema_version!=Snapshot::SchemaVersion ||
		root->world_epoch!=this->epoch || root->width!=this->root->width || root->height!=this->root->height ||
		root->revision<this->root->revision || (root->revision==this->root->revision && root!=this->root) || !root->chunks || !root->presentation ||
		camera.surface_generation!=this->surface_generation || !camera.extent.IsValid() || !IsFinite(camera.matrices.view) || !IsFinite(camera.matrices.projection) ||
		!Landscape::SelectVisibleChunks(camera.matrices,ClipDepth::ZeroToOne,root->width,root->height,0,World3D::Coordinate::MAX_WORLD_HEIGHT))
		return Failure(ErrorCategory::InvalidData,"live world identity or frame rejected");
	if (root!=this->root) {
		if (root->chunks->size()!=size_t(root->width/16)*(root->height/16)) return Failure(ErrorCategory::InvalidData,"incomplete live world");
		for (uint32_t y=0; y<root->height/16; ++y) for (uint32_t x=0; x<root->width/16; ++x) {
			const auto input=Landscape::AssembleLandscapeChunk(root,{x,y});
			const auto bounds=Landscape::BuildChunkBounds({x,y},root->width,root->height)->apron;
			const auto count=size_t(std::min<int64_t>(root->width,bounds.x1)-std::max<int64_t>(0,bounds.x0))*
				size_t(std::min<int64_t>(root->height,bounds.y1)-std::max<int64_t>(0,bounds.y0));
			if (!input || input->Terrain().size()!=count) return Failure(ErrorCategory::InvalidData,"incoherent live world chunk");
		}
	}
	const auto updated=root!=this->root?this->scene->UpdateEdits(root,camera.matrices):this->scene->Update(root,camera.matrices);
	if (updated) this->root=std::move(root);
	return updated;
}
std::shared_ptr<const std::vector<PresentedPickTriangle>> WorldPresenter::PickGeometry()
{
	if (!this->thread.Admit("copy displayed pick geometry") || !this->scene || !this->root) return {};
	auto views = this->scene->View();
	bool same = this->pick_geometry && views.size() == this->pick_views.size();
	for (size_t i = 0; same && i < views.size(); ++i) {
		const auto &a = views[i], &b = this->pick_views[i];
		same = a.batch == b.batch && a.ready == b.ready && a.data == b.data && a.geometry == b.geometry && a.tree_lod == b.tree_lod && a.tree_batches == b.tree_batches;
		for (size_t part = 0; part < 3; ++part) same = same && bool(a.gpu[part]) == bool(b.gpu[part]);
	}
	if (same) return this->pick_geometry;
	auto out = std::make_shared<std::vector<PresentedPickTriangle>>();
	for (const auto &view : views) {
		if (!view.ready) continue;
		for (size_t part = 0; part < 3; ++part) {
			if (!view.gpu[part] || !view.geometry[part]) continue;
			const auto &mesh = *view.geometry[part];
			if (mesh.faces.size() * 3 != mesh.indices.size()) return {};
			for (size_t face = 0; face < mesh.faces.size(); ++face) {
				const auto &owner = mesh.faces[face]; PresentedPickTriangle triangle;
				triangle.key = owner.owner; triangle.tile = {owner.x, owner.y}; triangle.subobject = uint32_t(face);
				triangle.layer = part == 2 ? Picking::PickLayer::Infrastructure : Picking::PickLayer::Terrain;
				for (size_t corner = 0; corner < 3; ++corner) triangle.positions[corner] = mesh.vertices.at(mesh.indices[face * 3 + corner]).position;
				out->push_back(triangle);
			}
		}
		for (size_t group = 0; group < view.tree_batches.size(); ++group) {
			if (!view.tree_batches[group]) continue;
			if (!this->vegetation || group >= this->vegetation->models.size()*4 || view.tree_lod >= this->vegetation->models[group / 4].size()) return {};
			const auto instances = this->backend.Instances()->Info(view.tree_batches[group]); if (!instances) return {};
			const auto &mesh = *this->vegetation->models[group / 4][view.tree_lod];
			for (const auto &instance : instances.Value().instances) {
				RenderObjectKey key{RenderObjectCategory(instance.object_id[0]), instance.object_id[1], uint64_t(instance.object_id[2]) | uint64_t(instance.object_id[3]) << 32};
				for (size_t face = 0; face < mesh.indices.size(); face += 3) {
					PresentedPickTriangle triangle; triangle.key = key; triangle.tile = {key.authoritative_id % this->root->width, key.authoritative_id / this->root->width};
					triangle.layer = Picking::PickLayer::Structure; triangle.subobject = uint32_t(group % 4);
					for (size_t corner = 0; corner < 3; ++corner) {
						const auto p = mesh.positions[mesh.indices[face + corner]]; const auto &m = instance.transform;
						triangle.positions[corner] = {m[0]*p.x+m[1]*p.y+m[2]*p.z+m[3], m[4]*p.x+m[5]*p.y+m[6]*p.z+m[7], m[8]*p.x+m[9]*p.y+m[10]*p.z+m[11]};
					}
					out->push_back(triangle);
				}
			}
		}
	}
	this->pick_views = std::move(views); this->pick_geometry = std::move(out); return this->pick_geometry;
}
Backend::Status WorldPresenter::Present(const GeneratedWorld &world, const CameraFrame &camera)
{
	using namespace Backend;
	const auto admitted = this->thread.Admit("present completed world"); if (!admitted) return admitted;
	if (this->backend.State() != LifecycleState::Ready || !this->backend.Meshes() || !this->backend.Materials() ||
		!this->backend.Objects() || !this->backend.Instances() || !this->backend.Fence())
		return Failure(ErrorCategory::Internal, "world publication requires Ready resources");
	const auto &root = world.snapshot;
	if (!world.ticket || !root || root->schema_version != Snapshot::SchemaVersion || !root->world_epoch || !root->revision ||
		!root->chunks || !root->presentation || (root->width != 64 && root->width != 128) || (root->height != 64 && root->height != 128) ||
		!camera.surface_generation || !camera.extent.IsValid() || !IsFinite(camera.matrices.view) || !IsFinite(camera.matrices.projection) ||
		!Landscape::SelectVisibleChunks(camera.matrices, ClipDepth::ZeroToOne, root->width, root->height, 0, Coordinate::MAX_WORLD_HEIGHT))
		return Failure(ErrorCategory::InvalidData, "invalid completed world or camera");
	if (this->scene && world.ticket == this->ticket) {
		if (root != this->root || root->world_epoch != this->epoch || camera.surface_generation != this->surface_generation)
			return Failure(ErrorCategory::InvalidData, "completed world identity changed");
		return this->scene->Update(root, camera.matrices);
	}
	if (world.ticket <= this->ticket || root->world_epoch <= this->epoch)
		return Failure(ErrorCategory::InvalidData, "retired world publication");
	if (root->chunks->size() != size_t(root->width / 16) * (root->height / 16))
		return Failure(ErrorCategory::InvalidData, "incomplete completed world");
	for (uint32_t y = 0; y < root->height / 16; ++y) for (uint32_t x = 0; x < root->width / 16; ++x) {
		const auto input = Landscape::AssembleLandscapeChunk(root, {x, y});
		const auto bounds = Landscape::BuildChunkBounds({x, y}, root->width, root->height)->apron;
		const auto count = size_t(std::min<int64_t>(root->width, bounds.x1) - std::max<int64_t>(0, bounds.x0)) *
			(std::min<int64_t>(root->height, bounds.y1) - std::max<int64_t>(0, bounds.y0));
		if (!input || input->Terrain().size() != count)
			return Failure(ErrorCategory::InvalidData, "incoherent completed world chunk");
	}
	const auto cleared = this->Clear(); if (!cleared) return cleared;
	try {
		this->scene = std::make_unique<Landscape::LandscapeScene>(this->backend, root, 256, this->paint, this->water, this->vegetation, this->roads);
	} catch (const std::exception &e) { return Failure(ErrorCategory::Internal, e.what()); }
	const auto updated = this->scene->Update(root, camera.matrices);
	if (!updated) { const auto released = this->Clear(); return released ? updated : released; }
	this->root = root; this->ticket = world.ticket; this->epoch = root->world_epoch; this->surface_generation = camera.surface_generation;
	return Status::Ok();
}
Backend::Status WorldPresenter::Clear()
{
	const auto admitted = this->thread.Admit("clear completed world"); if (!admitted) return admitted;
	if (this->scene) { const auto cleared = this->scene->Clear(); if (!cleared) return cleared; this->scene.reset(); }
	this->root.reset(); this->pick_views.clear(); this->pick_geometry.reset(); this->surface_generation = 0; return Backend::Status::Ok();
}
Landscape::LandscapeSceneStats WorldPresenter::Statistics() const { return this->scene ? this->scene->Statistics() : Landscape::LandscapeSceneStats{}; }
}
