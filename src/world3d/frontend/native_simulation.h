/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_FRONTEND_NATIVE_SIMULATION_H
#define WORLD3D_FRONTEND_NATIVE_SIMULATION_H
#include "contracts.h"
#include <mutex>
#include <thread>

namespace World3D::Frontend {
/** Value mailbox; only PumpGameOwner and native progress callbacks touch the game. */
class NativeSimulationPort final : public SimulationPort {
public:
	Backend::Status RequestLandscape(GenerationTicket, const GenerationRequest &) override;
	Backend::Status CancelGeneration(GenerationTicket) override;
	GenerationProgress ReadProgress() const override;
	std::optional<GeneratedWorld> TakeCompletedWorld() override;
	Backend::Status PumpGameOwner();
	void ObserveProgress(uint8_t stage, uint8_t percent, uint32_t completed, uint32_t total);
	void ObserveAborted();
private:
	mutable std::mutex mutex;
	std::optional<GenerationRequest> pending;
	std::optional<GeneratedWorld> completed;
	GenerationProgress progress;
	const std::thread::id owner = std::this_thread::get_id();
	bool running = false, cancel_requested = false;
};
NativeSimulationPort &NativeSimulation();
void ObserveNativeGenerationProgress(uint8_t stage, uint8_t percent, uint32_t completed, uint32_t total);
uint8_t NativeGenerationStage();
void ObserveNativeGenerationAborted();
}
#endif
