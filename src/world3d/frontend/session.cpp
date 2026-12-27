/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file session.cpp Frontend transitions over copied native generation values. */
#include "../../stdafx.h"
#include "session.h"

namespace World3D::Frontend {

Backend::Status FrontendSession::Start()
{
	if (this->phase != Phase::Boot || !this->ready || !this->ready()) {
		return Backend::Failure(Backend::ErrorCategory::Internal, "frontend start requires Boot and a Ready backend");
	}
	this->phase = Phase::Menu;
	return Backend::Status::Ok();
}

Backend::Status FrontendSession::BeginLandscape(const GenerationRequest &request)
{
	if (this->phase != Phase::Menu) return Backend::Failure(Backend::ErrorCategory::Internal, "landscape request requires Menu");
	if (!ValidGenerationRequest(request)) {
		return Backend::Failure(Backend::ErrorCategory::InvalidData, "invalid generation request");
	}
	this->error.reset();
	this->request = request;
	this->progress = {};
	this->progress.ticket = ++this->next_ticket;
	const auto queued = this->simulation.RequestLandscape(this->progress.ticket, request);
	if (!queued) {
		this->error = queued.GetError();
		this->phase = Phase::Error;
		return queued;
	}
	this->phase = Phase::Generating;
	return Backend::Status::Ok();
}

Backend::Status FrontendSession::CancelGeneration()
{
	if (this->phase != Phase::Generating) return Backend::Failure(Backend::ErrorCategory::Internal, "cancellation requires Generating");
	const auto canceled = this->simulation.CancelGeneration(this->progress.ticket);
	if (!canceled) { this->error = canceled.GetError(); return canceled; }
	this->phase = Phase::Menu;
	this->progress = {};
	return Backend::Status::Ok();
}

Backend::Status FrontendSession::ReturnToMenu()
{
	if (this->phase != Phase::World && this->phase != Phase::Error) return Backend::Failure(Backend::ErrorCategory::Internal, "menu return requires World or Error");
	this->world.reset();
	this->error.reset();
	this->progress = {};
	this->phase = Phase::Menu;
	return Backend::Status::Ok();
}

Backend::Status FrontendSession::Pump()
{
	/* Retire a delivered value even after cancellation/Stop; never resurrect it. */
	auto completed = this->simulation.TakeCompletedWorld();
	if (this->phase == Phase::Boot || this->phase == Phase::Stopping) return Backend::Failure(Backend::ErrorCategory::Internal, "frontend pump requires a started session");
	if (this->phase != Phase::Generating) return Backend::Status::Ok();
	const auto progress = this->simulation.ReadProgress();
	if (progress.ticket == this->progress.ticket) this->progress = progress;
	if (this->progress.error) {
		this->error = this->progress.error;
		this->phase = Phase::Error;
		return *this->error;
	}
	if (this->progress.aborted) { this->phase = Phase::Menu; this->progress = {}; return Backend::Status::Ok(); }
	if (!completed) return Backend::Status::Ok();
	const auto &root = completed->snapshot;
	if (!this->progress.finished || completed->ticket != this->progress.ticket || !root ||
		root->schema_version != Snapshot::SchemaVersion || !root->chunks ||
		root->world_epoch <= this->last_world_epoch || root->width != (1U << this->request.map_log2_x) ||
		root->height != (1U << this->request.map_log2_y) ||
		(this->request.seed_mode == SeedMode::Exact && completed->resolved_seed != this->request.seed)) {
		return Backend::Failure(Backend::ErrorCategory::InvalidData, "incomplete, foreign or stale generated world");
	}
	this->last_world_epoch = root->world_epoch;
	this->world = std::move(completed);
	this->phase = Phase::World;
	return Backend::Status::Ok();
}

Backend::Status FrontendSession::ObserveWorldSnapshot(std::shared_ptr<const Snapshot::WorldSnapshot> root)
{
	if (this->phase!=Phase::World || !this->world || !this->world->snapshot || !this->ready || !this->ready() || !root)
		return Backend::Failure(Backend::ErrorCategory::InvalidData,"live snapshot requires active world");
	const auto &current=this->world->snapshot;
	if (root->schema_version!=Snapshot::SchemaVersion || root->world_epoch!=current->world_epoch ||
		root->width!=current->width || root->height!=current->height || !root->revision || root->revision<current->revision ||
		(root->revision==current->revision && root!=current) || !root->chunks || !root->presentation ||
		root->chunks->size()!=size_t(root->width/16)*(root->height/16))
		return Backend::Failure(Backend::ErrorCategory::InvalidData,"foreign stale or incomplete live snapshot");
	this->world->snapshot=std::move(root);
	return Backend::Status::Ok();
}

void FrontendSession::Stop()
{
	if (this->phase == Phase::Stopping) return;
	if (this->phase == Phase::Generating) {
		const auto canceled = this->simulation.CancelGeneration(this->progress.ticket);
		if (!canceled) this->error = canceled.GetError();
	}
	this->world.reset();
	this->progress = {};
	this->phase = Phase::Stopping;
}

}
