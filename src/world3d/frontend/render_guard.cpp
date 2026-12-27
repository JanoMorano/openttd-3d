/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "render_guard.h"

namespace World3D::Frontend {
Backend::Status ClassicRenderGuard::EnableVoxelMode(bool original_gui)
{
	if (this->enabled.load() && this->original_gui.load() != original_gui)
		return Backend::Failure(Backend::ErrorCategory::InvalidData, "active voxel UI policy cannot change");
	this->original_gui.store(original_gui);
	this->enabled.store(true);
	return this->CheckNoClassicWork();
}

bool ClassicRenderGuard::RecordClassicWork(ClassicWork work)
{
	++this->classic[static_cast<size_t>(work)];
	return !this->VoxelEnabled() || (this->OriginalGuiEnabled() && work != ClassicWork::WorldRaster);
}

RenderTrace ClassicRenderGuard::Trace() const
{
	RenderTrace trace;
	for (size_t n = 0; n < this->classic.size(); ++n) trace.classic[n] = this->classic[n].load();
	trace.native_ticks = this->ticks.load(); trace.native_presents = this->presents.load();
	trace.voxel_enabled = this->VoxelEnabled();
	return trace;
}

Backend::Status ClassicRenderGuard::CheckNoClassicWork() const
{
	for (size_t n = 0; n < this->classic.size(); ++n) {
		if (this->OriginalGuiEnabled() && n != size_t(ClassicWork::WorldRaster)) continue;
		if (this->classic[n].load() != 0) return Backend::Failure(Backend::ErrorCategory::Internal, "forbidden Classic pixel work entered the voxel frontend");
	}
	return Backend::Status::Ok();
}

Backend::Status ClassicRenderGuard::ValidateNativeRun() const
{
	if (!this->VoxelEnabled()) return Backend::Failure(Backend::ErrorCategory::Internal, "voxel frontend was not selected");
	const auto clean = this->CheckNoClassicWork(); if (!clean) return clean;
	if (this->ticks.load() == 0 || this->presents.load() == 0) {
		return Backend::Failure(Backend::ErrorCategory::Unavailable, "native game-loop and present witnesses required");
	}
	return Backend::Status::Ok();
}
ClassicRenderGuard &ProcessRenderGuard() { static ClassicRenderGuard guard; return guard; }
}
