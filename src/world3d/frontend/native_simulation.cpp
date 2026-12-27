/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#include "../../stdafx.h"
#include "native_simulation.h"
#include "render_guard.h"
#include "m1_road_example.h"
#include "../snapshot/openttd_snapshot_runtime.h"
#include "../../genworld.h"
#include "../../openttd.h"
#include "../../settings_type.h"
#include "../../progress.h"
#include "../../core/backup_type.hpp"
void GenerateTrees();
extern void MakeNewgameSettingsLive();
static_assert(MIN_MAP_SIZE_BITS==6 && MAX_MAP_SIZE_BITS==12);
namespace World3D::Frontend {
namespace { NativeSimulationPort *active = nullptr; std::atomic<uint8_t> observed_stage{255}; }
Backend::Status NativeSimulationPort::RequestLandscape(GenerationTicket ticket, const GenerationRequest &request)
{
	std::lock_guard lock(this->mutex);
	if (ticket == 0 || ticket <= this->progress.ticket || this->pending || this->running || this->completed)
		return Backend::Failure(Backend::ErrorCategory::Internal, "native generation ticket is stale or already pending");
	if (!ValidGenerationRequest(request))
		return Backend::Failure(Backend::ErrorCategory::InvalidData, "invalid native generation request");
	this->pending = request; this->progress = {}; this->progress.ticket = ticket; this->cancel_requested = false;
	return Backend::Status::Ok();
}
Backend::Status NativeSimulationPort::CancelGeneration(GenerationTicket ticket)
{
	std::lock_guard lock(this->mutex);
	if (ticket == 0 || ticket != this->progress.ticket || (this->progress.finished && !this->completed))
		return Backend::Failure(Backend::ErrorCategory::Internal, "native cancellation ticket is not active");
	this->cancel_requested = true;
	if (!this->running) { this->pending.reset(); this->completed.reset(); this->progress.finished = false; this->progress.aborted = true; }
	return Backend::Status::Ok();
}
GenerationProgress NativeSimulationPort::ReadProgress() const { std::lock_guard lock(this->mutex); return this->progress; }
std::optional<GeneratedWorld> NativeSimulationPort::TakeCompletedWorld()
{
	std::lock_guard lock(this->mutex); auto value = std::move(this->completed); this->completed.reset(); return value;
}
Backend::Status NativeSimulationPort::PumpGameOwner()
{
	if (this->owner != std::this_thread::get_id() || !ProcessRenderGuard().VoxelEnabled())
		return Backend::Failure(Backend::ErrorCategory::Internal, "native generation requires its original game owner");
	GenerationRequest request;
	{
		std::lock_guard lock(this->mutex);
		if (!this->pending || this->running || HasModalProgress()) return Backend::Status::Ok();
		request = *this->pending; this->pending.reset(); this->running = true;
	}
	active = this;
	struct ClearActive { ~ClearActive() { active = nullptr; } } clear_active;
	Snapshot::StopTickSnapshotSource();
	_switch_mode = SwitchMode::None;
	// V2 presentation is selected by its launch profile, not the old temperate-only option.
	AutoRestoreBackup presentation(_settings_newgame.game_creation.world_presentation, WorldPresentation::Classic);
	_settings_newgame.game_creation.map_x = request.map_log2_x; _settings_newgame.game_creation.map_y = request.map_log2_y;
	_settings_newgame.game_creation.landscape = static_cast<LandscapeType>(request.landscape);
	_settings_newgame.game_creation.generation_seed = request.seed_mode == SeedMode::Exact ? request.seed : GENERATE_NEW_SEED;
	if(request.profile==GenerationProfile::FullGame) {
		MakeNewgameSettingsLive();
		SwitchToMode(SwitchMode::NewGame); // Original GWM_NEWGAME and MakeNewGameDone own startup.
	} else {
		_game_mode=GameMode::Editor;
		GenerateWorld(GWM_RANDOM,1U<<request.map_log2_x,1U<<request.map_log2_y);
	}
	if (this->ReadProgress().aborted || IsGeneratingWorldAborted()) {
		std::lock_guard lock(this->mutex); this->running = false; this->progress.aborted = true;
		_game_mode = GameMode::Menu; _switch_mode = SwitchMode::None; return Backend::Status::Ok();
	}
	if(request.profile==GenerationProfile::LandscapePreview)GenerateTrees();
	std::optional<int64_t> road_cost;
	if(request.include_road_example) {
		const auto built=BuildM1RoadExample();
		if(!built) {
			std::lock_guard lock(this->mutex);this->running=false;this->progress.error=built.GetError();
			_game_mode=GameMode::Menu;_switch_mode=SwitchMode::None;return Backend::Status::Ok();
		}
		road_cost=built.Value();
	}
	const auto root = Snapshot::PublishAfterGameTick();
	std::lock_guard lock(this->mutex); this->running = false;
	if (!root) {
		this->progress.error = Backend::Error(Backend::ErrorCategory::Internal, "native landscape snapshot was not settled");
		return *this->progress.error;
	}
	this->completed = GeneratedWorld{this->progress.ticket, _settings_game.game_creation.generation_seed, root,road_cost};
	this->progress.finished = true;
	return Backend::Status::Ok();
}
void NativeSimulationPort::ObserveProgress(uint8_t stage, uint8_t percent, uint32_t completed, uint32_t total)
{
	if (this->owner != std::this_thread::get_id()) return;
	bool cancel;
	{
		std::lock_guard lock(this->mutex); if (!this->running || this->progress.aborted) return;
		this->progress.stage = stage; this->progress.percent = percent; this->progress.completed = completed; this->progress.total = total;
		cancel = this->cancel_requested;
	}
	if (cancel) AbortGeneratingWorld();
}
NativeSimulationPort &NativeSimulation() { static NativeSimulationPort port; return port; }
void NativeSimulationPort::ObserveAborted()
{
	if (this->owner != std::this_thread::get_id()) return;
	std::lock_guard lock(this->mutex); if (this->running) this->progress.aborted = true;
}
void ObserveNativeGenerationProgress(uint8_t stage, uint8_t percent, uint32_t completed, uint32_t total)
{
	observed_stage.store(stage);
	if (active) active->ObserveProgress(stage, percent, completed, total);
}
uint8_t NativeGenerationStage() { return observed_stage.load(); }
void ObserveNativeGenerationAborted() { if (active) active->ObserveAborted(); }
}
