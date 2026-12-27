/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file session.h One owner of menu/generation/world presentation state. */
#ifndef WORLD3D_FRONTEND_SESSION_H
#define WORLD3D_FRONTEND_SESSION_H

#include "contracts.h"
#include <functional>

namespace World3D::Frontend {

class FrontendSession {
public:
	FrontendSession(SimulationPort &simulation, Backend::IRenderBackend &backend) : FrontendSession(simulation, [&backend] { return backend.State() == Backend::LifecycleState::Ready; }) {}
	FrontendSession(SimulationPort &simulation, std::function<bool()> ready) : simulation(simulation), ready(std::move(ready)) {}
	FrontendSession(const FrontendSession &) = delete;
	FrontendSession &operator=(const FrontendSession &) = delete;
	Backend::Status Start();
	Backend::Status BeginLandscape(const GenerationRequest &request);
	Backend::Status CancelGeneration();
	Backend::Status ReturnToMenu();
	Backend::Status Pump();
	Backend::Status ObserveWorldSnapshot(std::shared_ptr<const Snapshot::WorldSnapshot>);
	void Stop();
	Phase CurrentPhase() const { return this->phase; }
	const GenerationProgress &Progress() const { return this->progress; }
	const std::optional<GeneratedWorld> &World() const { return this->world; }
	const std::optional<Backend::Error> &LastError() const { return this->error; }

private:
	SimulationPort &simulation;
	std::function<bool()> ready;
	Phase phase = Phase::Boot;
	GenerationTicket next_ticket = 0;
	uint64_t last_world_epoch = 0;
	GenerationRequest request;
	GenerationProgress progress;
	std::optional<GeneratedWorld> world;
	std::optional<Backend::Error> error;
};

}
#endif
