/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
/** @file contracts.h Owned frontend values and the native simulation seam. */
#ifndef WORLD3D_FRONTEND_CONTRACTS_H
#define WORLD3D_FRONTEND_CONTRACTS_H

#include "../backend/backend.h"
#include "../math/camera_matrices.h"
#include "../snapshot/snapshot_builder.h"

namespace World3D::Frontend {

using GenerationTicket = uint64_t;
enum class Phase { Boot, Menu, Generating, World, Error, Stopping };
enum class SeedMode { Exact, Automatic };
enum class GenerationProfile { LandscapePreview, FullGame };

struct GenerationRequest {
	SeedMode seed_mode = SeedMode::Automatic;
	uint32_t seed = 0;
	uint8_t map_log2_x = 6, map_log2_y = 6;
	uint8_t landscape = 0;
	bool include_road_example = false;
	GenerationProfile profile = GenerationProfile::LandscapePreview;
};

/** Native map bounds; preview deliberately retains its original small sizes. */
inline bool ValidGenerationSize(uint8_t bits, GenerationProfile profile)
{
	return profile==GenerationProfile::LandscapePreview ? bits==6 || bits==7 :
		profile==GenerationProfile::FullGame && bits>=6 && bits<=12;
}
inline bool ValidGenerationRequest(const GenerationRequest &r)
{
	return (r.seed_mode==SeedMode::Exact || r.seed_mode==SeedMode::Automatic) &&
		(r.seed_mode!=SeedMode::Exact || r.seed!=UINT32_MAX) && r.landscape<4 &&
		ValidGenerationSize(r.map_log2_x,r.profile) && ValidGenerationSize(r.map_log2_y,r.profile) &&
		(r.profile!=GenerationProfile::FullGame || !r.include_road_example);
}

struct GenerationProgress {
	GenerationTicket ticket = 0;
	uint8_t stage = 0, percent = 0;
	uint32_t completed = 0, total = 0;
	bool finished = false, aborted = false;
	std::optional<Backend::Error> error;
};

struct GeneratedWorld {
	GenerationTicket ticket = 0;
	uint32_t resolved_seed = 0;
	std::shared_ptr<const Snapshot::WorldSnapshot> snapshot;
	std::optional<int64_t> road_example_cost = {}; ///< Original command execution total; absent when example is off.
};

struct SceneStamp { uint64_t surface_generation = 0, scene_revision = 0, world_epoch = 0; };
struct CameraFrame {
	CameraMatrices matrices;
	Backend::SurfaceExtent extent;
	uint64_t surface_generation = 0;
};

/** Calls enqueue native-owner work or copy values; never expose native pointers. */
class SimulationPort {
public:
	virtual ~SimulationPort() = default;
	virtual Backend::Status RequestLandscape(GenerationTicket, const GenerationRequest &) = 0;
	virtual Backend::Status CancelGeneration(GenerationTicket) = 0;
	virtual GenerationProgress ReadProgress() const = 0;
	virtual std::optional<GeneratedWorld> TakeCompletedWorld() = 0;
};

}
#endif
