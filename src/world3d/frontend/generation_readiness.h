/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file generation_readiness.h Exact presented-world receipt, consumed by the game owner. */
#ifndef WORLD3D_FRONTEND_GENERATION_READINESS_H
#define WORLD3D_FRONTEND_GENERATION_READINESS_H

#include "../math/camera_matrices.h"
#include "../snapshot/snapshot_builder.h"
#include <mutex>

namespace World3D::Frontend {

/** Does not build, draw, or establish scene readiness. The render owner submits only
 * after ready coverage, successful present and completed inspection publication. */
class GenerationReadiness {
public:
	uint64_t Begin(uint64_t world_epoch)
	{
		std::shared_ptr<const Snapshot::WorldSnapshot> retired;
		std::lock_guard lock(this->mutex);
		if (!world_epoch) return 0;
		this->ticket = ++this->ticket_counter; this->epoch = world_epoch;
		retired = this->ResetPresentation();
		return this->ticket;
	}
	/** Returns the active ticket for this world, or zero. */
	uint64_t PendingWorld(uint64_t world_epoch) const
	{
		std::lock_guard lock(this->mutex);
		return this->epoch == world_epoch ? this->ticket : 0;
	}
	/** Repeated identical arms retain the token and any matching presented receipt.
 * A changed/invalid current frame invalidates that receipt; stale tickets do not. */
	uint64_t Arm(uint64_t ticket, std::shared_ptr<const Snapshot::WorldSnapshot> root, uint64_t surface_generation, const CameraMatrices &camera)
	{
		std::shared_ptr<const Snapshot::WorldSnapshot> retired;
		std::lock_guard lock(this->mutex);
		if (!ticket || ticket != this->ticket) return 0;
		if (!root || root->world_epoch != this->epoch || !root->revision || !surface_generation ||
			!IsFinite(camera.position) || !IsFinite(camera.view) || !IsFinite(camera.projection) || !IsFinite(camera.view_projection)) {
			retired = this->ResetPresentation(); return 0;
		}
		if (this->root == root && this->revision == root->revision && this->surface_generation == surface_generation && SameCamera(this->camera, camera)) return this->frame;
		retired = std::move(this->root); this->root = std::move(root); this->revision = this->root->revision;
		this->surface_generation = surface_generation; this->camera = camera;
		this->frame = ++this->frame_counter; this->presented = false;
		return this->frame;
	}
	bool Presented(uint64_t ticket, uint64_t frame)
	{
		std::lock_guard lock(this->mutex);
		if (!ticket || ticket != this->ticket || !frame || frame != this->frame) return false;
		this->presented = true; return true;
	}
	/** Returns the completed ticket once. Stale world/publication cannot release play. */
	uint64_t Consume(uint64_t current_world_epoch, const std::shared_ptr<const Snapshot::WorldSnapshot> &latest)
	{
		std::shared_ptr<const Snapshot::WorldSnapshot> retired;
		std::lock_guard lock(this->mutex);
		if (!this->ticket || !this->presented || current_world_epoch != this->epoch || !latest || latest != this->root ||
			latest->world_epoch != this->epoch || latest->revision != this->revision) return 0;
		const auto completed = this->ticket;
		this->ticket = this->epoch = 0; retired = this->ResetPresentation();
		return completed;
	}
	bool Cancel(uint64_t ticket)
	{
		std::shared_ptr<const Snapshot::WorldSnapshot> retired;
		std::lock_guard lock(this->mutex);
		if (!ticket || ticket != this->ticket) return false;
		this->ticket = this->epoch = 0; retired = this->ResetPresentation(); return true;
	}
	/** Resize, discarded frame, or renderer failure requires a fresh arm and receipt. */
	bool InvalidatePresentation(uint64_t ticket)
	{
		std::shared_ptr<const Snapshot::WorldSnapshot> retired;
		std::lock_guard lock(this->mutex);
		if (!ticket || ticket != this->ticket) return false;
		retired = this->ResetPresentation(); return true;
	}

private:
	mutable std::mutex mutex;
	uint64_t ticket_counter = 0, frame_counter = 0, ticket = 0, epoch = 0;
	uint64_t frame = 0, revision = 0, surface_generation = 0;
	std::shared_ptr<const Snapshot::WorldSnapshot> root;
	CameraMatrices camera;
	bool presented = false;
	/** Caller releases the old root after unlocking, including any final deleter. */
	std::shared_ptr<const Snapshot::WorldSnapshot> ResetPresentation()
	{
		this->frame = this->revision = this->surface_generation = 0; this->presented = false;
		return std::move(this->root);
	}
	static bool SameCamera(const CameraMatrices &a, const CameraMatrices &b)
	{
		return a.position.x == b.position.x && a.position.y == b.position.y && a.position.z == b.position.z &&
			a.view.values == b.view.values && a.projection.values == b.projection.values && a.view_projection.values == b.view_projection.values;
	}
};

} // namespace World3D::Frontend
#endif /* WORLD3D_FRONTEND_GENERATION_READINESS_H */
