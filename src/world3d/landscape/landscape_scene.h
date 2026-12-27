/* This file is part of OpenTTD-3D, licensed under GNU GPL version 2. */
#ifndef WORLD3D_LANDSCAPE_LANDSCAPE_SCENE_H
#define WORLD3D_LANDSCAPE_LANDSCAPE_SCENE_H
#include "../frontend/grass_terrain_parts.h"
#include "landscape_build.h"
#include "gpu_chunk_record.h"
#include "../picking/landscape_highlight.h"
#include <functional>
namespace World3D::Landscape {
using TerrainPainter = std::function<std::optional<TerrainMesh>(const LandscapeChunkInput &,const TerrainMesh &,uint8_t)>;
struct WaterPainter {
	std::function<std::optional<TerrainMesh>(const LandscapeChunkInput &)> build;
	Scene::MaterialDescriptor material;
};
struct VegetationPainter {
	std::function<std::optional<TreeProxy>(const LandscapeChunkInput &,uint8_t)> build;
	std::vector<std::array<std::shared_ptr<const Scene::MeshDescriptor>,12>> models;
	Scene::MaterialDescriptor material;
};
struct RoadPainter {
	std::function<std::optional<RoadProxy>(const LandscapeChunkInput &)> build;
	Scene::MaterialDescriptor material;
};
/** Owner-admitted source and atlas region; fixed for this scene's lifetime. */
struct GrassTerrainPainter {
	std::shared_ptr<const Snapshot::GrassSpriteSource> source;
	std::array<float,4> uv_rect;
	Scene::MaterialDescriptor material;
	std::function<std::optional<Frontend::GrassTerrainParts>(const LandscapeChunkInput &,const TerrainMesh &,uint8_t)> partition{}; ///< Pictures for every kind of ground; missing keeps flat grass only.
};
struct LandscapeSceneStats {
	size_t mandatory_chunks=0,render_batches=0,ready_batches=0,proxy_batches=0,detailed_resident=0,pending_jobs=0;
	uint64_t terrain_builds=0,uploads=0,uploaded_bytes=0,frame_uploaded_bytes=0,rejected_results=0,source_revision=0;
	uint64_t chunk_validations=0; ///< Render-thread input validation attempts; excludes owned worker validation.
	uint64_t presentation_uploads=0; ///< Hover/preference submissions,not source component builds/uploads.
	std::array<uint64_t,4> component_builds{},component_uploads{}; ///< Terrain,water,roads,trees; accepted CPU builds and resource submissions.
	size_t tree_instances=0,water_faces=0,road_faces=0;
};
struct LandscapeBatchView {
	CoverageBatch batch;
	bool ready=false;
	std::shared_ptr<const LandscapeBatchBuild> data;
	std::array<std::shared_ptr<const TerrainMesh>,3> geometry; ///< Submitted plain terrain,water,roads; full terrain stays in data.
	std::array<std::shared_ptr<const Scene::MeshDescriptor>,3> meshes;
	std::array<std::optional<GpuSurfaceInfo>,3> gpu;
	std::vector<Backend::InstanceHandle> tree_batches=std::vector<Backend::InstanceHandle>(4);
	uint8_t tree_lod=0;
	std::shared_ptr<const TerrainMesh> grass_geometry;
	std::shared_ptr<const Scene::MeshDescriptor> grass_mesh;
	std::optional<GpuSurfaceInfo> grass_gpu;
};
/** Owner/render thread coordinator; every worker input is immutable and owned. */
class LandscapeScene {
public:
	LandscapeScene(Backend::IRenderBackend &,std::shared_ptr<const Snapshot::WorldSnapshot>,size_t limit=256,TerrainPainter={},std::optional<WaterPainter> = {},std::optional<VegetationPainter> = {},std::optional<RoadPainter> = {},std::optional<GrassTerrainPainter> = {},bool render_trees=true);
	~LandscapeScene();
	/** Opaque and transparent material of all trees; the second one exists once it is needed. */
	std::array<Backend::MaterialHandle,2> TreeMaterials() const;
	LandscapeScene(const LandscapeScene &)=delete;
	LandscapeScene &operator=(const LandscapeScene &)=delete;
	Backend::Status Update(std::shared_ptr<const Snapshot::WorldSnapshot>,const CameraMatrices &);
	/** Live edits finish dirty, already-displayed batches before the next present. Initial streaming stays asynchronous. */
	Backend::Status UpdateEdits(std::shared_ptr<const Snapshot::WorldSnapshot>,const CameraMatrices &);
	/** Dispatch owned CPU preparation before GUI drawing; never wait for workers. */
	Backend::Status Prepare(std::shared_ptr<const Snapshot::WorldSnapshot>,const CameraMatrices &);
	/** Commit already-ready resources before present; never dispatch or wait. */
	Backend::Status Commit();
	Backend::Status SetHover(const std::optional<Picking::HoverRenderItem> &);
	Backend::Status Clear();
	LandscapeSceneStats Statistics() const;
	std::vector<LandscapeBatchView> View() const;
private:
	struct Impl;std::unique_ptr<Impl> impl;
};
}
#endif
